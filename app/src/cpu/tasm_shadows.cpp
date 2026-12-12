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
// tasm-nx (2026-12-11, the user: "Oke mulai opsi 1-3"): each far cascade drawn once every this many frames instead of
// every other one (the two in different frames), kept with its matrix in between; still drawn early when its cover
// moves (SamePlace). 2: as before.
REXCVAR_DEFINE_INT32(tasm_shadow_far_interval, 6, "TASM",
                     "With tasm_shadow_far_alternate: each of the sun's two far shadow cascades is drawn once every this "
                     "many frames (2: every other frame, as before; 4: about 400 draws a frame less again in the city; 6, the default since console test 19 found 4 faster: some 140 less again)")
    .range(2, 120);
// tasm-nx (2026-12-11, option 2 again): the characters' draws (a vertex declaration with blend weights or indices:
// people, villains, animals) left out of the two far cascades, on the submitter thread between the cascade's begin and
// end (TasmShadowBegin / TasmShadowEnd), at the D3D draw hooks (renut_engine/gpu/d3d/hooks/draw.cpp): the renderer
// never sees them, as if the game had not drawn them. Buildings and cars keep their shadows.
// Off by default: Ryujinx 2026-12-11 (shadT0 / shadT100), leaving out the far cascades' draws of at most 100 indices took
// ~300 draws a frame away but made the render thread slower (63 -> 78 ms a frame): a draw left out costs the next one
// more than it saves. The two switches stay for measuring.
REXCVAR_DEFINE_BOOL(tasm_shadow_far_skip_characters, false, "TASM",
                    "People and other skinned meshes cast no shadow in the sun's two far cascades (60 m and further)");
REXCVAR_DEFINE_INT32(tasm_shadow_far_skip_indices, 0, "TASM",
                     "Draws of at most this many indices (or vertices) cast no shadow in the sun's two far cascades: "
                     "small props further than some 60 m. 0: all drawn")
    .range(0, 100000);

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
  uint32_t kept = 0;   // frames kept in a row since it was drawn
};
Quarter g_quarters[4];
uint64_t g_setups = 0;
uint32_t g_frames = 0;
std::atomic<uint32_t> g_kept{0}, g_drawn{0}, g_moved{0};
bool g_open_kept = false;  // the submitter's: the cascade it is in is a kept one

// The sphere of the part of the view the cascade covers, then and now: a camera cut or a fast turn draws it again.
bool SamePlace(const uint8_t *then, const uint8_t *now, float keep) {
  const float radius = Float(then + 20);
  float d2 = 0;
  for (int i = 0; i < 3; ++i) {
    const float d = Float(then + 8 + i * 4) - Float(now + 8 + i * 4);
    d2 += d * d;
  }
  const float dot = Float(then + 152) * Float(now + 152) + Float(then + 156) * Float(now + 156) +
                    Float(then + 160) * Float(now + 160);
  return radius > 0 && d2 < radius * radius * (keep * keep) && std::fabs(Float(now + 20) - radius) < radius * 0.02f &&
         dot > 0.9999f && std::memcmp(then + 280, now + 280, 16) == 0;
}

// The submitter's: inside a far cascade being drawn now. And what went through the draw hooks there.
thread_local bool t_far_open = false;
std::atomic<uint32_t> g_far_quarters{0};
std::atomic<uint32_t> g_far_draws{0}, g_far_skinned{0}, g_far_left{0}, g_far_small{0};
std::atomic<uint32_t> g_far_bucket[6] = {};  // the others by indices: <= 36, 100, 300, 1000, 3000, more
uint8_t *g_base = nullptr;  // the guest memory's (TasmShadowSetup's), set before any cascade can open
uint32_t g_last_decl = 0;
bool g_last_skinned = false;

void Report() {
  static auto next = std::chrono::steady_clock::now() + std::chrono::seconds(20);
  const auto now = std::chrono::steady_clock::now();
  if (now < next)
    return;
  next = now + std::chrono::seconds(20);
  REXLOG_INFO("[tasm] far sun shadows, last 20 s: {} drawn, {} kept a frame, {} drawn early (camera moved); "
              "draws in them {}, skinned {}, left out {} (small {}); the others by indices <=36 {}, <=100 {}, <=300 {}, "
              "<=1000 {}, <=3000 {}, more {}",
              g_drawn.exchange(0), g_kept.exchange(0), g_moved.exchange(0), g_far_draws.exchange(0),
              g_far_skinned.exchange(0), g_far_left.exchange(0), g_far_small.exchange(0), g_far_bucket[0].exchange(0),
              g_far_bucket[1].exchange(0), g_far_bucket[2].exchange(0), g_far_bucket[3].exchange(0),
              g_far_bucket[4].exchange(0), g_far_bucket[5].exchange(0));
}
}  // namespace

