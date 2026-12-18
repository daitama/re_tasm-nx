// tasm-nx (2026-12-14): the handheld and docked profiles (tasm_mode_profile.h).
#include "tasm_mode_profile.h"

#include <atomic>
#include <map>
#include <mutex>
#include <set>

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DEFINE_STRING(tasm_docked_profile, "", "TASM",
                      "The docked profile: key=value pairs, ';' between them; a graphics key not there takes its "
                      "handheld value (the key itself)");
// tasm-nx (2026-12-18, the user: "buat preset customnya tersimpan"): each profile's Custom preset, kept when Default or
// Xbox 360 is chosen (the menu's Preset row; game_menu.cpp kPresetValues): key=value pairs, ';' after each.
REXCVAR_DEFINE_STRING(tasm_custom_handheld, "", "TASM", "The handheld profile's Custom preset (the menu's)");
REXCVAR_DEFINE_STRING(tasm_custom_docked, "", "TASM", "The docked profile's Custom preset (the menu's)");

namespace tasm {
namespace {

const char* const kModeKeys[] = {"banjo_renut_smaa", "banjo_renut_upscale_filter", "tasm_shadow_far_alternate",
                                 "tasm_city_density", "tasm_city_detail",          "tasm_dof",
                                 "tasm_motion_blur",  "tasm_ssao"};

std::mutex g_mutex;
bool g_ready = false;
std::map<std::string, std::string> g_handheld, g_docked;  // g_docked: the keys set for docked only
std::atomic<int> g_applied{-1};                            // -1: none yet; 0 handheld; 1 docked

void ReadyLocked() {
  if (g_ready)
    return;
  g_ready = true;
  for (const char* k : kModeKeys)
    if (rex::cvar::GetFlagInfo(k))
      g_handheld[k] = rex::cvar::GetFlagByName(k);  // the file's (the keys as loaded: handheld)
  const std::string text = REXCVAR_GET(tasm_docked_profile);
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find(';', at);
    if (end == std::string::npos)
      end = text.size();
    const std::string pair = text.substr(at, end - at);
    const size_t eq = pair.find('=');
    if (eq != std::string::npos) {
      const std::string k = pair.substr(0, eq), v = pair.substr(eq + 1);
      if (g_handheld.count(k))
        g_docked[k] = v;
      else
        REXLOG_WARN("tasm_docked_profile: {} is no graphics key of the profiles", k);
    }
    at = end + 1;
  }
  REXLOG_INFO("mode profiles: {} key(s), {} set for docked", g_handheld.size(), g_docked.size());
}

std::string RawLocked(const std::string& key, bool docked) {
  if (docked) {
    auto d = g_docked.find(key);
    if (d != g_docked.end())
      return d->second;
  }
  auto h = g_handheld.find(key);
  return h != g_handheld.end() ? h->second : rex::cvar::GetFlagByName(key);
}

}  // namespace

bool IsModeKey(const std::string& key) {
  for (const char* k : kModeKeys)
    if (key == k)
      return true;
  return false;
}

std::string ModeRaw(const std::string& key, bool docked) {
  std::lock_guard<std::mutex> lock(g_mutex);
  ReadyLocked();
  return RawLocked(key, docked);
}

void ModeSet(const std::string& key, bool docked, const std::string& raw) {
  std::lock_guard<std::mutex> lock(g_mutex);
  ReadyLocked();
  if (docked) {
    g_docked[key] = raw;
  } else {
    // tasm-nx (2026-12-19, the menu's presets: each profile its own set): docked keeps the value it had (handheld's)
    // instead of following the new one.
    if (!g_docked.count(key))
      g_docked[key] = RawLocked(key, false);
    g_handheld[key] = raw;
  }
  const int applied = g_applied.load(std::memory_order_relaxed);
  // The key itself when this mode is the one applied (before the first frame: handheld, as the file loaded).
  if ((applied < 0 ? 0 : applied) == int(docked))
    rex::cvar::SetFlagByName(key, raw);
}

std::string DockedProfileText() {
  std::lock_guard<std::mutex> lock(g_mutex);
  ReadyLocked();
  std::string text;
  for (const auto& [k, v] : g_docked) {
    if (!text.empty())
      text += ';';
    text += k + "=" + v;
  }
  return text;
}

void ModeProfileTick(bool docked) {
  if (g_applied.load(std::memory_order_relaxed) == int(docked))
    return;
  std::lock_guard<std::mutex> lock(g_mutex);
  ReadyLocked();
  const int before = g_applied.load(std::memory_order_relaxed);
  if (before == int(docked))
    return;
  int changed = 0;
  for (const auto& [k, v] : g_handheld) {
    const std::string want = RawLocked(k, docked);
    if (rex::cvar::GetFlagByName(k) != want) {
      rex::cvar::SetFlagByName(k, want);
      ++changed;
    }
  }
  g_applied.store(int(docked), std::memory_order_relaxed);
  REXLOG_INFO("mode profiles: {} ({} key(s) changed)", docked ? "docked" : "handheld", changed);
}

bool ModeProfileDocked() { return g_applied.load(std::memory_order_relaxed) == 1; }

}  // namespace tasm
