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
#include <cstring>
#include <mutex>

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DEFINE_INT32(tasm_city_density, 0, "TASM",
                     "People and cars in the city, in percent of the game's own limits (100: as on the Xbox 360), taken "
                     "when an area of the city is loaded. 0: Auto, lowered (to 50 %) only while frames are slow")
    .range(0, 100);
REXCVAR_DEFINE_INT32(tasm_city_detail, 0, "TASM",
                     "The city's detail distance, in percent of the game's (100: as on the Xbox 360), taken when an area "
                     "of the city is loaded. 0: Auto, lowered (to tasm_city_detail_auto_lowest) only while frames are "
                     "slow and the crowds are already at their lowest, or first while the render thread is the limit")
    .range(0, 100);
// tasm-nx (2026-12-11, the user: "Oke mulai opsi 1-3"): how far the detail Auto may go (was 60; 50 was looked at in
// Ryujinx, cityd50: middle-distance buildings coarser, 16.2 -> 18.5 fps).
REXCVAR_DEFINE_INT32(tasm_city_detail_auto_lowest, 50, "TASM",
                     "The lowest detail distance the Auto city detail goes to while frames are slow, in percent")
    .range(10, 100); REXCVAR_DEFINE_INT32(tasm_city_detail_auto_highest, 100, "TASM", "The highest detail distance the Auto city detail goes back up to, in percent (notes 82)").range(10, 100);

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
using Clock = std::chrono::steady_clock;
struct Frames {  // the game's frame time, smoothed; the render thread's and the GPU's too
  double ema_ms = 33.3, render_ms = 0.0, gpu_ms = 0.0;
  Clock::time_point last{};
} g_frames;
// 2026-12-11 (console test 17b, notes 69): with the crowds lowered the game thread was no longer the city's limit; the
// port's render thread was (36 ms a frame, about 8.6 us a draw, over the GPU in 68 % of the heavy windows). Fewer
// people takes little off it; a shorter detail distance (fewer tiles drawn in detail) does. So while the render thread
// is the slower of the two and over a frame's time, Auto lowers the detail first and the crowds only after it.
bool RenderBound() { return g_frames.render_ms > 32.0 && g_frames.render_ms > g_frames.gpu_ms + 1.0; }
struct Auto {
  bool active = false;
  uint32_t wanted[2] = {}, written[2] = {};
  int scale = 100;
  Clock::time_point step{};
  uint32_t logged = 0;
} g_auto;

// The city tiles' detail distances (see TasmCityDetail below). Auto: the medium, high and extra distances of every tile
// entry written while the game plays; the base one (whether a tile is there at all) stays the game's.
struct Detail {
  std::mutex lock;
  bool valid = false;                 // the entries are the ones the last area load made
  uint32_t manager = 0, entries = 0, count = 0;
  float game[3] = {};                 // the game's squared distances (+44, +48, +52)
  uint32_t written[3] = {};           // what the entries hold now (as stored, before the byte swap)
  int scale = 100, applied = 100;
  Clock::time_point step{};
  uint32_t logged = 0;
} g_detail;
constexpr uint32_t kEntrySize = 56, kEntryFirst = 44;
int DetailLowest() { return REXCVAR_GET(tasm_city_detail_auto_lowest); } int DetailHighest() { return std::max(DetailLowest(), int(REXCVAR_GET(tasm_city_detail_auto_highest))); }
// The detail Auto's scale, for DensityFrame; 0 while it cannot move (no area, or set by hand).
std::atomic<int> g_detail_scale{0};

uint32_t Bits(float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  return u;
}
float Scaled2(float squared, int pct) { return float(double(squared) * pct * pct / 10000.0); }

