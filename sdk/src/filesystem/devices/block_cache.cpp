/*
 * tasm-nx (2026-12-07): the read-only game files' blocks in RAM, shared by every open file, and a thread that reads the
 * next one ahead.
 *
 * The Amazing Spider-Man reads everything in 32 KB pieces (12,385 of 12,385 reads of a city session, 11,729 of 11,729 of
 * Chapter 1). host_path_file.cpp's window (256 KB a file) served seven of eight at best, but a file has one window, and
 * the game reads several places of one .pkz or of Streams2.dat in turns: each turn threw the window away. Console test 7:
 * 160 MB in 5,143 reads made 875 fills in 15 s, each blocking the game's reading thread for 4 to 54 ms, and 76 % of the
 * reads were of something read before.
 *
 * Simulated on the recorded reads (out/iosim2.py: the SD at 2.3 ms a call and 69.5 MB/s), the game's time inside reads:
 *                          city       Chapter 1
 *   one window a file      14.7 s     10.3 s
 *   this, 32 MB             5.5 s      3.7 s       (the SD reads 543 MB for 621, and 464 for 438)
 *
 * A block is read ahead only where the game reads forward: the block before the one it reads is here too (or it reads the
 * file's first). Nothing the game sees changes: the same bytes, and any read the cache cannot answer whole goes the old
 * way. No lock is held across a read of the SD, and a block someone copies from or reads into is never the one given up.
 */
#include "block_cache.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <rex/cvar.h>
#include <rex/filesystem/devices/host_path_file.h>
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/string.h>

#if REX_PLATFORM_SWITCH
extern "C" void RexSwitchSetCurrentThreadPriority(int priority);
#endif

