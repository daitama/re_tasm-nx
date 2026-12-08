// tasm-nx (2026-12-08, the random console crashes): the game's movable texture heap, for tools/tasm_texture_heap.py.
#include <atomic>
#include <chrono>
#include <cstdint>

#include <rex/logging.h>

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
