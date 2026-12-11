// tasm-nx (2026-12-08, the city's frame rate): the game's four culling tests with NEON, for tools/tasm_cull.py.
// Every object of the city is tested against the view's planes and then against up to 32 occluders (buildings), each a
// convex volume of some six planes. The game does it plane by plane in scalar code; half of the three job threads' time
// and a seventh of Main's in the city (Ryujinx) were in the box test alone. Here four planes at a time, and an occluder is
// left at the first four planes that show the box outside. The same products and sums in the same order as the game's.
//
//   sub_82A20E50  (box, occluders' mask, occluders): the first occluder the whole box is in, -1: none.
//   sub_82A229A8  (sphere, mask, occluders): the same for a sphere.
//   sub_82985FE0  (box, mask, mask out, occluders): the same, and of no occluder has it whole, which ones it touches.
//   sub_82924E50  (box, planes' mask, planes): 1 when the box is outside one of the view's planes.
// A box is its centre and half size (6 floats), a sphere its centre and radius, a plane 4 floats; an occluder is 108
// bytes: its planes' number, then the planes.
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

#if defined(__aarch64__)
#include <arm_neon.h>
#endif

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include "renut_engine/gpu/banjo_renut_tuning.h"

REXCVAR_DEFINE_BOOL(tasm_cull_native, true, "TASM",
                    "The game's culling tests (boxes and spheres against the view and the occluding buildings) four planes "
                    "at a time (A/B target 257). Off: the game's own code");
REXCVAR_DEFINE_BOOL(tasm_cull_check, false, "TASM",
                    "With tasm_cull_native: every test by the game's own code too, and a log line for a different answer");

extern "C" void sub_82A20E50(PPCContext &ctx, uint8_t *base);
extern "C" void sub_82A229A8(PPCContext &ctx, uint8_t *base);
extern "C" void sub_82985FE0(PPCContext &ctx, uint8_t *base);
extern "C" void sub_82924E50(PPCContext &ctx, uint8_t *base);

namespace {
constexpr int kAbTarget = 257;
constexpr uint32_t kOccluder = 108;

uint8_t *At(uint8_t *base, uint32_t at) {  // as the generated code's REX_RAW_ADDR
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

#if defined(__aarch64__)
float32x4_t Load4(const uint8_t *p) { return vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(p))); }

// The planes' side of the box's centre (t) and the box's reach along their normals (r).
struct Box {
  float32x4_t a, b;  // a: cx cy cz ex, b: cz ex ey ez
  explicit Box(const uint8_t *p) : a(Load4(p)), b(Load4(p + 8)) {}
};
struct Planes {
  float32x4_t x, y, z, w;
  explicit Planes(const uint8_t *p) {
    const uint8x16x4_t v = vld4q_u8_words(p);
    x = vreinterpretq_f32_u8(vrev32q_u8(v.val[0]));
    y = vreinterpretq_f32_u8(vrev32q_u8(v.val[1]));
    z = vreinterpretq_f32_u8(vrev32q_u8(v.val[2]));
    w = vreinterpretq_f32_u8(vrev32q_u8(v.val[3]));
  }
  static uint8x16x4_t vld4q_u8_words(const uint8_t *p) {
    const uint32x4x4_t v = vld4q_u32(reinterpret_cast<const uint32_t *>(p));
    return {{vreinterpretq_u8_u32(v.val[0]), vreinterpretq_u8_u32(v.val[1]), vreinterpretq_u8_u32(v.val[2]),
             vreinterpretq_u8_u32(v.val[3])}};
  }
};
inline float32x4_t Reach(const Planes &p, const Box &box) {
  return vaddq_f32(vaddq_f32(vabsq_f32(vmulq_laneq_f32(p.x, box.a, 3)), vabsq_f32(vmulq_laneq_f32(p.y, box.b, 2))),
                   vabsq_f32(vmulq_laneq_f32(p.z, box.b, 3)));
}
inline bool Any(uint32x4_t v) { return vmaxvq_u32(v) != 0; }

// The last four planes again for the ones over a multiple of four: none of the answers minds a plane seen twice. An
// occluder of fewer than four planes: its last plane again in the missing places.
template <class F>
inline bool EachFour(const uint8_t *occluder, F &&outside) {  // true: 'outside' said so
  const uint32_t n = Word(occluder);
  const uint8_t *p = occluder + 4;
  if (n >= 4) [[likely]] {
    uint32_t i = 0;
    for (; i + 4 <= n; i += 4)
      if (outside(Planes(p + i * 16)))
        return true;
    return i != n && outside(Planes(p + (n - 4) * 16));
  }
  if (!n)
    return false;
  uint8_t four[64];
  for (uint32_t i = 0; i < 4; ++i)
    std::memcpy(four + i * 16, p + (i < n ? i : n - 1) * 16, 16);
  return outside(Planes(four));
}

