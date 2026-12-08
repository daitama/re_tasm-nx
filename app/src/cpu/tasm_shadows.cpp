// tasm-nx (2026-12-08, the city's frame rate): the sun's two far shadow cascades drawn in turns, for
// tools/tasm_shadows.py. Of the city's 3700 draws a frame, 1820 are the sun's four shadow cascades, and 1650 of those the
// two far ones (each 1024x1024, in its own quarter of one 2048x2048 atlas). Every frame one of the two keeps the quarter
// drawn the frame before, together with the matrix it was drawn with: the shadows stay where they are in the world, and
// what is 60 m away moves in its shadow a frame later. The skipped one costs nothing: no culling, no commands, no draws.
//
// The game's parts: sub_8291ED28 (Main) sets one light's cascades up (its views, at most 4, in light+8...; a view's
// shadow block is at +640: light type, quarter (byte +4), bounding sphere +8, world to shadow +24, camera to shadow
// (transposed) +88, light direction +152, the atlas rectangle +280); sub_82A81810 (Main) puts a view in the frame's
// command list (begin 59, what is in it, end 60), sub_828109F0 and sub_828102B0 run 59 and 60 on the submitter thread.
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "renut_engine/gpu/banjo_renut_tuning.h"

REXCVAR_DEFINE_BOOL(tasm_shadow_far_alternate, true, "TASM",
                    "The sun's two far shadow cascades are drawn in turns, one a frame, each kept with its matrix for the "
                    "frame between: some 800 draws a frame less in the city (A/B target 256). Off: all four every frame");

namespace {
constexpr uint32_t kShadow = 640, kShadowSize = 296;
constexpr uint32_t kKept = kShadow + 5;  // a byte of padding after the quarter's number: 1 = this view is not drawn now
constexpr uint32_t kMainShadows = 644;   // the camera view's block; the cascades' matrices (transposed) at +112
constexpr uint32_t kDevice = 0x82DCEC20u;
constexpr int kAbTarget = 256;

// As the generated code's REX_RAW_ADDR.
uint8_t *At(uint8_t *base, uint32_t at) {
#if defined(_WIN32)
  return base + at + (at >= 0xE0000000u ? 0x1000u : 0u);
#else
  return base + at;
#endif
}
uint32_t Word(const uint8_t *p) {
  uint32_t v;
  std::memcpy(&v, p, 4);
  return __builtin_bswap32(v);
}
float Float(const uint8_t *p) {
  const uint32_t v = Word(p);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}
void PutFloat(uint8_t *p, float f) {
  uint32_t v;
  std::memcpy(&v, &f, 4);
  v = __builtin_bswap32(v);
  std::memcpy(p, &v, 4);
}

// One quarter of the atlas: what was last set up to be drawn there, and whether that is what is in it.
struct Quarter {
  uint8_t block[kShadowSize];
  uint32_t light = 0, camera = 0, cascade = 0;
  uint64_t setup = 0;  // of this block
  uint64_t drawn = 0;  // the setup whose draws went there last (0: something else's)
  bool kept = false;   // the last frame kept it
};
Quarter g_quarters[4];
uint64_t g_setups = 0;
uint32_t g_frames = 0;
std::atomic<uint32_t> g_kept{0}, g_drawn{0}, g_moved{0};
bool g_open_kept = false;  // the submitter's: the cascade it is in is a kept one

// The sphere of the part of the view the cascade covers, then and now: a camera cut or a fast turn draws it again.
bool SamePlace(const uint8_t *then, const uint8_t *now) {
  const float radius = Float(then + 20);
  float d2 = 0;
  for (int i = 0; i < 3; ++i) {
    const float d = Float(then + 8 + i * 4) - Float(now + 8 + i * 4);
    d2 += d * d;
  }
  const float dot = Float(then + 152) * Float(now + 152) + Float(then + 156) * Float(now + 156) +
                    Float(then + 160) * Float(now + 160);
  return radius > 0 && d2 < radius * radius * (0.2f * 0.2f) && std::fabs(Float(now + 20) - radius) < radius * 0.02f &&
         dot > 0.9999f && std::memcmp(then + 280, now + 280, 16) == 0;
}

void Report() {
  static auto next = std::chrono::steady_clock::now() + std::chrono::seconds(20);
  const auto now = std::chrono::steady_clock::now();
  if (now < next)
    return;
  next = now + std::chrono::seconds(20);
  REXLOG_INFO("[tasm] far sun shadows, last 20 s: {} drawn, {} kept a frame, {} drawn early (camera moved)",
              g_drawn.exchange(0), g_kept.exchange(0), g_moved.exchange(0));
}
}  // namespace