// Every entry's three distances, when the first entry still holds what was written there last (else the area is gone).
void WriteDetail(uint8_t *base, Detail &d, int pct) {
  if (Load(base, d.manager + 424) != d.entries || Load(base, d.manager + 384) != d.count) {
    d.valid = false;
    return;
  }
  for (uint32_t k = 0; k < 3; ++k)
    if (Load(base, d.entries + kEntryFirst + 4 * k) != d.written[k]) {
      d.valid = false;
      return;
    }
  uint32_t v[3];
  for (uint32_t k = 0; k < 3; ++k) v[k] = Bits(Scaled2(d.game[k], pct));
  for (uint32_t e = 0; e < d.count; ++e)
    for (uint32_t k = 0; k < 3; ++k) Store(base, d.entries + e * kEntrySize + kEntryFirst + 4 * k, v[k]);
  for (uint32_t k = 0; k < 3; ++k) d.written[k] = v[k];
  d.applied = pct;
}

void DensityFrame(uint8_t *base, Clock::time_point now, double ema) {
  Auto &a = g_auto;
  const int pct = REXCVAR_GET(tasm_city_density);
  if (pct != 0) {
    if (a.active) {  // Auto left: the game's own values back
      for (int i = 0; i < 2; ++i)
        if (Load(base, kLimits + 4 * i) == a.written[i]) Store(base, kLimits + 4 * i, a.wanted[i]);
      a.active = false;
    }
    return;
  }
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
    // The render thread the limit: the crowds wait until the detail is as low as it goes (DetailFrame).
    const bool detail_first = RenderBound() && g_detail_scale.load(std::memory_order_relaxed) > DetailLowest();
    if (ema > 36.0 && !detail_first) a.scale = std::max(50, a.scale - 5);
    else if (ema < 34.5) a.scale = std::min(100, a.scale + 5);
    if (a.scale != before) {
      changed = true;
      const uint32_t n = a.logged++;
      if (n < 24 || (n & 127) == 0)
        REXLOG_INFO("[tasm] city life auto: {} % (frames {:.1f} ms; render thread {:.1f}, GPU {:.1f}; limits {} / {})",
                    a.scale, ema, g_frames.render_ms, g_frames.gpu_ms, a.wanted[0], a.wanted[1]);
    }
  }
  if (!changed) return;
  for (int i = 0; i < 2; ++i) {
    const uint32_t v = Scaled(a.wanted[i], a.scale);
    a.written[i] = v;
    if (Load(base, kLimits + 4 * i) != v) Store(base, kLimits + 4 * i, v);
  }
}

// Slower than the crowds (a tile's detail changing means streaming), and only once the crowds are as low as they go
// (or set by hand), or first while the render thread is the limit (RenderBound): 10 % every 2 s, to tasm_city_detail_auto_lowest (50 %); back up
// while frames are fast.
void DetailFrame(uint8_t *base, Clock::time_point now, double ema, int pct);
}  // namespace

void TasmGpuFrame();

void TasmCityLifeBase(uint8_t *base) { g_base.store(base, std::memory_order_relaxed); }

namespace renut::frame_stats {
void TasmRenderGpuMs(double &render, double &gpu);  // renut_engine/perf/frame_stats.cpp
void TasmCityLifeFrame() {
  TasmGpuFrame();  // src/cpu/tasm_gpu_test.cpp
  uint8_t *const base = g_base.load(std::memory_order_relaxed);
  if (!base) return;  // no city yet
  const auto now = Clock::now();
  Frames &f = g_frames;
  if (f.last != Clock::time_point{}) {
    const double ms = std::chrono::duration<double, std::milli>(now - f.last).count();
    if (ms < 500.0) {  // a load's pause is not a frame
      f.ema_ms += (ms - f.ema_ms) * 0.1;
      double render = 0.0, gpu = 0.0;
      TasmRenderGpuMs(render, gpu);
      f.render_ms += (render - f.render_ms) * 0.1;
      f.gpu_ms += (gpu - f.gpu_ms) * 0.1;
    }
  }
  f.last = now;
  DensityFrame(base, now, f.ema_ms);
  DetailFrame(base, now, f.ema_ms, REXCVAR_GET(tasm_city_detail));
}
}  // namespace renut::frame_stats