REXCVAR_DEFINE_INT32(tasm_io_blocks_mb, 32, "Filesystem",
                     "Cache of 256 KB blocks of the read-only game files shared by all of them, in MB (0: off, a read-ahead "
                     "window a file as before, masseffect_io_window_kb)")
    .range(0, 256)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(tasm_io_blocks_ahead, true, "Filesystem",
                    "tasm_io_blocks_mb: a thread reads the next block of a file the game reads forward")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(tasm_io_blocks_priority, 43, "Filesystem",
                     "Horizon priority of tasm_io_blocks_ahead's thread (Switch only). One above the game's threads (44): it "
                     "only waits for the SD, and the game may be waiting for it")
    .range(28, 59)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(tasm_io_blocks_verify, false, "Filesystem",
                    "Test aid: every read the block cache answers is also read from the SD and compared; differences are "
                    "logged")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace rex::filesystem {
namespace block_cache {
namespace {

using Clock = std::chrono::steady_clock;

constexpr size_t kBlock = 256 * 1024;
constexpr size_t kMaxRequest = 64 * 1024;
constexpr size_t kTrimSlots = 16;   // what Trim leaves
constexpr size_t kMaxQueue = 16;    // blocks waiting to be read ahead; the oldest go
constexpr size_t kMaxHandles = 24;  // files the thread keeps open

struct Slot {
  uint8_t* data = nullptr;
  uint64_t key = 0;
  uint64_t used = 0;
  uint32_t bytes = 0;  // valid ones: fewer than kBlock at the end of the file
  uint32_t pins = 0;
  bool loading = false;
  bool ahead = false;  // read ahead and not asked for yet
};

struct Wanted {
  uint32_t id;
  uint64_t block;
};

struct State {
  std::mutex mutex;
  std::condition_variable loaded;   // a block finished loading
  std::condition_variable queued;   // something to read ahead
  std::vector<std::unique_ptr<Slot>> slots;
  std::unordered_map<uint64_t, Slot*> table;
  std::unordered_map<std::string, uint32_t> ids;
  std::vector<std::filesystem::path> paths;  // id - 1
  std::vector<std::function<std::unique_ptr<FileHandle>()>> openers;  // id - 1; empty: by the path
  std::deque<Wanted> queue;
  uint64_t use = 0;
  size_t max_slots = 0;
  Clock::time_point short_until{};
  bool thread_started = false;
  bool verify = false;
  bool ahead = false;
  // since startup
  uint64_t hits = 0, sync = 0, read_ahead = 0, ahead_used = 0, ahead_lost = 0, late = 0, late_us = 0, dropped = 0;
  uint64_t failed = 0, verified = 0, differ = 0;
};

// Never destroyed: the thread may outlive the static objects.
State& S() {
  static State* s = [] {
    State* n = new State();
    n->max_slots = size_t(std::max(0, int(REXCVAR_GET(tasm_io_blocks_mb)))) * 1024 * 1024 / kBlock;
    n->verify = REXCVAR_GET(tasm_io_blocks_verify);
    n->ahead = REXCVAR_GET(tasm_io_blocks_ahead);
    return n;
  }();
  return *s;
}

uint64_t Key(uint32_t id, uint64_t block) { return uint64_t(id) << 32 | block; }

// A slot for `key`, marked as loading and put in the table; nullptr when there is no memory or every block is in use.
// With the mutex held.
Slot* TakeLocked(State& s, uint64_t key) {
  const size_t cap = Clock::now() < s.short_until ? std::min(kTrimSlots, s.max_slots) : s.max_slots;
  Slot* slot = nullptr;
  for (auto& c : s.slots)
    if (!c->key && !c->loading && !c->pins) {
      slot = c.get();
      break;
    }
  if (!slot && s.slots.size() < cap) {
    auto* data = static_cast<uint8_t*>(std::malloc(kBlock));
    if (data) {
      s.slots.push_back(std::make_unique<Slot>());
      slot = s.slots.back().get();
      slot->data = data;
    }
  }
  if (!slot) {
    for (auto& c : s.slots)
      if (!c->loading && !c->pins && (!slot || c->used < slot->used))
        slot = c.get();
    if (!slot)
      return nullptr;
    s.table.erase(slot->key);
    if (slot->ahead)
      ++s.ahead_lost;
  }
  slot->key = key;
  slot->bytes = 0;
  slot->loading = true;
  slot->ahead = false;
  slot->used = ++s.use;
  s.table[key] = slot;
  return slot;
}

// A whole block from the SD, or up to the end of the file (a short read is asked again from where it stopped).
bool Load(FileHandle* file, uint64_t block, uint8_t* data, uint32_t* bytes) {
  size_t total = 0;
  while (total < kBlock) {
    size_t n = 0;
    if (!file->Read(size_t(block * kBlock + total), data + total, kBlock - total, &n))
      return false;
    if (!n)
      break;
    total += n;
  }
  *bytes = uint32_t(total);
  return total != 0;
}

void FinishLocked(State& s, Slot* slot, bool ok, uint32_t bytes) {
  slot->loading = false;
  slot->bytes = bytes;
  if (!ok) {
    ++s.failed;
    s.table.erase(slot->key);
    slot->key = 0;
    slot->used = 0;
  }
  s.loaded.notify_all();
}

void AheadThread() {
#if REX_PLATFORM_SWITCH
  RexSwitchSetCurrentThreadPriority(REXCVAR_GET(tasm_io_blocks_priority));
#endif
  State& s = S();
  // Its own handles: a file the game closes meanwhile keeps its blocks coming.
  struct Open {
    std::unique_ptr<FileHandle> handle;
    uint64_t used = 0;
  };
  std::unordered_map<uint32_t, Open> open;
  uint64_t use = 0;
  std::unique_lock<std::mutex> lock(s.mutex);
  for (;;) {
    s.queued.wait(lock, [&] { return !s.queue.empty(); });
    const Wanted w = s.queue.front();
    s.queue.pop_front();
    const uint64_t key = Key(w.id, w.block);
    if (s.table.count(key))
      continue;
    const std::filesystem::path path = s.paths[w.id - 1];
    const auto opener = s.openers[w.id - 1];
    lock.unlock();
    Open& o = open[w.id];
    if (!o.handle)
      o.handle = opener ? opener() : FileHandle::OpenExisting(path, FileAccess::kGenericRead, false);
    o.used = ++use;
    FileHandle* const file = o.handle.get();
    if (open.size() > kMaxHandles) {
      auto old = open.begin();
      for (auto it = open.begin(); it != open.end(); ++it)
        if (it->second.used < old->second.used)
          old = it;
      open.erase(old);  // never w.id's: the newest use
    }
    lock.lock();
    if (!file || s.table.count(key))
      continue;
    Slot* const slot = TakeLocked(s, key);
    if (!slot)
      continue;
    slot->ahead = true;
    ++s.read_ahead;
    lock.unlock();
    uint32_t bytes = 0;
    const bool ok = Load(file, w.block, slot->data, &bytes);
    lock.lock();
    FinishLocked(s, slot, ok, bytes);
  }
}

void WantAheadLocked(State& s, uint32_t id, uint64_t block, uint64_t file_size) {
  if (block * kBlock >= file_size || s.table.count(Key(id, block)))
    return;
  for (const Wanted& w : s.queue)
    if (w.id == id && w.block == block)
      return;
  if (!s.thread_started) {
    s.thread_started = true;
    try {
      new std::thread(AheadThread);  // leaked on purpose: startup_trace.cpp's StartWorker says why
    } catch (const std::exception& e) {
      s.ahead = false;
      REXFS_WARN("[io] blocks: no thread to read ahead with: {}", e.what());
      return;
    }
  }
  if (s.queue.size() >= kMaxQueue) {
    s.queue.pop_front();
    ++s.dropped;
  }
  s.queue.push_back({id, block});
  s.queued.notify_one();
}

}  // namespace

bool On() {
  static const bool on = S().max_slots >= 2 * kTrimSlots;
  return on;
}

uint32_t IdOf(const std::filesystem::path& host_path) {
  if (!On())
    return 0;
  State& s = S();
  std::lock_guard<std::mutex> lock(s.mutex);
  const auto [it, made] = s.ids.try_emplace(rex::path_to_utf8(host_path), uint32_t(s.paths.size() + 1));
  if (made) {
    s.paths.push_back(host_path);
    s.openers.emplace_back();
  }
  return it->second;
}

uint32_t IdOf(const std::filesystem::path& path, std::function<std::unique_ptr<FileHandle>()> open) {
  if (!On())
    return 0;
  State& s = S();
  std::lock_guard<std::mutex> lock(s.mutex);
  const auto [it, made] = s.ids.try_emplace(rex::path_to_utf8(path), uint32_t(s.paths.size() + 1));
  if (made) {
    s.paths.push_back(path);
    s.openers.push_back(std::move(open));
  } else {
    s.openers[it->second - 1] = std::move(open);  // the newest device's (the same image opened again)
  }
  return it->second;
}

bool Read(FileHandle* file, uint32_t id, uint64_t file_size, std::span<uint8_t> buffer, uint64_t offset) {
  const size_t request = buffer.size();
  if (!id || !request || request > kMaxRequest || offset + request > file_size)
    return false;
  State& s = S();
  size_t copied = 0;
  while (copied < request) {
    const uint64_t at = offset + copied;
    const uint64_t block = at / kBlock;
    const size_t inside = size_t(at % kBlock);
    const size_t n = std::min(kBlock - inside, request - copied);
    const uint64_t key = Key(id, block);
    std::unique_lock<std::mutex> lock(s.mutex);
    Slot* slot = nullptr;
    if (auto it = s.table.find(key); it != s.table.end()) {
      slot = it->second;
      ++slot->pins;
      if (slot->loading) {
        const auto from = Clock::now();
        s.loaded.wait(lock, [&] { return !slot->loading; });
        ++s.late;
        s.late_us += uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - from).count());
      }
      if (slot->key != key) {  // its read failed
        --slot->pins;
        return false;
      }
      ++s.hits;
    } else {
      slot = TakeLocked(s, key);
      if (!slot)
        return false;
      ++slot->pins;
      ++s.sync;
      // Queued and not begun: this thread reads it itself.
      std::erase_if(s.queue, [&](const Wanted& w) { return w.id == id && w.block == block; });
      lock.unlock();
      uint32_t bytes = 0;
      const bool ok = Load(file, block, slot->data, &bytes);
      lock.lock();
      FinishLocked(s, slot, ok, bytes);
      if (!ok) {
        --slot->pins;
        return false;
      }
    }
    if (slot->ahead) {
      slot->ahead = false;
      ++s.ahead_used;
    }
    slot->used = ++s.use;
    if (s.ahead && (!block || s.table.count(Key(id, block - 1))))
      WantAheadLocked(s, id, block + 1, file_size);
    const bool whole = inside + n <= slot->bytes;
    lock.unlock();
    if (whole)
      std::memcpy(buffer.data() + copied, slot->data + inside, n);  // pinned: not given up meanwhile
    lock.lock();
    --slot->pins;
    if (!whole)
      return false;
    copied += n;
  }
  if (s.verify) {
    std::vector<uint8_t> check(request);
    size_t n = 0;
    const bool same = file->Read(size_t(offset), check.data(), request, &n) && n == request &&
                      !std::memcmp(check.data(), buffer.data(), request);
    std::lock_guard<std::mutex> lock(s.mutex);
    ++s.verified;
    if (!same && ++s.differ <= 16)
      REXFS_ERROR("[io] blocks: {} bytes at {} of '{}' DIFFER from the SD's", request, offset,
                  rex::path_to_utf8(s.paths[id - 1]));
  }
  return true;
}