// The end of sub_8291ED28: the light's views are set up, nothing of them is drawn yet.
uint32_t TasmShadowMid(); float TasmShadowKeep(); /* tasm_light.cpp */ extern "C" void TasmShadowSetup(uint8_t *base, uint32_t light, uint32_t params) {
  const uint8_t *l = At(base, light);
  const uint32_t count = Word(l + 4);
  if (count > 4)
    return;
  g_base = base;
  const uint32_t camera = Word(At(base, params));
  const bool on = REXCVAR_GET(tasm_shadow_far_alternate) && count == 4 && l[48] != 0 &&
                  banjo::renut_gpu::g_ab_off.load(std::memory_order_relaxed) != kAbTarget;
  static const uint32_t interval = uint32_t(REXCVAR_GET(tasm_shadow_far_interval));
  const bool sun = count == 4 && l[48] != 0; const uint32_t mid = TasmShadowMid(); const float keep = TasmShadowKeep();
  if (sun)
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
    Quarter &quarter = g_quarters[q]; const uint32_t every = i == 1 ? mid : interval;
    // Cascade 2 is drawn at frame 0 of every 'interval', cascade 3 halfway; at most interval - 1 kept in a row.
    const bool same = quarter.setup && quarter.drawn == quarter.setup && quarter.light == light &&
                      quarter.camera == camera && quarter.cascade == i && quarter.kept + 1 < every;
    const bool turn = (g_frames + (i == 3 ? interval / 2 : 0)) % every == 0;
    if (on && i >= (mid > 1 ? 1u : 2u) && same && !turn) {
      if (SamePlace(quarter.block, block, keep)) {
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
        g_far_quarters.fetch_or(1u << q, std::memory_order_relaxed);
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
  t_far_open = !g_open_kept && Word(block) == 0 && block[4] < 4 &&
               (g_far_quarters.load(std::memory_order_relaxed) >> block[4] & 1);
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
extern "C" bool TasmShadowEnd() {
  t_far_open = false;
  return g_open_kept;
}

// The D3D draw hooks (renut_engine/gpu/d3d/hooks/draw.cpp), on the thread that draws: true leaves the draw out.
extern "C" bool TasmShadowFarSkip(uint32_t device_at, uint32_t count) {
  if (!t_far_open) [[likely]]
    return false;
  uint8_t *const base = g_base;
  g_far_draws.fetch_add(1, std::memory_order_relaxed);
  // The declaration (device +12240): its elements' number at +24, the elements (12 bytes; usage at +9) from +52.
  const uint32_t decl = Word(At(base, device_at + 12240));
  if (decl != g_last_decl) {
    g_last_decl = decl;
    g_last_skinned = false;
    if (decl) {
      const uint8_t *d = At(base, decl);
      const uint32_t n = Word(d + 24);
      for (uint32_t i = 0; i < n && i < 32; ++i) {
        const uint8_t usage = d[52 + i * 12 + 9];
        if (usage == 1 || usage == 2) {  // D3DDECLUSAGE_BLENDWEIGHT, _BLENDINDICES
          g_last_skinned = true;
          break;
        }
      }
    }
  }
  if (!REXCVAR_GET(tasm_shadow_far_alternate))
    return false;
  if (!g_last_skinned) {
    g_far_bucket[count <= 36 ? 0 : count <= 100 ? 1 : count <= 300 ? 2 : count <= 1000 ? 3 : count <= 3000 ? 4 : 5]
        .fetch_add(1, std::memory_order_relaxed);
    static const uint32_t small = uint32_t(REXCVAR_GET(tasm_shadow_far_skip_indices));
    if (count > small)
      return false;
    g_far_small.fetch_add(1, std::memory_order_relaxed);
    g_far_left.fetch_add(1, std::memory_order_relaxed);
    return true;
  }
  g_far_skinned.fetch_add(1, std::memory_order_relaxed);
  static const bool skip = REXCVAR_GET(tasm_shadow_far_skip_characters);
  if (!skip)
    return false;
  g_far_left.fetch_add(1, std::memory_order_relaxed);
  return true;
}
