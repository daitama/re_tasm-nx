// tasm-nx (2026-12-22): menu_hint.h.
#include "menu_hint.h"

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <string>
#include <vector>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "game_menu.h"
#include "renut_engine/perf/frame_stats.h"

REXCVAR_DEFINE_BOOL(tasm_menu_hint, true, "The Amazing Spider-Man",
                    "tasm-nx (2026-12-22): the panel that shows the port menu's buttons when the game starts");

namespace blur {
extern std::atomic<bool> g_renut_game_menu_open;  // game_menu.cpp
}

namespace tasm {
namespace {

constexpr float kSlide = 0.40f, kStay = 6.0f;  // seconds

struct Words {
  const char *title, *hold;
};
// As the start menu's: English, French, German, Italian, Spanish; the other languages show English.
constexpr Words kWords[5] = {{"PORT MENU", "Hold"},
                             {"MENU DU PORTAGE", "Maintenez"},
                             {"PORT-MENÜ", "Halten:"},
                             {"MENU DEL PORT", "Tieni premuti"},
                             {"MENÚ DEL PORT", "Mantén"}};

// "A+B+LSTICK" as the keys to draw.
std::vector<std::string> Keys(std::string combo) {
  if (combo.find('+') == std::string::npos)
    combo = "A+B+X+Y+L+R";  // the driver's own fallback (input_menu_combo)
  std::vector<std::string> keys;
  for (size_t at = 0; at <= combo.size();) {
    const size_t end = std::min(combo.find('+', at), combo.size());
    std::string k = combo.substr(at, end - at);
    if (k == "MINUS") k = "-";
    else if (k == "PLUS") k = "+";
    else if (k == "LSTICK") k = "L3";
    else if (k == "RSTICK") k = "R3";
    if (!k.empty()) keys.push_back(std::move(k));
    at = end + 1;
  }
  return keys;
}

}  // namespace

bool MenuHintDialog::WantsFrame() const {
  if (done_ || !REXCVAR_GET(tasm_menu_hint)) return false;
  return started_ || renut::frame_stats::Get().fps > 0.0;  // the game's own frames: past the start menu and its loading
}

void MenuHintDialog::OnDraw(ImGuiIO& io) {
  if (!WantsFrame()) return;
  const auto now = Clock::now();
  if (!started_) {
    started_ = true;
    shown_ = now;
    REXLOG_INFO("menu hint: shown ({})", rex::cvar::GetFlagByName("input_menu_combo"));
  }
  const auto since = [now](Clock::time_point t) { return std::chrono::duration<float>(now - t).count(); };
  if (!leaving_ && (since(shown_) > kSlide + kStay || blur::g_renut_game_menu_open.load(std::memory_order_relaxed))) {
    leaving_ = true;
    left_ = now;
  }
  // in: 0 -> 1, fast then slow; out: 1 -> 0, slow then fast
  const float in = 1.0f - std::min(1.0f, since(shown_) / kSlide), out = leaving_ ? std::min(1.0f, since(left_) / kSlide) : 0.0f;
  const float there = (1.0f - in * in * in) * (1.0f - out * out * out);
  if (leaving_ && out >= 1.0f) {
    done_ = true;
    return;
  }

  // The achievement toast's look (sdk/src/ui/overlay/achievement_toast.cpp).
  const blur::MenuLook look = blur::GetMenuLook(io);
  ImFont* font = look.font ? look.font : ImGui::GetFont();
  ImFont* small = look.text_font ? look.text_font : font;
  const Words& words = kWords[look.language >= 0 && look.language < 5 ? look.language : 0];
  const std::vector<std::string> keys = Keys(rex::cvar::GetFlagByName("input_menu_combo"));
  const float s = io.DisplaySize.y / 720.0f;
  const float title_px = 11.0f * s, text_px = 15.0f * s, key_px = 13.0f * s, key_h = 22.0f * s, gap = 5.0f * s;
  const float pad = 14.0f * s, margin = 20.0f * s, h = 64.0f * s;
  auto width = [](ImFont* f, float px, const char* t) { return f->CalcTextSizeA(px, FLT_MAX, 0.0f, t).x; };
  auto key_w = [&](const std::string& k) { return std::max(key_h, width(font, key_px, k.c_str()) + 12.0f * s); };
  const float hold_w = width(font, text_px, words.hold);
  float line = hold_w + 4.0f * s;
  for (const std::string& k : keys) line += gap + key_w(k);
  const float w = std::max(line, width(small, title_px, words.title)) + 2.0f * pad;
  const ImVec2 a(io.DisplaySize.x - (w + margin) * there, margin), b(a.x + w, a.y + h);
  auto col = [there](float r, float g, float bl, float al) { return ImGui::GetColorU32(ImVec4(r, g, bl, al * there)); };
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  dl->AddRectFilled(a, b, col(13 / 255.0f, 27 / 255.0f, 61 / 255.0f, 0.86f), 6.0f * s);
  dl->AddRectFilled(a, {a.x + 3.0f * s, b.y}, col(look.accent.x, look.accent.y, look.accent.z, 1.0f), 6.0f * s,
                    ImDrawFlags_RoundCornersLeft);
  dl->AddText(small, title_px, {a.x + pad, a.y + 11.0f * s}, col(0.76f, 0.81f, 0.89f, 1.0f), words.title);
  const float cy = a.y + 42.0f * s;
  float x = a.x + pad;
  dl->AddText(font, text_px, {x, cy - text_px * 0.5f}, col(1, 1, 1, 1), words.hold);
  x += hold_w + 4.0f * s;
  for (const std::string& k : keys) {
    x += gap;
    const float kw = key_w(k);
    dl->AddRectFilled({x, cy - key_h * 0.5f}, {x + kw, cy + key_h * 0.5f}, col(1, 1, 1, 1), key_h * 0.5f);
    const ImVec2 t = font->CalcTextSizeA(key_px, FLT_MAX, 0.0f, k.c_str());
    dl->AddText(font, key_px, {x + (kw - t.x) * 0.5f, cy - t.y * 0.5f}, col(0.08f, 0.09f, 0.13f, 1), k.c_str());
    x += kw;
  }
}

}  // namespace tasm
