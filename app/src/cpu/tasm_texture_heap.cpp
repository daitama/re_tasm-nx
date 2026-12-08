// tasm-nx (2026-12-08, the random console crashes): the game's movable texture heap, for tools/tasm_texture_heap.py.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

#include "renut_engine/gpu/guest/guest_records.h"

REXCVAR_DEFINE_INT32(tasm_heap_less_mb, 0, "TASM", "Test: the game's heaps made this many MB smaller (to run out of memory)")
    .range(0, 200)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace {
// As the generated code's REX_RAW_ADDR.
template <typename T> T *At(uint8_t *base, uint32_t at) {
#if defined(_WIN32)
  return reinterpret_cast<T *>(base + at + (at >= 0xE0000000u ? 0x1000u : 0u));
#else
  return reinterpret_cast<T *>(base + at);
#endif
}
uint32_t Word(uint8_t *base, uint32_t at) { return __builtin_bswap32(*At<const uint32_t>(base, at)); }
std::atomic<uint32_t> g_full{0};
std::atomic<uint32_t> g_moves{0};

// The heap's free blocks (12 lists by size; its lock is held).
void FreeBlocks(uint8_t *base, uint32_t heap, uint32_t &count, uint32_t &total, uint32_t &largest) {
  count = total = largest = 0;
  for (uint32_t i = 0; i < 12; ++i) {
    const uint32_t head = Word(base, heap + 60 + i * 4);
    if (head < 0x40000000u)
      continue;
    for (uint32_t b = Word(base, head + 12); b >= 0x40000000u && count < 20000; b = Word(base, b + 12)) {
      const uint32_t size = Word(base, b + 24);
      ++count;
      total += size;
      if (size > largest)
        largest = size;
    }
  }
}

std::atomic<uint32_t> g_main_full{0}, g_tile_retries{0}, g_tiles_left{0}, g_tiles_gone{0}, g_tiles_unloading{0};

// The main heap's free blocks (12 lists by size: next +0, size +12). Another thread may change them meanwhile.
void MainFreeBlocks(uint8_t *base, uint32_t main, uint32_t &count, uint32_t &total, uint32_t &largest) {
  count = total = largest = 0;
  for (uint32_t i = 0; i < 12; ++i) {
    const uint32_t head = Word(base, main + 60 + i * 4);
    if (head < 0xE0000000u)
      continue;
    for (uint32_t b = Word(base, head); b >= 0xE0000000u && b < 0xFFFF0000u && count < 50000; b = Word(base, b)) {
      const uint32_t size = Word(base, b + 12) & 0x3FFFFFFFu;
      ++count;
      total += size;
      if (size > largest)
        largest = size;
    }
  }
}

void Report(uint8_t *base, uint32_t heap, const char *what) {
  uint32_t count, total, largest;
  FreeBlocks(base, heap, count, total, largest);
  const uint32_t main = Word(base, Word(base, 0x82D4A520u) + 4);
  REXLOG_INFO("[tasm] texture heap {}: {} KB used (most {}), {} KB free in {} blocks, largest {} KB; defragmenter state {}, "
              "copy done {}, {} moves; main heap {} of {} KB used (most {}); {} requests without room",
              what, Word(base, heap + 32) >> 10, Word(base, heap + 36) >> 10, total >> 10, count, largest >> 10,
              Word(base, heap + 148), *At<uint8_t>(base, heap + 141), g_moves.load(std::memory_order_relaxed),
              main >= 0x40000000u ? Word(base, main + 32) >> 10 : 0, main >= 0x40000000u ? Word(base, main + 4) >> 10 : 0,
              main >= 0x40000000u ? Word(base, main + 36) >> 10 : 0, g_full.load(std::memory_order_relaxed));
  const auto records = renut::gpu::records::Use();
  REXLOG_INFO("[tasm] memory: {} requests the main heap refused, {} city tile buffers asked for again, {} tiles left in "
              "low detail, {} marks and {} activations of tiles being unloaded stopped; Renut's records {} KB used (most {}) of {}, {} refused",
              g_main_full.load(std::memory_order_relaxed), g_tile_retries.load(std::memory_order_relaxed),
              g_tiles_left.load(std::memory_order_relaxed), g_tiles_gone.load(std::memory_order_relaxed),
              g_tiles_unloading.load(std::memory_order_relaxed), records.used >> 10, records.most >> 10,
              records.capacity >> 10, records.refused);
}
}  // namespace

