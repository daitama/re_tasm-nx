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
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DEFINE_INT32(tasm_city_density, 0, "TASM",
                     "People and cars in the city, in percent of the game's own limits (100: as on the Xbox 360), taken "
                     "when an area of the city is loaded. 0: Auto, lowered (to 50 %) only while frames are slow")
    .range(0, 100);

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

void TasmCityLifeBase(uint8_t *base);

// The generated code's functions are extern "C", and so is its declaration of this one.
extern "C" void TasmCityLifeLimits(uint8_t *base, uint32_t manager) {
  TasmCityLifeBase(base);
  int pct = REXCVAR_GET(tasm_city_density);
  if (pct == 0) pct = 100;  // Auto: the pools keep the game's sizes (TasmCityLifeFrame moves the limits)
  pct = std::max(pct, 25);
  const uint32_t total = Load(base, manager + kTotal), kinds = Load(base, manager + kKinds);
  if (pct >= 100) {
    if (g_logged.fetch_add(1, std::memory_order_relaxed) < 8)
      REXLOG_INFO("[tasm] city life: limits {} / {} (pools as the game's)", total, kinds);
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

// tasm-nx (2026-12-10, the user: "bisakah kamu menerapkan city density dinamis? menurunkan ketika diperlukan saja"):
// tasm_city_density 0 = Auto. The pools keep the game's sizes (nothing scaled when the manager is made); what moves is
// the limit the game checks while it plays: the two globals at 0x82EFC63C / 0x82EFC640, which the game itself sets from
// the manager's +500 / +504 (sub_823BA6A8, sub_823BA728), to 50 / 100 in a mode of its own (sub_823BA700) or scaled
// (sub_823BA568). sub_823B88D8 compares each kind's live count with them and marks what is over,
// so a lower limit means no new people or cars and the extra ones go, a few at a time. Called at every game frame (the
// Swap, renut_engine/perf/frame_stats.cpp): the frame's time, smoothed; every half second the scale steps 5 % down
// (to 50 %) while frames take over 36 ms, and 5 % up (to 100 %) while they take under 34.5 ms. A value the game writes
// itself (a mission, its own mode) is taken as the new one to scale, each of the two on its own.
namespace {
constexpr uint32_t kLimits = 0x82EFC63Cu;
std::atomic<uint8_t *> g_base{nullptr};
struct Auto {
  bool active = false;
  uint32_t wanted[2] = {}, written[2] = {};
  int scale = 100;
  double ema_ms = 33.3;
  std::chrono::steady_clock::time_point last{}, step{};
  uint32_t logged = 0;
} g_auto;
}  // namespace

void TasmCityLifeBase(uint8_t *base) { g_base.store(base, std::memory_order_relaxed); }

namespace renut::frame_stats {
void TasmCityLifeFrame() {
  uint8_t *const base = g_base.load(std::memory_order_relaxed);
  if (!base) return;  // no city yet
  Auto &a = g_auto;
  const auto now = std::chrono::steady_clock::now();
  const int pct = REXCVAR_GET(tasm_city_density);
  if (pct != 0) {
    if (a.active) {  // Auto left: the game's own values back
      for (int i = 0; i < 2; ++i)
        if (Load(base, kLimits + 4 * i) == a.written[i]) Store(base, kLimits + 4 * i, a.wanted[i]);
      a.active = false;
    }
    a.last = {};
    return;
  }
  if (a.last != std::chrono::steady_clock::time_point{}) {
    const double ms = std::chrono::duration<double, std::milli>(now - a.last).count();
    if (ms < 500.0) a.ema_ms += (ms - a.ema_ms) * 0.1;  // a load's pause is not a frame
  }
  a.last = now;
  bool changed = false;
  for (int i = 0; i < 2; ++i) {
    const uint32_t v = Load(base, kLimits + 4 * i);
    if (!a.active || v != a.written[i]) {
      a.wanted[i] = v;
      changed = true;
    }
  }
  if (!a.active) {
    a.active = true;
    a.scale = 100;
    a.step = now;
  }
  if (now - a.step >= std::chrono::milliseconds(500)) {
    a.step = now;
    const int before = a.scale;
    if (a.ema_ms > 36.0) a.scale = std::max(50, a.scale - 5);
    else if (a.ema_ms < 34.5) a.scale = std::min(100, a.scale + 5);
    if (a.scale != before) {
      changed = true;
      const uint32_t n = a.logged++;
      if (n < 24 || (n & 127) == 0)
        REXLOG_INFO("[tasm] city life auto: {} % (frames {:.1f} ms; limits {} / {})", a.scale, a.ema_ms, a.wanted[0],
                    a.wanted[1]);
    }
  }
  if (!changed) return;
  for (int i = 0; i < 2; ++i) {
    const uint32_t v = Scaled(a.wanted[i], a.scale);
    a.written[i] = v;
    if (Load(base, kLimits + 4 * i) != v) Store(base, kLimits + 4 * i, v);
  }
}
}  // namespace renut::frame_stats

// tasm-nx (2026-12-10, the user: draw distance). The city is streamed in tiles; sub_8298F2A0 picks each tile's detail by
// its squared distance (on the ground plane) from the view: up to the tile's +40 the tile at all, +44 medium, +48 high,
// +52 one more step. sub_8298F190 copies the four from the tile manager (+404 ... +416; a tile's own +68 replaces the
// first) to every tile; it is called here between its loads and its copy. tasm_city_detail scales the distances (the
// squared ones by its square), so far tiles stay in a lower detail. Logged: the game's values (as distances) and how often.
REXCVAR_DEFINE_INT32(tasm_city_detail, 100, "TASM",
                     "Test: the city tiles' detail distances, in percent of the game's (100: as on the Xbox 360)")
    .range(40, 100);

namespace {
std::atomic<uint32_t> g_detail_calls{0};
}

extern "C" void TasmCityDetail(uint8_t *, uint32_t manager, double *base_d, double *medium, double *high, double *extra) {
  const uint32_t n = g_detail_calls.fetch_add(1, std::memory_order_relaxed);
  const int pct = REXCVAR_GET(tasm_city_detail);
  if (n < 12 || (n & 1023) == 0)
    REXLOG_INFO("[tasm] city detail #{} (manager {:08X}): distances {:.0f} / {:.0f} / {:.0f} / {:.0f} (tasm_city_detail {})",
                n, manager, std::sqrt(std::max(*base_d, 0.0)), std::sqrt(std::max(*medium, 0.0)),
                std::sqrt(std::max(*high, 0.0)), std::sqrt(std::max(*extra, 0.0)), pct);
  if (pct >= 100) return;
  const double s = double(pct) * double(pct) / 10000.0;
  *base_d *= s;
  *medium *= s;
  *high *= s;
  *extra *= s;
}
