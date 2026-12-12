// tasm-nx (2026-12-12, the user: "lakukan saja semuanya hingga sudah tidak ada opsi optimasi lebih lanjut, tapi tetap
// dibuat opsi, bisa dibuat di toml saja"): the options that take load away at the picture's cost, all off by default
// (docs/tasm-notes.md 80). In a file of their own, called from the ends of lines that were there: GCC's profile of the
// files around them goes by line numbers.
#include <cmath>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DEFINE_INT32(tasm_cull_small, 0, "TASM",
                     "NOT exact: what is smaller on the screen than this is not drawn: its radius in thousandths of its "
                     "distance (at 540 lines 3 is about 2 pixels of radius, 10 about 6, 30 about 18). Less work for the game's "
                     "threads, the render thread and the GPU. Buildings are made of small panels: far walls go too, their ledges "
                     "stay in the sky (notes 80). 0: all drawn")
    .range(0, 200);
REXCVAR_DEFINE_INT32(tasm_city_distance, 0, "TASM",
                     "NOT exact: how far the city is drawn at all, in percent of the game's 600 m, taken when an area is "
                     "loaded. 0: as tasm_city_detail has it")
    .range(0, 100);
REXCVAR_DEFINE_INT32(tasm_shadow_mid_interval, 1, "TASM",
                     "NOT exact, with tasm_shadow_far_alternate: the sun's second shadow cascade is drawn once every this "
                     "many frames (1: every frame)")
    .range(1, 60);
REXCVAR_DEFINE_INT32(tasm_shadow_keep_move, 20, "TASM",
                     "How far the view may move before a kept shadow cascade is drawn again early, in percent of the "
                     "cascade's radius; higher: fewer redraws while swinging, shadows missing at the far edge for a moment")
    .range(5, 90);
REXCVAR_DEFINE_INT32(tasm_post_fx_off, 0, "TASM",
                     "NOT exact: the game's post effects left out, as a sum of: 1 bloom, 2 depth of field, 4 motion blur, 8 "
                     "radial blur, 16 fog, 64 heat haze, 256 colour grading, 2048 edge filter, 4096 halo, 8192 camera "
                     "motion blur, 32768 bokeh, 65536 SSAO, 131072 god rays, 262144 the game's FXAA")
    .range(0, 0x7FFFF);
REXCVAR_DEFINE_DOUBLE(tasm_texture_lod_bias, 0.0, "TASM",
                      "NOT exact: textures read this many mip levels lower (1: half the size, 2: a quarter): blurrier, less "
                      "memory traffic. Read at start")
    .range(0.0, 4.0)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

int g_tasm_small = 0;  // src/cpu/tasm_cull.cpp looks before it calls
namespace {
std::atomic<uint64_t> g_tests{0}, g_left_out{0}, g_no_near{0};

uint8_t *At(uint8_t *base, uint32_t at) {  // as the generated code's REX_RAW_ADDR
#if defined(_WIN32)
  return base + at + (at >= 0xE0000000u ? 0x1000u : 0u);
#else
  return base + at;
#endif
}
float Float(const uint8_t *p) {
  uint32_t v;
  std::memcpy(&v, p, 4);
  v = __builtin_bswap32(v);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}

// The near plane of the view whose planes a test was given. They point out of the view (a box is out when its centre's
// side is over its reach), so in a perspective view the near plane's normal leans towards all four sides' (they tilt
// backwards) and is against the far one's. A sun's shadow view has square corners: none found, nothing left out.
struct View {
  uint32_t at = 0;
  uint8_t bytes[96] = {};
  bool found = false;
  float x = 0, y = 0, z = 0, w = 0;
};
thread_local View t_view;

void Look(View &v, uint32_t at, const uint8_t *p) {
  v.at = at;
  std::memcpy(v.bytes, p, 96);
  v.found = false;
  float n[6][4];
  for (int i = 0; i < 6; ++i) {
    for (int k = 0; k < 4; ++k)
      n[i][k] = Float(p + i * 16 + k * 4);
    const float length = std::sqrt(n[i][0] * n[i][0] + n[i][1] * n[i][1] + n[i][2] * n[i][2]);
    if (!(length > 1e-6f) || !std::isfinite(length))
      return;
    for (float &f : n[i])
      f /= length;
  }
  for (int i = 0; i < 6; ++i) {
    int towards = 0;
    for (int k = 0; k < 6; ++k)
      towards += k != i && n[i][0] * n[k][0] + n[i][1] * n[k][1] + n[i][2] * n[k][2] > 0.02f;
    if (towards == 4) {
      v.found = true;
      v.x = n[i][0], v.y = n[i][1], v.z = n[i][2], v.w = n[i][3];
      return;
    }
  }
}
}  // namespace

// A box that is inside the view: true when it is too small to be drawn. Only while tasm_cull_small is set.
bool TasmSmallBox(uint8_t *base, uint32_t box_at, uint32_t planes_at) {
  const uint8_t *p = At(base, planes_at);
  View &v = t_view;
  if (v.at != planes_at || std::memcmp(v.bytes, p, 96) != 0)
    Look(v, planes_at, p);
  g_tests.fetch_add(1, std::memory_order_relaxed);
  if (!v.found) {
    g_no_near.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  const uint8_t *b = At(base, box_at);
  const float depth = -(v.x * Float(b) + v.y * Float(b + 4) + v.z * Float(b + 8) + v.w);
  const float ex = Float(b + 12), ey = Float(b + 16), ez = Float(b + 20);
  const float limit = depth * float(g_tasm_small) * 0.001f;
  if (!(depth > 0.0f) || !(ex * ex + ey * ey + ez * ez < limit * limit))
    return false;
  g_left_out.fetch_add(1, std::memory_order_relaxed);
  return true;
}

// At every game frame (TasmGpuFrame, src/cpu/tasm_gpu_test.cpp).
uint32_t TasmLightFrame() {
  g_tasm_small = REXCVAR_GET(tasm_cull_small);
  if (g_tasm_small) {
    static auto next = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    const auto now = std::chrono::steady_clock::now();
    if (now >= next) {
      next = now + std::chrono::seconds(20);
      REXLOG_INFO("[tasm] small things (tasm_cull_small {}), last 20 s: {} boxes in a view, {} left out; {} in a view "
                  "without a near plane", g_tasm_small, g_tests.exchange(0), g_left_out.exchange(0), g_no_near.exchange(0));
    }
  }
  return uint32_t(REXCVAR_GET(tasm_post_fx_off));
}
uint32_t TasmShadowMid() { return uint32_t(REXCVAR_GET(tasm_shadow_mid_interval)); }
float TasmShadowKeep() { return float(REXCVAR_GET(tasm_shadow_keep_move)) * 0.01f; }
extern "C" double TasmCityDistance(double s) {  // the base distance's scale (squared)
  const double pct = double(REXCVAR_GET(tasm_city_distance));
  return pct > 0.0 ? pct * pct / 10000.0 : s;
}
namespace renut::gpu {
float TasmLodBiasRead() {
  static const float bias = float(REXCVAR_GET(tasm_texture_lod_bias));
  return bias;
}
}  // namespace renut::gpu