// (The generated code declares these inside its extern "C" functions.)

// Every frame, the heap's lock held: its state in the log every 20 seconds.
extern "C" void TasmHeapTick(uint8_t *base, uint32_t heap) {
  static uint32_t last_state = 0;
  const uint32_t state = Word(base, heap + 148);
  if (state != last_state && state == 3)
    g_moves.fetch_add(1, std::memory_order_relaxed);
  last_state = state;
  static auto next = std::chrono::steady_clock::now();
  const auto now = std::chrono::steady_clock::now();
  if (now < next)
    return;
  next = now + std::chrono::seconds(20);
  Report(base, heap, "now");
}

// Neither heap has room (the texture heap's lock held).
extern "C" void TasmHeapFull(uint8_t *base, uint32_t heap, uint32_t size, uint32_t handle) {
  const uint32_t n = g_full.fetch_add(1, std::memory_order_relaxed);
  if (n < 16 || (n & 255) == 0) {
    REXLOG_WARN("[tasm] no room for a texture of {} KB (handle {:08X}, {} so far)", size >> 10, handle, n + 1);
    Report(base, heap, "full");
  }
}

// The sharp mips of a streamed texture had no room: its two handles unlocked again (sub_828A9910's own end).
extern "C" void TasmNoMips(uint8_t *base, uint32_t texture) {
  const uint32_t unlocked = __builtin_bswap32(0x80000000u);
  __atomic_fetch_or(At<uint32_t>(base, texture + 212), unlocked, __ATOMIC_ACQ_REL);
  __atomic_fetch_or(At<uint32_t>(base, texture + 256), unlocked, __ATOMIC_ACQ_REL);
}

// The game's own heaps, at its start: bytes to leave out of them (tasm_heap_less_mb, for tests).
extern "C" uint32_t TasmHeapLess() { return uint32_t(REXCVAR_GET(tasm_heap_less_mb)) << 20; }

// sub_82708A08: the game's heaps refused a request (its caller gets 0, and few callers look).
extern "C" void TasmMainFull(uint8_t *base, uint32_t size) {
  const uint32_t n = g_main_full.fetch_add(1, std::memory_order_relaxed);
  if (n >= 64 && (n & 255) != 0)
    return;
  const uint32_t main = Word(base, Word(base, 0x82D4A520u) + 4);
  uint32_t count = 0, total = 0, largest = 0;
  if (main >= 0x40000000u)
    MainFreeBlocks(base, main, count, total, largest);
  REXLOG_WARN("[tasm] the main heap has no {} bytes ({} refused so far): {} KB of {} KB used, {} KB free in {} blocks, "
              "largest {} KB", size, n + 1, main >= 0x40000000u ? Word(base, main + 32) >> 10 : 0,
              main >= 0x40000000u ? Word(base, main + 4) >> 10 : 0, total >> 10, count, largest >> 10);
}

// A city tile's detail (sub_82A886B0: medium, sub_82A887B8: high) whose buffer the loader could not get was asked for
// again: whether it came.
extern "C" void TasmTileRetry(bool came) {
  g_tile_retries.fetch_add(1, std::memory_order_relaxed);
  if (!came)
    g_tiles_left.fetch_add(1, std::memory_order_relaxed);
}

