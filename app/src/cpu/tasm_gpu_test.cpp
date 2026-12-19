// tasm-nx (2026-12-10, the user: "Mulai selidiki biaya efek GPU per pass sekarang"): a test to tell what the costliest
// pixel shaders of a city frame draw (console test 15b's frame diagnostic gives their times, not their effects). The draws
// of the pixel shaders tasm_skip_ps names (hashes as the diagnostic writes them, comma separated) are not drawn. With
// tasm_skip_ps_period_s, one at a time: from the first frame the city's tiles are set up (src/cpu/tasm_city_life.cpp),
// a period with none, then each in turn for a period, then none again; every change is logged, for pictures of the
// window. While on, every draw takes render/draw.cpp's whole path (its fast path steps aside).
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DEFINE_STRING(tasm_skip_ps, "", "TASM",
                      "Test: pixel shaders (hashes, comma separated) whose draws are left out, to see what they draw")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(tasm_skip_ps_period_s, 0, "TASM",
                     "Test: with tasm_skip_ps, one shader at a time for this many seconds each (0: all at once)")
    .range(0, 600)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

uint32_t TasmCityDetailCalls();

namespace {
struct Skip {
  std::vector<uint64_t> hashes;
  int period = 0;
};
const Skip &Config() {
  static const Skip skip = [] {
    Skip s;
    const std::string text = REXCVAR_GET(tasm_skip_ps);
    size_t at = 0;
    while (at < text.size()) {
      size_t end = text.find(',', at);
      if (end == std::string::npos) end = text.size();
      const std::string one = text.substr(at, end - at);
      if (!one.empty()) s.hashes.push_back(std::strtoull(one.c_str(), nullptr, 16));
      at = end + 1;
    }
    s.period = REXCVAR_GET(tasm_skip_ps_period_s);
    if (!s.hashes.empty())
      REXLOG_INFO("[tasm] skip ps: {} shaders, {}", s.hashes.size(),
                  s.period ? fmt::format("one at a time for {} s each", s.period) : std::string("all at once"));
    return s;
  }();
  return skip;
}
std::atomic<int64_t> g_start_ms{-1};
std::atomic<int> g_phase{-1};
int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
}  // namespace

namespace banjo::renut_gpu {
bool TasmSkipPsOn() {
  static const bool on = !Config().hashes.empty();
  return on;
}

bool TasmSkipPs(uint64_t ps_hash) {
  const Skip &s = Config();
  if (s.hashes.empty()) return false;
  if (!s.period) {
    for (const uint64_t h : s.hashes)
      if (h == ps_hash) return true;
    return false;
  }
  int64_t start = g_start_ms.load(std::memory_order_relaxed);
  if (start < 0) {
    if (TasmCityDetailCalls() == 0) return false;  // not in the city yet
    start = NowMs();
    g_start_ms.store(start, std::memory_order_relaxed);
  }
  // 0: none; 1 ... n: the n-th; after: none.
  const int64_t phase = (NowMs() - start) / (int64_t(s.period) * 1000);
  const int index = phase >= 1 && phase <= int64_t(s.hashes.size()) ? int(phase) : 0;
  const int shown = phase > int64_t(s.hashes.size()) ? -2 : index;
  if (g_phase.exchange(shown, std::memory_order_relaxed) != shown) {
    if (shown > 0) REXLOG_INFO("[tasm] skip ps: now {:016X} ({} of {})", s.hashes[index - 1], index, s.hashes.size());
    else REXLOG_INFO("[tasm] skip ps: now none{}", shown == -2 ? " (done)" : "");
  }
  return index > 0 && s.hashes[index - 1] == ps_hash;
}
}  // namespace banjo::renut_gpu

// tasm-nx (2026-12-10, the user: options for the game's post effects; notes 65-66). The game's camera keeps one word of
// switches for its post effects (the camera +892; the Wii U build's names: GLAPICamera::PostFxSet* set them), and the
// renderer reads it through the camera's post block (+392 of the block at the camera +500) when it builds the frame's
// post effects. The renderer's reads go through TasmPostFxFlags (tools/tasm_city_life.py): the effects turned off here
// are left out by the game's own renderer, as when a level does not ask for them; the camera's word stays the game's.
// The frame's copy of the camera's post block (sub_8283C228, its switches at +16) goes through it too: the opaque post
// effects' SSAO runs only with 0x10000 there (sub_8282DA90), as the game's own off. The Wii U build never draws its SSAO
// (GRPostEffects::DrawSSAO has no caller there).
// Bits (from the Wii U build's setters): 0x2 DOF, 0x4 motion blur, 0x2000 camera motion blur, 0x8000 bokeh (the depth
// of field this game draws), 0x10000 SSAO, 0x40000 FXAA.
REXCVAR_DEFINE_BOOL(tasm_dof, true, "TASM",
                    "The game's depth of field (the blur of what is far from the camera's focus). Off: sharper "
                    "backgrounds, less GPU time");
REXCVAR_DEFINE_BOOL(tasm_motion_blur, true, "TASM",
                    "The game's motion blur (the camera's and the objects'). Off: a sharper image when the camera "
                    "turns, less GPU time");
REXCVAR_DEFINE_BOOL(tasm_ssao, true, "TASM",
                    "The game's ambient occlusion (soft shade in corners and gaps). Off: a flatter image, less GPU time");
REXCVAR_DEFINE_BOOL(tasm_game_fxaa, false, "TASM",
                    "The game's own FXAA while the port's SMAA is on (off: SMAA alone; with SMAA off the game's FXAA "
                    "always runs)");

namespace {
std::atomic<uint32_t> g_postfx_off{0};
std::atomic<uint32_t> g_postfx_logged{0};
}  // namespace

// From the generated code (the renderer's reads of the switches): the switches with the ones turned off cleared.
extern "C" uint32_t TasmPostFxFlags(uint32_t flags) {
  const uint32_t off = g_postfx_off.load(std::memory_order_relaxed);
  if (off & flags) [[unlikely]] {
    const uint32_t seen = g_postfx_logged.fetch_or(off & flags, std::memory_order_relaxed);
    if (~seen & off & flags) REXLOG_INFO("[tasm] post effects left out: {:#x} (asked {:#x})", off & flags, flags);
  }
  return flags & ~off;
}

// At every game frame (src/cpu/tasm_city_life.cpp's TasmCityLifeFrame): the options as they are now.
uint32_t TasmLightFrame(); /* tasm_light.cpp */ void TasmGpuFrame() {
  uint32_t off = TasmLightFrame();
  if (!REXCVAR_GET(tasm_dof)) off |= 0x2u | 0x8000u;
  if (!REXCVAR_GET(tasm_motion_blur)) off |= 0x4u | 0x2000u;
  // tasm-nx (2026-12-19, the user: SSAO turned on or off in the game breaks the picture; for now it counts from the
  // next start): taken at the first frame only. A dock change does not move it either.
  static const bool ssao = REXCVAR_GET(tasm_ssao);
  if (!ssao) off |= 0x10000u;
  if (!REXCVAR_GET(tasm_game_fxaa) && rex::cvar::GetFlagByName("banjo_renut_smaa") == "true") off |= 0x40000u;
  g_postfx_off.store(off, std::memory_order_relaxed);
}