uint64_t Trim() {
  if (!On())
    return 0;
  State& s = S();
  std::vector<uint8_t*> gone;
  {
    std::lock_guard<std::mutex> lock(s.mutex);
    s.short_until = Clock::now() + std::chrono::seconds(5);
    while (s.slots.size() > kTrimSlots) {
      size_t old = s.slots.size();
      for (size_t i = 0; i < s.slots.size(); ++i) {
        const Slot& c = *s.slots[i];
        if (!c.loading && !c.pins && (old == s.slots.size() || c.used < s.slots[old]->used))
          old = i;
      }
      if (old == s.slots.size())
        break;
      if (s.slots[old]->key)
        s.table.erase(s.slots[old]->key);
      gone.push_back(s.slots[old]->data);
      s.slots.erase(s.slots.begin() + ptrdiff_t(old));
    }
  }
  for (uint8_t* data : gone)
    std::free(data);
  return uint64_t(gone.size()) * kBlock;
}

}  // namespace block_cache

StatsBlocks ReadStatsBlocks() {
  StatsBlocks e;
  if (!block_cache::On())
    return e;
  auto& s = block_cache::S();
  std::lock_guard<std::mutex> lock(s.mutex);
  e.cap_mb = s.max_slots * block_cache::kBlock >> 20;
  e.live_mb = s.slots.size() * block_cache::kBlock >> 20;
  e.hits = s.hits;
  e.sync = s.sync;
  e.ahead = s.read_ahead;
  e.ahead_used = s.ahead_used;
  e.ahead_lost = s.ahead_lost;
  e.dropped = s.dropped;
  e.late = s.late;
  e.late_us = s.late_us;
  e.failed = s.failed;
  e.verified = s.verified;
  e.differ = s.differ;
  return e;
}

}  // namespace rex::filesystem
