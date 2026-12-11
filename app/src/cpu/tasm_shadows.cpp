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
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "renut_engine/gpu/banjo_renut_tuning.h"

REXCVAR_DEFINE_BOOL(tasm_shadow_far_alternate, true, "TASM",
                    "The sun's two far shadow cascades are drawn in turns, one a frame, each kept with its matrix for the "
                    "frame between: some 800 draws a frame less in the city (A/B target 256). Off: all four every frame");
// tasm-nx (2026-12-11, the user: "Oke mulai opsi 1-3"): each far cascade drawn once every this many frames instead of
// every other one (the two in different frames), kept with its matrix in between; still drawn early when its cover
// moves (SamePlace). 2: as before.
REXCVAR_DEFINE_INT32(tasm_shadow_far_interval, 4, "TASM",
                     "With tasm_shadow_far_alternate: each of the sun's two far shadow cascades is drawn once every this "
                     "many frames (2: every other frame, as before; 4: about 400 draws a frame less again in the city)")
    .range(2, 8);
// And their small casters (tasm_cull.cpp asks TasmShadowFarSmall): a box whose largest half size is under this many
// metres is left out of a far cascade (60 m and further from the camera). 0: every caster drawn.
REXCVAR_DEFINE_BOOL(tasm_shadow_far_diag, false, "TASM",
                    "Diagnostic: the box tests' planes by their distance from the far cascades' views, every 20 s");
REXCVAR_DEFINE_DOUBLE(tasm_shadow_far_small_m, 1.0, "TASM",
                      "Objects smaller than this (largest half size, metres) cast no shadow in the sun's two far "
                      "cascades: people, signs, small props further than some 60 m. 0: all of them");

namespace {
constexpr uint32_t kShadow = 640, kShadowSize = 296;
constexpr uint32_t kKept = kShadow + 5;  // a byte of padding after the quarter's number: 1 = this view is not drawn now
constexpr uint32_t kMainShadows = 644;   // the camera view's block; the cascades' matrices (transposed) at +112
constexpr uint32_t kDevice = 0x82DCEC20u;
constexpr uint32_t kFarPlanesBefore = 668;  // a cascade's culling planes, before its view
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
  uint32_t kept = 0;   // frames kept in a row since it was drawn
};
Quarter g_quarters[4];
uint64_t g_setups = 0;
uint32_t g_frames = 0;
std::atomic<uint32_t> g_kept{0}, g_drawn{0}, g_moved{0};
bool g_open_kept = false;  // the submitter's: the cascade it is in is a kept one
// The far cascades' views being culled this frame (0: none), for TasmShadowFarSmall on the job threads.
std::atomic<uint32_t> g_far_view[2] = {0, 0};
std::atomic<uint32_t> g_small_left{0}, g_far_tests{0};
float g_small_m = -1.0f;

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

// tasm_shadow_far_diag: the planes' distances from the far views (the 16 most met), and the tests in all.
std::mutex g_diag_lock;
struct Delta { int64_t delta; uint32_t count; };
Delta g_deltas[16];
uint32_t g_diag_calls = 0, g_diag_no_view = 0;
void DiagNote(uint32_t planes) {
  const uint32_t v0 = g_far_view[0].load(std::memory_order_relaxed), v1 = g_far_view[1].load(std::memory_order_relaxed);
  std::lock_guard<std::mutex> hold(g_diag_lock);
  ++g_diag_calls;
  if (!v0 && !v1) {
    ++g_diag_no_view;
    return;
  }
  int64_t best = INT64_MAX;
  for (uint32_t v : {v0, v1})
    if (v && std::llabs(int64_t(planes) - int64_t(v)) < std::llabs(best))
      best = int64_t(planes) - int64_t(v);
  if (std::llabs(best) > (1 << 24))
    best = best > 0 ? (1 << 24) : -(1 << 24);
  Delta *low = &g_deltas[0];
  for (Delta &d : g_deltas) {
    if (d.count && d.delta == best) {
      ++d.count;
      return;
    }
    if (d.count < low->count)
      low = &d;
  }
  *low = {best, 1};
}
void DiagReport() {
  std::lock_guard<std::mutex> hold(g_diag_lock);
  std::string s;
  for (Delta &d : g_deltas)
    if (d.count)
      s += fmt::format(" {:+}x{}", d.delta, d.count);
  REXLOG_INFO("[tasm] far shadow planes diag: {} box tests, {} with no far view; nearest planes - view:{}", g_diag_calls,
              g_diag_no_view, s);
  g_diag_calls = g_diag_no_view = 0;
  for (Delta &d : g_deltas)
    d = {};
}

