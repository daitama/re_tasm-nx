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

// tasm-nx (2026-12-10, the user: an option to turn the depth of field off; notes 62). The game's bokeh depth of field
// (its shaders' names in the image: PostFXBokehMask, NearSource, FarSource, MaskExpandVer / Hor, Blur_MaskRed, Blur,
// BokehBlend) is seven draws at half and quarter size after the scene's opaque lighting, then the blend over the scene
// (A15D4347, test 15b about 2.4 ms with their resolves). Off: the seven are left out, and the blend when it follows them
// (the same blend shader draws once in a small target early in the frame, without them, and is kept there).
REXCVAR_DEFINE_BOOL(tasm_dof, true, "TASM",
                    "The game's depth of field (the blur away from the camera's focus). Off: sharper backgrounds, less GPU "
                    "time");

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

namespace {
constexpr uint64_t kDofChain[] = {0xA9ECAF8BF0840090ull, 0xD994F42D835440CFull, 0x1C149B5AD8B9021Cull, 0xC5637BDF1FA84709ull,
                                  0xEF7093D365D42C79ull, 0xC92DA48FE61C53E8ull, 0xDF8E07F47FF05097ull};
constexpr uint64_t kDofBlend = 0xA15D4347218CCF32ull;
bool g_dof_chain_left = false;  // the render thread's: the chain was left out, its blend is next
std::atomic<uint32_t> g_dof_logged{0};
bool InChain(uint64_t h) {
  for (const uint64_t c : kDofChain)
    if (c == h) return true;
  return false;
}
// The whole path's answer for one of the depth of field's draws (tasm_dof off).
bool DofLeaveOut(uint64_t h) {
  if (InChain(h)) {
    g_dof_chain_left = true;
    return true;
  }
  if (h == kDofBlend && g_dof_chain_left) {
    g_dof_chain_left = false;
    if (g_dof_logged.fetch_add(1, std::memory_order_relaxed) == 0)
      REXLOG_INFO("[tasm] depth of field left out (tasm_dof off)");
    return true;
  }
  return false;
}
}  // namespace

namespace banjo::renut_gpu {
bool g_tasm_dof_off = false;

bool TasmDofShader(uint64_t ps_hash) { return ps_hash == kDofBlend || InChain(ps_hash); }

bool TasmSkipPsOn() {
  static const bool on = !Config().hashes.empty();
  return on;
}

bool TasmSkipPs(uint64_t ps_hash) {
  if (g_tasm_dof_off && TasmDofShader(ps_hash)) return DofLeaveOut(ps_hash);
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

// At every game frame (src/cpu/tasm_city_life.cpp's TasmCityLifeFrame): the option as it is now.
void TasmGpuFrame() { banjo::renut_gpu::g_tasm_dof_off = !REXCVAR_GET(tasm_dof); }