int32_t BoxIn(uint8_t *base, uint32_t box_at, uint32_t mask, uint32_t list) {
  if (!mask)
    return -1;
  const Box box(At(base, box_at));
  const uint8_t *occluders = At(base, list);
  for (; mask; mask &= mask - 1) {
    const int i = __builtin_ctz(mask);
    if (!EachFour(occluders + i * kOccluder, [&](const Planes &p) {
          float32x4_t t = vfmaq_laneq_f32(vmulq_laneq_f32(p.z, box.a, 2), p.x, box.a, 0);
          t = vaddq_f32(vfmaq_laneq_f32(t, p.y, box.a, 1), p.w);
          return Any(vcgtzq_f32(vaddq_f32(Reach(p, box), t)));
        }))
      return i;
  }
  return -1;
}

int32_t SphereIn(uint8_t *base, uint32_t sphere_at, uint32_t mask, uint32_t list) {
  if (!mask)
    return -1;
  const float32x4_t s = Load4(At(base, sphere_at));
  const float32x4_t radius = vdupq_laneq_f32(s, 3);
  const uint8_t *occluders = At(base, list);
  for (; mask; mask &= mask - 1) {
    const int i = __builtin_ctz(mask);
    if (!EachFour(occluders + i * kOccluder, [&](const Planes &p) {
          float32x4_t t = vfmaq_laneq_f32(vmulq_laneq_f32(p.y, s, 1), p.x, s, 0);
          t = vaddq_f32(vfmaq_laneq_f32(t, p.z, s, 2), p.w);
          return Any(vcgtzq_f32(vaddq_f32(t, radius)));
        }))
      return i;
  }
  return -1;
}

int32_t BoxTouches(uint8_t *base, uint32_t box_at, uint32_t mask, uint32_t list, uint32_t &touched) {
  touched = mask;
  if (!mask)
    return -1;
  const Box box(At(base, box_at));
  const uint8_t *occluders = At(base, list);
  for (uint32_t left = mask; left; left &= left - 1) {
    const int i = __builtin_ctz(left);
    uint32x4_t far = vdupq_n_u32(0);
    // A plane the whole box is in front of (t > r): the box is outside this occluder, and not whole in it either.
    const bool apart = EachFour(occluders + i * kOccluder, [&](const Planes &p) {
      float32x4_t t = vfmaq_laneq_f32(vmulq_laneq_f32(p.y, box.a, 1), p.x, box.a, 0);
      t = vaddq_f32(vfmaq_laneq_f32(t, p.z, box.a, 2), p.w);
      const float32x4_t r = Reach(p, box);
      far = vorrq_u32(far, vcgtzq_f32(vaddq_f32(r, t)));
      return Any(vcgtzq_f32(vsubq_f32(t, r)));
    });
    if (apart)
      touched &= ~(1u << i);
    else if (!Any(far))
      return i;
  }
  return -1;
}

// The view's planes are in an array of their own: the four from a multiple of four are read only when one is asked for.
bool BoxOut(uint8_t *base, uint32_t box_at, uint32_t mask, uint32_t planes) {
  if (!mask)
    return false;
  const Box box(At(base, box_at));
  const uint8_t *p = At(base, planes);
  static const uint32_t kBits[4] = {1, 2, 4, 8};
  const uint32x4_t bits = vld1q_u32(kBits);
  for (; mask; mask >>= 4, p += 64) {
    if (!(mask & 15))
      continue;
    uint8_t few[64];
    const uint8_t *from = p;
    if (mask < 8) {  // the array may end before the fourth
      const uint32_t n = 32 - __builtin_clz(mask);
      for (uint32_t i = 0; i < 4; ++i)
        std::memcpy(few + i * 16, p + (i < n ? i : 0) * 16, 16);
      from = few;
    }
    const Planes q(from);
    float32x4_t t = vfmaq_laneq_f32(vmulq_laneq_f32(q.y, box.a, 1), q.z, box.a, 2);
    t = vaddq_f32(vfmaq_laneq_f32(t, q.x, box.a, 0), q.w);
    if (Any(vandq_u32(vcgtq_f32(t, Reach(q, box)), vtstq_u32(vdupq_n_u32(mask), bits))))
      return true;
  }
  return false;
}
#endif