// The end of sub_8291ED28: the light's views are set up, nothing of them is drawn yet.
extern "C" void TasmShadowSetup(uint8_t *base, uint32_t light, uint32_t params) {
  const uint8_t *l = At(base, light);
  const uint32_t count = Word(l + 4);
  if (count > 4)
    return;
  const uint32_t camera = Word(At(base, params));
  const bool on = REXCVAR_GET(tasm_shadow_far_alternate) && count == 4 && l[48] != 0 &&
                  banjo::renut_gpu::g_ab_off.load(std::memory_order_relaxed) != kAbTarget;
  ++g_frames;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t view_at = Word(l + 8 + i * 4);
    if (!view_at)
      continue;
    uint8_t *view = At(base, view_at);
    view[kKept] = 0;
    const uint32_t q = view[kShadow + 4];
    if (q >= 4)
      continue;
    uint8_t *block = view + kShadow;
    Quarter &quarter = g_quarters[q];
    const bool same = quarter.setup && quarter.drawn == quarter.setup && quarter.light == light &&
                      quarter.camera == camera && quarter.cascade == i && !quarter.kept;
    if (on && i >= 2 && same && (g_frames & 1) == (i & 1)) {
      if (SamePlace(quarter.block, block)) {
        std::memcpy(block, quarter.block, kShadowSize);
        // Camera to shadow: this frame's camera to world, then the world to shadow the quarter was drawn with.
        const uint8_t *to_world = At(base, params + 8);
        float a[4][4], b[4][4];
        for (int r = 0; r < 4; ++r)
          for (int c = 0; c < 4; ++c) {
            a[r][c] = Float(to_world + r * 16 + c * 4);
            b[r][c] = Float(block + 24 + r * 16 + c * 4);
          }
        uint8_t *in_camera = At(base, camera + kMainShadows + 112 + q * 64);
        for (int r = 0; r < 4; ++r)
          for (int c = 0; c < 4; ++c) {
            PutFloat(block + 88 + c * 16 + r * 4,
                     a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c] + a[r][3] * b[3][c]);
            PutFloat(in_camera + c * 16 + r * 4, b[r][c]);
          }
        view[kKept] = 1;
        quarter.kept = true;
        g_kept.fetch_add(1, std::memory_order_relaxed);
        continue;
      }
      g_moved.fetch_add(1, std::memory_order_relaxed);
    }
    std::memcpy(quarter.block, block, kShadowSize);
    quarter.light = light;
    quarter.camera = camera;
    quarter.cascade = i;
    quarter.setup = ++g_setups;
    quarter.drawn = 0;
    quarter.kept = false;
    if (i >= 2)
      g_drawn.fetch_add(1, std::memory_order_relaxed);
  }
  Report();
}

// sub_82A81810, a shadow view going into the command list: false leaves out what is in it.
extern "C" bool TasmShadowDraws(uint8_t *base, uint32_t view_at) {
  const uint8_t *view = At(base, view_at);
  const uint8_t *block = view + kShadow;
  const bool sun = Word(block) == 0;
  if (sun && view[kKept] == 1)
    return false;
  // Which quarters it draws over (a lamp's shadow may use the sun's atlas too).
  const float x = Float(block + 280), y = Float(block + 284), w = Float(block + 288), h = Float(block + 292);
  for (uint32_t q = 0; q < 4; ++q) {
    if (sun && block[4] == q) {
      g_quarters[q].drawn = g_quarters[q].setup;
      continue;
    }
    const float qx = (q & 1) * 0.5f, qy = (q >> 1) * 0.5f;
    if (x < qx + 0.5f && x + w > qx && y < qy + 0.5f && y + h > qy)
      g_quarters[q].drawn = 0;
  }
  return true;
}

// The submitter at a shadow's begin: true for a kept one, whose atlas rectangle alone goes to the pixel shader's
// constants (c67 and up), as sub_828109F0 ends.
extern "C" bool TasmShadowBegin(uint8_t *base, uint32_t node) {
  const uint8_t *view = At(base, Word(At(base, node + 12)));
  const uint8_t *block = view + kShadow;
  g_open_kept = Word(block) == 0 && view[kKept] == 1;
  if (!g_open_kept)
    return false;
  const float x = Float(block + 280), y = Float(block + 284), w = Float(block + 288), h = Float(block + 292);
  const uint32_t c = 67u + block[4];
  uint8_t *device = At(base, Word(At(base, kDevice)));
  uint8_t *constant = device + 6016 + c * 16;
  PutFloat(constant, w * 0.5f);
  PutFloat(constant + 4, h * -0.5f);
  PutFloat(constant + 8, x + w * 0.5f);
  PutFloat(constant + 12, y + h * 0.5f);
  uint64_t dirty;
  std::memcpy(&dirty, device + 8, 8);
  dirty |= __builtin_bswap64((uint64_t(1) << 63) >> (c >> 2));
  std::memcpy(device + 8, &dirty, 8);
  return true;
}

// And at its end (sub_828102B0): true when there is nothing to copy to the atlas.
extern "C" bool TasmShadowEnd() { return g_open_kept; }