void Report() {
  static auto next = std::chrono::steady_clock::now() + std::chrono::seconds(20);
  const auto now = std::chrono::steady_clock::now();
  if (now < next)
    return;
  next = now + std::chrono::seconds(20);
  REXLOG_INFO("[tasm] far sun shadows, last 20 s: {} drawn, {} kept a frame, {} drawn early (camera moved); "
              "culling tests in them {}, small casters left out {}",
              g_drawn.exchange(0), g_kept.exchange(0), g_moved.exchange(0), g_far_tests.exchange(0),
              g_small_left.exchange(0));
  if (REXCVAR_GET(tasm_shadow_far_diag))
    DiagReport();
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
  static const uint32_t interval = uint32_t(REXCVAR_GET(tasm_shadow_far_interval));
  const bool sun = count == 4 && l[48] != 0;
  if (sun) {
    ++g_frames;
    g_far_view[0].store(0, std::memory_order_relaxed);
    g_far_view[1].store(0, std::memory_order_relaxed);
  }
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
    // Cascade 2 is drawn at frame 0 of every 'interval', cascade 3 halfway; at most interval - 1 kept in a row.
    const bool same = quarter.setup && quarter.drawn == quarter.setup && quarter.light == light &&
                      quarter.camera == camera && quarter.cascade == i && quarter.kept + 1 < interval;
    const bool turn = (g_frames + (i == 3 ? interval / 2 : 0)) % interval == 0;
    if (on && i >= 2 && same && !turn) {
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
        ++quarter.kept;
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
    quarter.kept = 0;
    if (i >= 2) {
      g_drawn.fetch_add(1, std::memory_order_relaxed);
      if (sun)
        g_far_view[i - 2].store(view_at, std::memory_order_relaxed);
    }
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

// tasm_cull.cpp's box test (sub_82924E50) on a job thread: true when the planes are a far cascade's being culled now
// (inside its view, below the shadow block) and the box (centre, half size) is a small caster, which is then left out.
bool TasmShadowFarSmall(const uint8_t *box, uint32_t planes) {
  if (g_small_m < 0.0f)
    g_small_m = float(REXCVAR_GET(tasm_shadow_far_small_m));
  static const bool diag = REXCVAR_GET(tasm_shadow_far_diag);
  if (diag)
    DiagNote(planes);
  if (g_small_m <= 0.0f || !REXCVAR_GET(tasm_shadow_far_alternate))
    return false;
  for (int i = 0; i < 2; ++i) {
    const uint32_t view = g_far_view[i].load(std::memory_order_relaxed);
    // The cascade's culling planes are 668 bytes before its view (tasm_shadow_far_diag, Ryujinx 2026-12-11: as many tests
    // there as at each near cascade's planes, nothing inside the view).
    if (!view || planes != view - kFarPlanesBefore)
      continue;
    g_far_tests.fetch_add(1, std::memory_order_relaxed);
    const float big = std::fmax(std::fmax(Float(box + 12), Float(box + 16)), Float(box + 20));
    if (big < g_small_m) {
      g_small_left.fetch_add(1, std::memory_order_relaxed);
      return true;
    }
    return false;
  }
  return false;
}