// A loader thread is about to mark a city tile loaded (what: 0 base, 1 medium, 2 high; it holds the queues' lock): whether
// the tile is still in that queue. If not, Main has asked for its unload since the thread chose it.
extern "C" bool TasmTileQueued(uint8_t *base, uint32_t manager, uint32_t what, uint32_t index) {
  if (what > 2)
    return true;
  const uint32_t tile = Word(base, manager + 420) + index * 396, queue = manager + 616 + what * 24;
  const uint32_t count = Word(base, queue + 4), data = Word(base, queue + 20);
  for (uint32_t i = 0; i < count; ++i)
    if (Word(base, data + i * 4) == tile)
      return true;
  // Also when Main has finished the tile itself: nothing is lost then, the mark is there already.
  const uint32_t state = Word(base, tile + 108);
  if (state != 0 && (Word(base, state + 36) & (4u << what)) == 0) {
    const uint32_t n = g_tiles_gone.fetch_add(1, std::memory_order_relaxed);
    if (n < 32)
      REXLOG_WARN("[tasm] city tile {} is being unloaded (detail {}): not marked as loaded", index, what);
  }
  return false;
}

// Main, before it activates what is new in a city tile (state: +24 seen, +28 the last wish acted on, +36 loaded; bits 1-4,
// 0x4000: nothing wanted): the loaded bits without those whose unload it has asked for.
extern "C" uint32_t TasmTileLoaded(uint8_t *base, uint32_t state, uint32_t loaded) {
  uint32_t wanted = Word(base, state + 28);
  if (wanted & 0x4000u)
    wanted = 0;
  const uint32_t unloading = loaded & ~Word(base, state + 24) & ~wanted & 0x1Eu;
  if (unloading == 0)
    return loaded;
  const uint32_t n = g_tiles_unloading.fetch_add(1, std::memory_order_relaxed);
  if (n < 32)
    REXLOG_WARN("[tasm] a city tile that is being unloaded was not activated (loaded {:X}, wanted {:X})", loaded, wanted);
  return loaded & ~unloading;
}

// tools/tasm_dlc.py (sub_82789F98): an event for a component without an object, as of a class the disc's program lacks
// (the Lizard Rampage pack's HUD). It is not handled, as the engine does elsewhere.
extern "C" void TasmNoObject(uint8_t *base, uint32_t component, uint32_t event) {
  static std::atomic<uint32_t> g_events{0};
  const uint32_t n = g_events.fetch_add(1, std::memory_order_relaxed);
  if (n < 32 || (n & 0xFFFFu) == 0)
    REXLOG_WARN("[tasm] component {:08X} (type {:08X}) has no object: event {} left out ({} so far)", component,
                Word(base, component), event, n + 1);
}

// tools/tasm_dlc.py (sub_8248BA90): the button names of the DLC packs' texts that the disc's program lacks, as entries of
// its own table (60 bytes: the name in UTF-16, the action at +40, room for the button's text at +44). The actions are what
// this program reads there: Rhino's dash is the jump (sub_822C7070), the Snake's zoom the camera stick (sub_82158E18).
extern "C" uint32_t TasmDlcPrompts(uint8_t *base) {
  struct Prompt {
    const char *name;
    uint32_t action;
  };
  static constexpr Prompt kPrompts[5] = {
      {"DASH", 0x2E}, {"SNAKEZOOM", 0x3A}, {"LIZARDJUMP", 0x2E}, {"LIZARDATTACK", 0x44}, {"LIZARDNEXTANTENNA", 0x33},
  };
  static const uint32_t table = [base] {
    const uint32_t at = rex::system::kernel_state()->memory()->SystemHeapAlloc(sizeof(kPrompts) / sizeof(kPrompts[0]) * 60, 16);
    if (at == 0)
      return 0u;
    for (uint32_t i = 0; i < 5; ++i) {
      uint8_t *entry = At<uint8_t>(base, at + i * 60);
      std::memset(entry, 0, 60);
      for (uint32_t c = 0; kPrompts[i].name[c] != 0; ++c)
        entry[c * 2 + 1] = uint8_t(kPrompts[i].name[c]);
      entry[43] = uint8_t(kPrompts[i].action);
    }
    REXLOG_INFO("[tasm] the DLC packs' button names are at {:08X}", at);
    return at;
  }();
  return table;
}
