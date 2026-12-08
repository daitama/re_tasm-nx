// tasm-nx (2026-12-07, the console crash of test 8): sub_8243AA30's list of removed objects held an entry that is no
// guest pointer (tools/tasm_job_queue.py puts the check in the generated code). What the list looked like, in the log.
#include <atomic>
#include <cstdint>
#include <string>

#include <fmt/format.h>

#include <rex/logging.h>

// (The generated code declares it inside its extern "C" functions.)
extern "C" void TasmBadRemovedObject(const uint8_t *host, uint32_t entry, uint32_t index, uint32_t count) {
  static std::atomic<uint32_t> seen{0};
  const uint32_t n = seen.fetch_add(1, std::memory_order_relaxed);
  if (n >= 32)
    return;
  std::string words;
  const uint32_t first = index < 4 ? entry - index * 4 : entry - 16;
  for (uint32_t i = 0; i < 12; ++i) {
    const uint32_t at = first + i * 4;
    const uint32_t w = __builtin_bswap32(*reinterpret_cast<const uint32_t *>(host + int64_t(at) - int64_t(entry)));
    words += fmt::format("{}{:08X}", at == entry ? " >" : " ", w);
  }
  REXLOG_ERROR("[tasm] a removed object's entry is no pointer: entry {} of {} at {:08X} ({} so far); around it:{} (the "
               "rest of the list is left for this frame; please send this log)", index, count, entry, n + 1, words);
}