// tasm-nx (2026-12-10, the user: draw distance, then "Mungkinkah dibuat menjadi auto?"). The city is streamed in tiles;
// sub_8298F2A0 picks each tile's detail by its squared distance (on the ground plane) from the view: up to the entry's
// +40 the tile at all, +44 medium, +48 high, +52 one more step (the entries: 56 bytes, the manager's +424, their number
// +384). sub_8298F190 copies the four from the tile manager (+404 ... +416; a tile's own +68 replaces the first) to every
// entry, once per area load (the game's: 600, 200, 100, 400); it calls TasmCityDetail between its loads and its copy.
// tasm_city_detail (defined at the top) scales the distances (the squared ones by its square) there; 0 (Auto) leaves
// them and lets TasmCityLifeFrame move the three later ones in the entries.

namespace {
std::atomic<uint32_t> g_detail_calls{0};

void DetailFrame(uint8_t *base, Clock::time_point now, double ema, int pct) {
  Detail &d = g_detail;
  std::lock_guard<std::mutex> hold(d.lock);
  if (!d.valid || pct != 0) g_detail_scale.store(0, std::memory_order_relaxed);
  if (!d.valid) return;
  if (pct != 0) {  // Auto left: the game's distances back (taken again at the next load in any case)
    if (d.applied != 100) WriteDetail(base, d, 100);
    d.scale = 100;
    return;
  }
  if (now - d.step < std::chrono::seconds(2)) return;
  d.step = now;
  const bool crowds_low =
      REXCVAR_GET(tasm_city_density) != 0 || (g_auto.active && g_auto.scale <= 50) || RenderBound();
  const int before = d.scale = std::min(d.scale, DetailHighest());
  if (ema > 36.0 && crowds_low) d.scale = std::max(DetailLowest(), d.scale - 10);
  else if (ema < 34.5) d.scale = std::min(DetailHighest(), d.scale + 10);
  g_detail_scale.store(d.scale, std::memory_order_relaxed);
  if (d.scale == d.applied) return;
  WriteDetail(base, d, d.scale);
  if (d.scale != before) {
    const uint32_t n = d.logged++;
    if (n < 24 || (n & 127) == 0)
      REXLOG_INFO("[tasm] city detail auto: {} % (frames {:.1f} ms; render thread {:.1f}, GPU {:.1f}){}", d.scale, ema,
                  g_frames.render_ms, g_frames.gpu_ms, d.valid ? "" : "; area gone");
  }
}
}  // namespace

extern "C" double TasmCityDistance(double s); extern "C" void TasmCityDetail(uint8_t *base, uint32_t manager, double *base_d, double *medium, double *high,
                               double *extra) {
  const uint32_t n = g_detail_calls.fetch_add(1, std::memory_order_relaxed);
  const int pct = REXCVAR_GET(tasm_city_detail);
  if (n < 12 || (n & 1023) == 0)
    REXLOG_INFO("[tasm] city detail #{} (manager {:08X}): distances {:.0f} / {:.0f} / {:.0f} / {:.0f} (tasm_city_detail {})",
                n, manager, std::sqrt(std::max(*base_d, 0.0)), std::sqrt(std::max(*medium, 0.0)),
                std::sqrt(std::max(*high, 0.0)), std::sqrt(std::max(*extra, 0.0)), pct);
  {
    Detail &d = g_detail;
    std::lock_guard<std::mutex> hold(d.lock);
    d.manager = manager;
    d.entries = Load(base, manager + 424);
    d.count = Load(base, manager + 384);
    d.game[0] = float(*medium);
    d.game[1] = float(*high);
    d.game[2] = float(*extra);
    for (int k = 0; k < 3; ++k) d.written[k] = Bits(d.game[k]);  // what the copy is about to write
    d.applied = 100;
    d.valid = pct == 0 && d.count != 0 && d.entries >= 0x40000000u;
    d.step = Clock::now();
  }
  if (pct == 0 || pct >= 100) { *base_d *= TasmCityDistance(1.0); return; }  // tasm_light.cpp
  const double s = double(std::max(pct, 10)) * double(std::max(pct, 10)) / 10000.0;
  *base_d *= TasmCityDistance(s);
  *medium *= s;
  *high *= s;
  *extra *= s;
}

uint32_t TasmCityDetailCalls() { return g_detail_calls.load(std::memory_order_relaxed); }  // for src/cpu/tasm_gpu_test.cpp