// 1: native, 2: checked, 3: the game's code; 0: not looked yet.
int g_mode = 0;
[[gnu::cold, gnu::noinline]] int LookMode() {
#if defined(__aarch64__)
  g_mode = !REXCVAR_GET(tasm_cull_native) ? 3 : REXCVAR_GET(tasm_cull_check) ? 2 : 1;
#else
  g_mode = 3;
#endif
  return g_mode;
}
inline int Mode() {
  const int mode = g_mode ? g_mode : LookMode();
  return mode == 1 && banjo::renut_gpu::g_ab_off.load(std::memory_order_relaxed) == kAbTarget ? 3 : mode;
}

thread_local bool t_checking = false;  // this thread runs the game's own code for the check
std::atomic<uint64_t> g_checked{0}, g_differ{0};
[[gnu::cold, gnu::noinline]] uint32_t Check(void (*game)(PPCContext &, uint8_t *), PPCContext &ctx, uint8_t *base, uint32_t ours,
                                            uint32_t which, uint32_t out_at, uint32_t out) {
  PPCContext copy = ctx;
  t_checking = true;
  game(copy, base);
  t_checking = false;
  const uint32_t theirs = copy.r3.u32;
  const bool differs = theirs != ours || (out_at && theirs == ~0u && Word(At(base, out_at)) != out);
  const uint64_t n = g_checked.fetch_add(1, std::memory_order_relaxed) + 1;
  if (differs) {
    const uint64_t d = g_differ.fetch_add(1, std::memory_order_relaxed) + 1;
    if (d <= 20 || (d & (d - 1)) == 0)
      REXLOG_WARN("[tasm] culling test {:08X}: {:08X}, the game's own {:08X} ({} of {} differ)", which, ours, theirs, d, n);
  } else if ((n & (n - 1)) == 0 && n >= 1024) {
    REXLOG_INFO("[tasm] culling tests checked: {}, {} differ", n, g_differ.load(std::memory_order_relaxed));
  }
  return theirs;
}
}  // namespace

// Each: false when the game's own code is to run, true with the answer in 'r3'.
#if defined(__aarch64__)
#define TASM_CULL(name, call, out_at, out)                       \
  const int mode = Mode();                                       \
  if (mode == 3 || (mode == 2 && t_checking)) [[unlikely]]       \
    return false;                                                \
  r3 = uint32_t(call);                                           \
  if (mode == 2) [[unlikely]] {                                  \
    ctx.r3.u64 = a, ctx.r4.u64 = b, ctx.r5.u64 = c, ctx.r6.u64 = d; \
    r3 = Check(&sub_##name, ctx, base, r3, 0x##name##u, out_at, out); \
  }                                                              \
  return true;
#else
#define TASM_CULL(name, call, out_at, out) return false;
#endif

extern "C" bool TasmCull82A20E50(PPCContext &ctx, uint8_t *base, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t &r3) {
  TASM_CULL(82A20E50, BoxIn(base, a, b, c), 0, 0)
}
extern "C" bool TasmCull82A229A8(PPCContext &ctx, uint8_t *base, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t &r3) {
  TASM_CULL(82A229A8, SphereIn(base, a, b, c), 0, 0)
}
bool TasmShadowFarSmall(const uint8_t *box, uint32_t planes);  // tasm_shadows.cpp (2026-12-11)
extern "C" bool TasmCull82924E50(PPCContext &ctx, uint8_t *base, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t &r3) {
  // A small caster in one of the sun's far shadow cascades: outside, before the planes (not in the check's comparison).
  if (b && !t_checking && TasmShadowFarSmall(At(base, a), c)) {
    r3 = 1;
    return true;
  }
  TASM_CULL(82924E50, BoxOut(base, a, b, c), 0, 0)
}
// The mask out is written only when no occluder has the box whole, as the game does.
extern "C" bool TasmCull82985FE0(PPCContext &ctx, uint8_t *base, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t &r3) {
  uint32_t touched = 0;
#if defined(__aarch64__)
  const auto run = [&] {
    const int32_t in = BoxTouches(base, a, b, d, touched);
    if (in < 0 && Mode() != 2) {
      const uint32_t v = __builtin_bswap32(touched);
      std::memcpy(At(base, c), &v, 4);
    }
    return in;
  };
#endif
  TASM_CULL(82985FE0, run(), c, touched)
}
