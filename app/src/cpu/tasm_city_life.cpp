// tasm-nx (2026-12-10, the city's frame rate; the user: "kurangi beban simulasi kota"): fewer people and cars in the city,
// for tools/tasm_city_life.py. The game's main thread is the city's limit (some 36 ms a frame, Switch_Test14/15b); its
// time is spread over the engine's per-object code (scene graph, animation, AI), so fewer city objects is what takes it
// down.
//
// The game's part: sub_823B2C78 builds the CityLifeManager (0x6F8 bytes; the type name at 0x82099818, its factory
// sub_823B26C0). Its +500 is taken from a table by the current area (id, +500, +504), and +504 then becomes the sum of 13
// per-kind limits (+1720 ... +1768) read from the area's settings. At loc_823B3474 the two are copied to globals (and
// scaled from there) and the manager's pools are allocated by them. Called there, this scales the three by
// tasm_city_density before any of that, so the pools, the globals and every later check agree. A limit above 0 stays at
// least 1 (a mission's own people still have a slot).
#include <atomic>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DEFINE_INT32(tasm_city_density, 100, "TASM",
                     "People and cars in the city, in percent of the game's own limits (100: as on the Xbox 360). "
                     "Taken when an area of the city is loaded")
    .range(25, 100);

namespace {
constexpr uint32_t kTotal = 500, kKinds = 504, kPerKind = 1720, kKindCount = 13;

// As the generated code's REX_RAW_ADDR.
uint8_t *At(uint8_t *base, uint32_t at) {
#if defined(_WIN32)
  return base + at + (at >= 0xE0000000u ? 0x1000u : 0u);
#else
  return base + at;
#endif
}
uint32_t Load(uint8_t *base, uint32_t at) {
  uint32_t v;
  __builtin_memcpy(&v, At(base, at), 4);
  return __builtin_bswap32(v);
}
void Store(uint8_t *base, uint32_t at, uint32_t v) {
  v = __builtin_bswap32(v);
  __builtin_memcpy(At(base, at), &v, 4);
}
uint32_t Scaled(uint32_t v, int pct) {
  if (v == 0 || v > 0x10000u) return v;  // nothing there, or not a count
  const uint32_t s = uint32_t((uint64_t(v) * uint32_t(pct) + 50) / 100);
  return s ? s : 1;
}
std::atomic<uint32_t> g_logged{0};
}  // namespace

void TasmCityLifeLimits(uint8_t *base, uint32_t manager) {
  const int pct = REXCVAR_GET(tasm_city_density);
  const uint32_t total = Load(base, manager + kTotal), kinds = Load(base, manager + kKinds);
  if (pct >= 100) {
    if (g_logged.fetch_add(1, std::memory_order_relaxed) < 8)
      REXLOG_INFO("[tasm] city life: limits {} / {} (tasm_city_density 100: as the game's)", total, kinds);
    return;
  }
  uint32_t sum = 0;
  for (uint32_t i = 0; i < kKindCount; ++i) {
    const uint32_t at = manager + kPerKind + 4 * i;
    const uint32_t v = Scaled(Load(base, at), pct);
    Store(base, at, v);
    sum += v;
  }
  const uint32_t new_total = Scaled(total, pct);
  // +504 is the sum of the kinds whenever the area's settings were read; otherwise it is the table's own value.
  const uint32_t new_kinds = kinds == 0 ? 0 : (sum && sum <= kinds ? sum : Scaled(kinds, pct));
  Store(base, manager + kTotal, new_total);
  Store(base, manager + kKinds, new_kinds);
  if (g_logged.fetch_add(1, std::memory_order_relaxed) < 8)
    REXLOG_INFO("[tasm] city life: limits {} / {} -> {} / {} (tasm_city_density {})", total, kinds, new_total, new_kinds,
                pct);
}
