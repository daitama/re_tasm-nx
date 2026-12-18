// blur-nx (2026-11-18): the game menu (game_menu.h).
#include "game_menu.h"

#include <algorithm>
#include <atomic>  // pgr4-nx (2026-12-11): g_renut_game_menu_open
#include <cfloat>
#include <cmath>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <mutex>
#include <system_error>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/runtime.h>
#include <rex/string.h>
#include <rex/system/achievement_manager.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/immediate_drawer.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/overlay/achievement_icon_cache.h>

#include "game_menu_fonts.h"
#include "renut_engine/gpu/banjo_renut_tuning.h"  // port 540: MsaaPerMode / SmaaPerMode
#include "tasm_mode_profile.h"  // tasm-nx (2026-12-14): the handheld and docked profiles

float RenutShownFps();  // renut_engine/FPS.cpp: the frames the player sees a second
namespace renut::gpu {
bool ConsoleDocked();
uint32_t InternalHeightsWord();
}  // namespace renut::gpu
#include "game_menu_text.h"  // blur-nx (2026-11-18): the menu's text in the Xbox 360's twelve languages
#if BANJO_RENUT_RENDERER
namespace renut::gpu {
std::string OverlayDiag();  // port 436 (Theft4-NX's U21): overlay/overlay_drawer.cpp, the presents that drew the menus
}  // namespace renut::gpu
#endif

#include <rex/system/flags.h>              // rex::system::EffectiveLanguage
#include <rex/system/util/xdbf_utils.h>    // the game's own languages (its XDBF)  // blur-nx (2026-11-18): Dear ImGui's misc/fonts, embedded by CMake (app/CMakeLists.txt)
#if defined(_WIN32)  // tasm-nx (2026-12-15): the Windows headers (rpcndr.h) define "small" as char; the PC build
#undef small
#endif

#if REX_PLATFORM_SWITCH
#include <rex/input/switch/switch_input_driver.h>  // rex::input::nx::RebuildButtonMaps

// libnx's shared font service (switch.h is not included: its types clash with the SDK's). pl.h's PlFontData.
extern "C" {
struct BlurPlFontData {
  uint32_t type, offset, size;
  void* address;
};
uint32_t plInitialize(int service_type);
uint32_t plGetSharedFontByType(BlurPlFontData* font, int shared_font_type);
int RexSwitchApplyFourCoreMode(int on);  // threading_switch.cpp: the forwarder's NPDM written or removed
}
#endif

// blur-nx (2026-11-18): the menu's colour and font, both at once (the font: the atlas made again between frames).
// tasm-nx (2026-12-14, the user's board E): Red by default, the board's red (#c8102e).
REXCVAR_DEFINE_STRING(menu_color, "Red", "UI",
                      "The game menu's colour: Green, Yellow, Red, Blue, Purple, Pink, Orange, White or Rainbow");
// Port 700 (Street12-NX v0.91.0, 2026-11-28, GPL-3.0): the console's shared fonts can be left alone. An emulator without the
// system archives (Ryujinx with keys and no firmware) throws at the first pl request and the run ends; with this off the menu
// uses its own font only (System falls back to Roboto, no merged glyphs). On: as before.
REXCVAR_DEFINE_BOOL(menu_shared_fonts, true, "UI",
                    "The game menu takes the console's shared fonts (System, and the CJK / Cyrillic glyphs merged into "
                    "the others). false: its own fonts only (an emulator without the system archives)");
REXCVAR_DEFINE_STRING(menu_font, "System", "UI",
                      "The game menu's font: System (the console's own), Pixel (the debug overlay's ProggyTiny), "
                      "Roboto, Karla or Cousine. The menu changes it at once (the ImGui drawer's RequestFontRebuild)");
// Port 180 (the user, 2026-11-18: the black background's opacity as an option, in the toml and in the menu under the
// font and the colour): the window's black, read at every frame.
REXCVAR_DEFINE_INT32(menu_background_opacity, 80, "UI",
                     "The game menu's black background, in percent opaque: 0 (the game shows through) to 100; 80 by "
                     "default (the user's choice; the menu's first look was 97). The menu changes it at once");

// blur_keys.cpp: the frame cap from the next frame, and the one in force.
void BlurSetFrameCapLive(int fps);
int BlurFrameCapNow();

namespace blur {

// banjo-nx (2026-11-19): a game's own Settings rows (game_menu.h, SetGameMenuRows).
static GameMenuRowsHook g_game_rows = nullptr;
void SetGameMenuRows(GameMenuRowsHook hook) { g_game_rows = hook; }

namespace {

// ---- Fonts ----------------------------------------------------------------------------------------------------------

ImFont* g_font_small = nullptr;       // for a 720-line display
ImFont* g_font_large = nullptr;       // for a 1080-line one
ImFont* g_font_small_text = nullptr;  // their smaller text (help, descriptions, the footer): baked at its own size, as
ImFont* g_font_large_text = nullptr;
ImFont* g_font_title[2] = {};  // tasm-nx (2026-12-14): Syncopate Bold, 720 and 1080 lines  // the Switch's drawer has a fixed atlas (another size would be scaled, blurred)

// Only a font of this context's atlas (the PC draws the app's dialogs with Renut's own ImGui context).
ImFont* InAtlas(const ImGuiIO& io, ImFont* font) {
  return font && io.Fonts && io.Fonts->Fonts.contains(font) ? font : nullptr;
}
ImFont* MenuFont(const ImGuiIO& io) { return InAtlas(io, io.DisplaySize.y > 900.0f ? g_font_large : g_font_small); }
// The sizes the fonts are drawn at (the bakes' own, but for Japanese and Chinese, baked at the 720-line sizes only).
float g_size_main[2] = {22.0f, 33.0f};
float g_size_text[2] = {18.0f, 27.0f};
bool g_cjk_sizes_once = false;
float MenuFontSize(const ImGuiIO& io) { return g_size_main[io.DisplaySize.y > 900.0f ? 1 : 0]; }

// The smaller text's font and size this frame (OnDraw sets them): its own font, else the current one at 0.8.
ImFont* g_text_font = nullptr;
float g_text_size = 0.0f;
void PickTextFont(const ImGuiIO& io) {
  ImFont* own = InAtlas(io, io.DisplaySize.y > 900.0f ? g_font_large_text : g_font_small_text);
  g_text_font = own ? own : ImGui::GetFont();
  g_text_size = own ? g_size_text[io.DisplaySize.y > 900.0f ? 1 : 0] : ImGui::GetFontSize() * 0.8f;
}
ImVec2 TextSize(const char* text, float wrap = 0.0f) {
  return g_text_font->CalcTextSizeA(g_text_size, FLT_MAX, wrap, text);
}

// ---- The menu's language ----

int g_lang = 0;  // kMenuTextTable's row in use

const char* Tr(int id) {
  const char* s = kMenuTextTable[g_lang][id];
  return s ? s : kMenuTextTable[0][id];
}
std::string TrS(int id, const char* a) {
  char b[640];
  std::snprintf(b, sizeof(b), Tr(id), a);
  return b;
}
std::string TrD(int id, int a) {
  char b[640];
  std::snprintf(b, sizeof(b), Tr(id), a);
  return b;
}
std::string TrSD(int id, const char* a, int d) {
  char b[640];
  std::snprintf(b, sizeof(b), Tr(id), a, d);
  return b;
}
std::string TrDD(int id, int a, int d) {
  char b[640];
  std::snprintf(b, sizeof(b), Tr(id), a, d);
  return b;
}

// XLanguage (1 English ... 12 Russian) to the table's row.
int RowOfXLanguage(uint32_t x) {
  static const int kRows[] = {0, 0, 8, 2, 1, 4, 3, 9, 11, 7, 10, 5, 6};
  return x < std::size(kRows) ? kRows[x] : 0;
}

// The Switch button names the file writes, as the menu shows them.
std::string ButtonName(const std::string& raw) {
  if (raw == "PLUS") return "+";
  if (raw == "MINUS") return "-";
  if (raw == "LSTICK") return Tr(C_LSTICK);
  if (raw == "RSTICK") return Tr(C_RSTICK);
  if (raw == "UP") return Tr(C_DPAD_UP);
  if (raw == "DOWN") return Tr(C_DPAD_DOWN);
  if (raw == "LEFT") return Tr(C_DPAD_LEFT);
  if (raw == "RIGHT") return Tr(C_DPAD_RIGHT);
  if (raw == "NONE") return Tr(C_NONE);
  return raw;
}

// ---- Colours: green and black ---------------------------------------------------------------------------------------

const ImVec4 kBlack(0.012f, 0.020f, 0.014f, 0.97f);
const ImVec4 kText(0.880f, 1.000f, 0.900f, 1.00f);
const ImVec4 kTextDim(0.500f, 0.660f, 0.540f, 1.00f);
const ImVec4 kWarn(1.000f, 0.720f, 0.180f, 1.00f);  // the four-core option's warning, and its Off

// blur-nx (2026-11-18, the user: "add a colour change option for the menu UI yellow, red, green, blue, purple, pink,
// orange, white, and rainbow ... the current green should be default"): menu_color. The accent and its shades, set at
// every frame (Rainbow turns through the hues every 12 s); Green is the first menu's colours exactly.
ImVec4 kAccent(0.200f, 0.930f, 0.420f, 1.00f);
ImVec4 kAccentDim(0.090f, 0.420f, 0.190f, 1.00f);
ImVec4 kAccentDark(0.050f, 0.230f, 0.105f, 1.00f);
ImVec4 kPanel(0.030f, 0.060f, 0.038f, 1.00f);
ImVec4 kPending(0.780f, 0.960f, 0.350f, 1.00f);  // a * setting's value for the next start
bool g_rainbow = false;
float g_rainbow_hue = 0.0f;

ImVec4 Hue(float h, float s = 0.72f, float v = 0.97f) {
  ImVec4 c(0, 0, 0, 1);
  ImGui::ColorConvertHSVtoRGB(h - std::floor(h), s, v, c.x, c.y, c.z);
  return c;
}

void SetTheme(const std::string& name, double time) {
  struct Named {
    const char* name;
    float r, g, b;
  };
  static const Named kNamed[] = {
      {"Yellow", 0.98f, 0.86f, 0.20f}, {"Red", 0.784f, 0.063f, 0.180f},    {"Blue", 0.27f, 0.56f, 1.00f},
      {"Purple", 0.67f, 0.42f, 1.00f}, {"Pink", 1.00f, 0.44f, 0.76f},   {"Orange", 1.00f, 0.58f, 0.17f},
      {"White", 0.93f, 0.93f, 0.93f},
  };
  g_rainbow = rex::string::compare_case(name.c_str(), "Rainbow") == 0;
  ImVec4 a(0.200f, 0.930f, 0.420f, 1.0f);
  bool green = !g_rainbow;
  if (g_rainbow) {
    g_rainbow_hue = float(std::fmod(time / 12.0, 1.0));
    a = Hue(g_rainbow_hue);
  } else {
    for (const Named& n : kNamed)
      if (rex::string::compare_case(name.c_str(), n.name) == 0) {
        a = ImVec4(n.r, n.g, n.b, 1.0f);
        green = false;
      }
  }
  if (green) {  // the default: the first menu's own colours
    kAccent = ImVec4(0.200f, 0.930f, 0.420f, 1.00f);
    kAccentDim = ImVec4(0.090f, 0.420f, 0.190f, 1.00f);
    kAccentDark = ImVec4(0.050f, 0.230f, 0.105f, 1.00f);
    kPanel = ImVec4(0.030f, 0.060f, 0.038f, 1.00f);
    kPending = ImVec4(0.780f, 0.960f, 0.350f, 1.00f);
    return;
  }
  auto scale = [&](float f, float base) { return ImVec4(a.x * f + base, a.y * f + base, a.z * f + base, 1.0f); };
  kAccent = a;
  kAccentDim = scale(0.45f, 0.0f);
  kAccentDark = scale(0.24f, 0.0f);
  kPanel = scale(0.06f, 0.015f);
  kPending = ImVec4(a.x * 0.5f + 0.5f, a.y * 0.5f + 0.5f, a.z * 0.5f + 0.38f, 1.0f);  // lighter
}

ImU32 U32(const ImVec4& c, float alpha = 1.0f) { return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha)); }

// Port 180: the window's black at menu_background_opacity (0-100 %; 80 by default, kBlack's own alpha was 0.97).
ImVec4 BackgroundBlack() {
  const int percent = std::clamp(int(REXCVAR_GET(menu_background_opacity)), 0, 100);
  return ImVec4(kBlack.x, kBlack.y, kBlack.z, float(percent) / 100.0f);
}

// ---- The player's file, key by key ----------------------------------------------------------------------------------

struct FileEdit {
  std::string key;
  bool remove = false;
  std::string toml;
};

std::string Trim(const std::string& s) {
  size_t a = s.find_first_not_of(" \t");
  size_t b = s.find_last_not_of(" \t\r");
  return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

bool LineIsKey(const std::string& line, const std::string& key) {
  const std::string t = Trim(line);
  if (t.size() <= key.size() || t.compare(0, key.size(), key) != 0)
    return false;
  size_t i = key.size();
  while (i < t.size() && (t[i] == ' ' || t[i] == '\t'))
    ++i;
  return i < t.size() && t[i] == '=';
}

bool IsTableLine(const std::string& line, std::string* name) {
  const std::string t = Trim(line);
  if (t.size() < 3 || t.front() != '[' || t.back() != ']')
    return false;
  if (name)
    *name = t.substr(1, t.size() - 2);
  return true;
}

// Each key set (its line replaced, or added at the end of its part) or removed; the rest of the file as it was. A map key
// (input_p1_a) goes in its table ([input_p1] a = ...) when the file has that table, as the shipped files did.
bool UpdateConfigFile(const std::filesystem::path& path, const std::vector<FileEdit>& edits) {
  std::string text;
  {
    std::ifstream in(path, std::ios::binary);
    if (in)
      text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  }
  const bool crlf = text.find("\r\n") != std::string::npos;
  std::vector<std::string> lines;
  {
    size_t start = 0;
    while (start < text.size()) {
      size_t end = text.find('\n', start);
      if (end == std::string::npos)
        end = text.size();
      std::string line = text.substr(start, end - start);
      if (!line.empty() && line.back() == '\r')
        line.pop_back();
      lines.push_back(std::move(line));
      start = end + 1;
    }
  }
  for (const FileEdit& e : edits) {
    std::string table, sub = e.key;
    if (e.key.rfind("input_p", 0) == 0 && e.key.size() > 9 && e.key[8] == '_') {
      const std::string want = e.key.substr(0, 8);
      for (const std::string& l : lines) {
        std::string name;
        if (IsTableLine(l, &name) && name == want) {
          table = want;
          sub = e.key.substr(9);
          break;
        }
      }
    }
    // The part: the top (before the first table), or the table's lines.
    size_t begin = 0, end = lines.size();
    if (table.empty()) {
      for (size_t i = 0; i < lines.size(); ++i)
        if (IsTableLine(lines[i], nullptr)) {
          end = i;
          break;
        }
    } else {
      for (size_t i = 0; i < lines.size(); ++i) {
        std::string name;
        if (IsTableLine(lines[i], &name) && name == table) {
          begin = i + 1;
          end = lines.size();
          for (size_t j = begin; j < lines.size(); ++j)
            if (IsTableLine(lines[j], nullptr)) {
              end = j;
              break;
            }
          break;
        }
      }
    }
    bool found = false;
    for (size_t i = begin; i < end; ++i) {
      if (!LineIsKey(lines[i], sub))
        continue;
      found = true;
      if (e.remove)
        lines.erase(lines.begin() + long(i));
      else
        lines[i] = sub + " = " + e.toml;
      break;
    }
    if (!found && !e.remove) {
      size_t at = end;
      while (at > begin && Trim(lines[at - 1]).empty())
        --at;
      lines.insert(lines.begin() + long(at), sub + " = " + e.toml);
    }
  }
  std::string out;
  for (const std::string& l : lines) {
    out += l;
    out += crlf ? "\r\n" : "\n";
  }
  std::filesystem::path temporary = path;
  temporary += ".tmp";
  {
    std::ofstream o(temporary, std::ios::binary | std::ios::trunc);
    if (!o)
      return false;
    o.write(out.data(), std::streamsize(out.size()));
    if (!o.good())
      return false;
  }
  std::error_code ec;
  std::filesystem::remove(path, ec);  // the Switch's file system renames onto no existing file
  std::filesystem::rename(temporary, path, ec);
  return !ec;
}

// ---- The settings ---------------------------------------------------------------------------------------------------

using Setting = GameMenuDialog::Setting;
using Choice = GameMenuDialog::Choice;

Choice C(std::string label, std::string raw, std::string toml) { return {std::move(label), std::move(raw), std::move(toml)}; }
Choice Q(std::string label, std::string raw) {  // a string key: quoted in the file
  std::string toml = "\"" + raw + "\"";
  return {std::move(label), std::move(raw), std::move(toml)};
}
std::vector<Choice> OnOff() { return {C("On", "true", "true"), C("Off", "false", "false")}; }

// Port 540 (pgr3-nx's menu rows, 12 languages): the mode in a split row's label, and the right-stick throttle row.
struct ModeText {
  const char *handheld, *docked;
};
inline const ModeText kModeText[blur::kMenuLanguages] = {
    {"handheld", "TV"},          {"portable", "TV"},        {"Handheld", "TV"},        {"portatile", "TV"},
    {"portátil", "TV"},          {"przenośny", "TV"},       {"портативный", "ТВ"},     {"portátil", "TV"},
    {"携帯モード", "TVモード"}, {"휴대 모드", "TV 모드"}, {"掌机模式", "电视模式"}, {"掌機模式", "TV模式"},
};

struct ThrottleText {
  const char *label, *help;
};
inline const ThrottleText kThrottleText[blur::kMenuLanguages] = {
    {"Right stick throttle",
     "Push the right stick right to accelerate: all the way is full throttle, halfway is half. The right stick no "
     "longer moves the camera; ZR still accelerates fully."},
    {"Accélérateur au stick droit",
     "Poussez le stick droit vers la droite pour accélérer : à fond, plein gaz ; à mi-course, la moitié. Le stick droit "
     "ne déplace plus la caméra ; ZR accélère toujours à fond."},
    {"Gas mit dem rechten Stick",
     "Rechten Stick nach rechts drücken, um Gas zu geben: ganz ausgelenkt ist Vollgas, halb ist halbes Gas. Der rechte "
     "Stick bewegt die Kamera nicht mehr; ZR gibt weiterhin Vollgas."},
    {"Acceleratore sulla levetta destra",
     "Spingi la levetta destra verso destra per accelerare: fino in fondo è il massimo, a metà è metà. La levetta destra "
     "non muove più la telecamera; ZR accelera ancora al massimo."},
    {"Acelerador en el stick derecho",
     "Empuja el stick derecho hacia la derecha para acelerar: a fondo es aceleración máxima; a medias, la mitad. El "
     "stick derecho ya no mueve la cámara; ZR sigue acelerando al máximo."},
    {"Gaz na prawej gałce",
     "Przechyl prawą gałkę w prawo, aby przyspieszać: do końca to pełny gaz, do połowy – połowa. Prawa gałka nie porusza "
     "już kamerą; ZR nadal daje pełny gaz."},
    {"Газ правым стиком",
     "Отклоните правый стик вправо для газа: до упора — полный газ, наполовину — половина. Правый стик больше не "
     "управляет камерой; ZR по-прежнему даёт полный газ."},
    {"Acelerador no analógico direito",
     "Empurre o analógico direito para a direita para acelerar: até ao fim é aceleração máxima, a meio é metade. O "
     "analógico direito deixa de mover a câmara; ZR continua a acelerar ao máximo."},
    {"右スティックでアクセル",
     "右スティックを右に倒すとアクセル：最後まで倒すと全開、半分で半分。右スティックでカメラは動かなくなります。ZRは引き続き全開です。"},
    {"오른쪽 스틱 가속",
     "오른쪽 스틱을 오른쪽으로 밀면 가속: 끝까지 밀면 최대, 절반이면 절반. 오른쪽 스틱으로 카메라를 움직일 수 없게 됩니다. ZR은 계속 "
     "최대 가속입니다."},
    {"右摇杆油门", "向右推右摇杆加速：推到底为全油门，推一半为一半油门。右摇杆不再控制镜头；ZR 仍为全油门。"},
    {"右搖桿油門", "向右推右搖桿加速：推到底為全油門，推一半為一半油門。右搖桿不再控制鏡頭；ZR 仍為全油門。"},
};

// A row as two, one per console mode (the keys msaa_level_handheld / _docked, banjo_renut_smaa_handheld / _docked): each
// its own value, both with the single row's default (the per-mode keys' defaults are the single keys'). Only when the
// per-mode keys rule (banjo_renut_tuning.cpp: not for a config that sets only the single key, where the single row
// stays and its writes are the ones read) and both keys exist in this build.
void SplitRow(std::vector<Setting>& s, const std::string& key, bool per_mode, const ModeText& mode) {
  if (!per_mode || !rex::cvar::GetFlagInfo(key + "_handheld") || !rex::cvar::GetFlagInfo(key + "_docked"))
    return;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i].key != key)
      continue;
    Setting h = s[i], d = s[i];
    h.key = key + "_handheld";
    d.key = key + "_docked";
    h.label = s[i].label + " (" + mode.handheld + ")";
    d.label = s[i].label + " (" + mode.docked + ")";
    s[i] = std::move(h);
    s.insert(s.begin() + long(i) + 1, std::move(d));
    return;
  }
}

std::vector<Setting> MakeSettings(const std::string& file) {
  std::vector<Setting> s;
  auto add = [&](int label, std::string key, bool restart, std::vector<Choice> choices, int def, std::string help,
                 bool always_in_file = true) {
    // renut-ultimate (2026-11-19, port 189; sasrt-nx's): no row for a key this build does not define (Katamari's
    // frame_cap in a port that took app/src/katamari_keys.cpp out; four_core_mode and the Joy-Con keys off the Switch),
    // so a port needs no edit here. The file keeps any such line as it is.
    if (!rex::cvar::GetFlagInfo(key))
      return;
    Setting x;
    x.label = Tr(label);
    x.key = std::move(key);
    x.restart = restart;
    x.choices = std::move(choices);
    x.default_choice = def;
    x.help = std::move(help);
    x.always_in_file = always_in_file;
    x.per_mode = tasm::IsModeKey(x.key);
    s.push_back(std::move(x));
  };
  auto on_off = [] { return std::vector<Choice>{C(Tr(C_ON), "true", "true"), C(Tr(C_OFF), "false", "false")}; };
  // The languages by their own names (the file's value in English).
  std::vector<Choice> languages = {Q(Tr(C_SYSTEM), "System")};
  // tasm-nx (2026-12-08): the disc's five only (rows 0-4: English, French, German, Italian, Spanish).
  for (int i = 0; i < 5; ++i)
    languages.push_back(Q(kMenuLanguageNames[i], kMenuLanguageKeys[i]));
  add(T_LANGUAGE, "language", true, languages, 0, Tr(H_LANGUAGE));
  // tasm-nx (2026-12-08): no 60 fps (the game is a 30 fps one and untested above).
  add(T_FRAMERATE, "frame_cap", false, {Q("30 fps", "30"), Q(Tr(C_OFF), "Off")}, 0,
      "30 fps keeps a steady pace. Off: the game's own pace, as on the Xbox 360.");
  // tasm-nx (2026-12-18, the user: "Gabung jadi 2 baris"): each mode's resolution as one row, Dynamic (the range
  // banjo_renut_dynamic_*_low / _high, as set) or a fixed size: the dynamic switch is the row's key, the fixed height its
  // second (key2; Dynamic leaves it as it is). Was rr6-nx's four rows (a fixed size and a dynamic switch per mode).
  const auto lines = [](const char *key) { return std::atoi(rex::cvar::GetFlagByName(key).c_str()); };
  const auto resolution = [&](int label, const char* dyn_key, const char* height_key, std::string help) {
    if (!rex::cvar::GetFlagInfo(dyn_key) || !rex::cvar::GetFlagInfo(height_key))
      return;
    std::vector<Choice> c = {C(Tr(C_DYNAMIC), "true", "true")};
    for (const char* h : {"540", "576", "612", "648", "684", "720"}) {
      const int v = std::atoi(h);
      Choice x = C(std::to_string(v * 16 / 9) + "x" + h, "false", "false");
      x.raw2 = x.toml2 = h;
      c.push_back(std::move(x));
    }
    add(label, dyn_key, false, std::move(c), 0, std::move(help));
    s.back().key2 = height_key;
  };
  resolution(T_RES_HANDHELD, "banjo_renut_dynamic_resolution_handheld", "banjo_renut_render_height_handheld",
             TrDD(H_RES_HANDHELD, lines("banjo_renut_dynamic_handheld_low"), lines("banjo_renut_dynamic_handheld_high")));
  resolution(T_RES_DOCKED, "banjo_renut_dynamic_resolution_docked", "banjo_renut_render_height_docked",
             TrDD(H_RES_DOCKED, lines("banjo_renut_dynamic_docked_low"), lines("banjo_renut_dynamic_docked_high")));
  // ssasr-nx (2026-11-28, the user: "could we also add an option in the games config in game menu to adjust the gamma
  // or something like that because it's so bright"): ssasr_brightness (present.cpp), -5 darker to +3 brighter, live.
  // Only where the key is defined (the add above skips it elsewhere).
  {
    std::vector<Choice> steps;
    for (int b = -5; b <= 3; ++b)
      steps.push_back(C(b > 0 ? "+" + std::to_string(b) : std::to_string(b), std::to_string(b), std::to_string(b)));
    add(T_BRIGHTNESS, "ssasr_brightness", false, std::move(steps), 5, Tr(H_BRIGHTNESS));  // 0
  }
  // tasm-nx (2026-12-18, the user: "Satu baris Rumble"): no on / off row; the strength row below (0: off).
  // pgr4-nx (2026-12-11, the user: "instead of SMAA handheld/docked it will say Handheld anti-aliasing with No SMAA or
  // FXAA as an option", "also in the ingame config let users choose between a Bilinear upscale like we have now or
  // FSR1"): each console mode's anti-aliasing (renut_aa_handheld / _docked: Off, SMAA, or FXAA, the cheaper one), and the
  // upscale of an internal resolution below the display's (banjo_renut_upscale_filter: bilinear 0, FSR 1 2; the user:
  // "In the menu give option for FSR Full which is current implementation and FSR Lite which will lack RCAS": FSR Lite
  // 5, EASU alone). SMAA by
  // default (the base's banjo_renut_smaa); a build without the keys keeps the SMAA row.
  if (rex::cvar::GetFlagInfo("renut_aa_handheld") && rex::cvar::GetFlagInfo("renut_aa_docked")) {
    const auto aa = [] { return std::vector<Choice>{Q(Tr(C_OFF), "Off"), Q("SMAA", "SMAA"), Q("FXAA", "FXAA")}; };
    // tasm-nx (2026-12-14, the rebase on port 766; the user: "Ya, sembunyikan"): not the base's per-mode AA rows: SMAA
    // is TASM's own row, switched by its handheld / docked profiles (tasm_mode_profile.cpp); renut_aa_* are not read
    // (banjo_renut_tuning.cpp AaModeNow). No FXAA for now.
    (void)aa;
    add(T_SMAA, "banjo_renut_smaa", false, on_off(), 0, Tr(H_SMAA));
    add(T_UPSCALE, "banjo_renut_upscale_filter", false,
        // tasm-nx (2026-12-18, the user: "Hapus FSR Full/Lite"): no FSR (2.6-3.9 ms of GPU in a GPU-bound city)
        {C("Nearest", "3", "3"), C(Tr(C_BILINEAR), "0", "0"), C(Tr(C_BICUBIC), "1", "1")}, 1,
        Tr(H_UPSCALE));
  } else {
    add(T_SMAA, "banjo_renut_smaa", false, on_off(), 0, Tr(H_SMAA));
  }
  // pgr4-nx (2026-12-11, the user: "please add this" (blacklight_reswitch's LSFG), "this will be another option in the
  // user menu through button combination"): frame generation (renut_engine/gpu/backend/lsfg_present.cpp; off by
  // default) and its network, both at once; a build without them keeps no rows.
  if (rex::cvar::GetFlagInfo("renut_lsfg_mode") && rex::cvar::GetFlagInfo("renut_lsfg_performance")) {
    add(T_LSFG, "renut_lsfg_mode", false,
        {C("30 x2", "1", "1"), C("25 x2", "2", "2"), C("20 x2", "3", "3"), C(Tr(C_OFF), "0", "0")}, 3, Tr(H_LSFG));
    add(T_LSFGQ, "renut_lsfg_performance", false,
        {C(Tr(C_LSFG_PERF), "true", "true"), C(Tr(C_LSFG_QUAL), "false", "false")}, 0, Tr(H_LSFGQ));
  }
  // tasm-nx (2026-12-09, Settings group 1): keys the port already had, now in the menu.
  add(T_ANISO, "banjo_renut_anisotropy_cap", true,  // read once (graphics_options.cpp AnisotropyCap)
      {C(Tr(C_OFF), "1", "1"), C("2x", "2", "2"), C("4x", "4", "4"), C("8x", "8", "8")}, 1, Tr(H_ANISO));
  add(T_FARSHADOWS, "tasm_shadow_far_alternate", false,
      {C(Tr(C_ALTERNATE), "true", "true"), C(Tr(C_EVERYFRAME), "false", "false")}, 0, Tr(H_FARSHADOWS));
  add(T_FPS, "banjo_show_fps", false, on_off(), 1, Tr(H_FPS));  // Fps.h follows the key
  // tasm-nx (2026-12-10, the user: "kurangi beban simulasi kota"): tasm_city_density (src/cpu/tasm_city_life.cpp), read
  // when the city's manager is made (an area's load), so no restart.
  add(T_CITYDENSITY, "tasm_city_density", false,
      {C("100 %", "100", "100"), C("Auto", "0", "0"), C("75 %", "75", "75"), C("50 %", "50", "50")}, 3,  // 50 %
      Tr(H_CITYDENSITY));
  // tasm-nx (2026-12-10, the user: draw distance, "Mungkinkah dibuat menjadi auto?"): tasm_city_detail, the same file.
  add(T_CITYDETAIL, "tasm_city_detail", false,
      {C("100 %", "100", "100"), C("Auto", "0", "0"), C("75 %", "75", "75"), C("50 %", "50", "50")}, 1,
      Tr(H_CITYDETAIL));
  // tasm-nx (2026-12-10, notes 66): the game's own post effect switches (src/cpu/tasm_gpu_test.cpp), at the next frame.
  // tasm-nx (2026-12-18, the user: "Samakan tanda Default"): Off by default, as tasm_switch_defaults.toml has them.
  add(T_DOF, "tasm_dof", false, on_off(), 1, Tr(H_DOF));
  add(T_MOTIONBLUR, "tasm_motion_blur", false, on_off(), 1, Tr(H_MOTIONBLUR));
  add(T_SSAO, "tasm_ssao", false, on_off(), 1, Tr(H_SSAO));
  // tasm-nx (2026-12-18, the user: "Hapus Render rework"): no row for the experiment (notes 88; off, its default).
  // tasm-nx (2026-12-08): no MSAA row (the game resolves its G-buffer, and the 4 GB console has no memory for it).
  // Port 540 (pgr3-nx): MSAA and SMAA per console mode, when the per-mode keys rule (else the rows above stay as they
  // are: they write the keys that are read).
  {
    const ModeText& mode = kModeText[g_lang >= 0 && g_lang < kMenuLanguages ? g_lang : 0];
    // tasm-nx (2026-12-14, the rebase on port 766): never split: TASM's handheld / docked profiles
    // (tasm_mode_profile.cpp) switch banjo_renut_smaa themselves, so the base's per-mode SMAA keys must not apply too
    // (renut_msaa_smaa_per_mode = false in tasm_switch_defaults.toml; SmaaPerMode() is false).
    SplitRow(s, "banjo_renut_smaa", false, mode);
  }
  // blur-nx (2026-11-18, the user: "make 4 core mode an option ... on by default and a warning that it is highly
  // reccomended to be left on").
  // tasm-nx (2026-12-14, the user): no 4-core row; the start menu shows the cores in use, and the forwarder's NPDM is
  // always the four-core one (RexSwitchEnsureForwarderNpdm). T_FOURCORE / H_FOURCORE unused.
  // tasm-nx (2026-12-08): the strength the player's file has (0: off), in place of input_rumble's on / off.
  add(T_RUMBLE, "input_rumble_strength", false,
      {C(Tr(C_OFF), "0", "0"), C("15 %", "15", "15"), C("30 %", "30", "30"), C("45 %", "45", "45"),
       C("60 %", "60", "60"), C("80 %", "80", "80"), C("100 %", "100", "100")},
      3, Tr(H_RUMBLE));
  {
    std::vector<Choice> zone;  // tasm-nx (2026-12-09): the SDK's extra radial dead zone (0: the game's own only)
    for (int p = 0; p <= 30; p += 5)
      zone.push_back(p ? C(std::to_string(p) + " %", std::to_string(p), std::to_string(p)) : C(Tr(C_OFF), "0", "0"));
    add(T_DEADZONE, "input_stick_deadzone", false, std::move(zone), 0, Tr(H_DEADZONE));
  }
  add(T_XBOXLAYOUT, "input_xbox_layout", false, on_off(), 0, Tr(H_XBOXLAYOUT));
  add(T_NINMENUS, "input_nintendo_menus", false, on_off(), 0, Tr(H_NINMENUS));  // tasm-nx (2026-12-11)
  add(T_SIDEWAYS, "input_joycon_sideways", false, on_off(), 0, Tr(H_SIDEWAYS));
  add(T_SIDEWAYS_STICK, "input_joycon_sideways_stick", false, on_off(), 0, Tr(H_SIDEWAYS_STICK));
  // Port 540 (pgr3-nx): the right stick as the accelerator (input_right_stick_throttle; off by default; live). Only where
  // the key is defined (the Switch's input driver).
  // tasm-nx (2026-12-14, the rebase on port 766): not in TASM's rows: a racing game's accelerator, and Spider-Man's
  // right stick is the camera. The key stays off (its default; TASM's files never set it).
  if (false && rex::cvar::GetFlagInfo("input_right_stick_throttle")) {
    const ThrottleText& tt = kThrottleText[g_lang >= 0 && g_lang < kMenuLanguages ? g_lang : 0];
    Setting x;
    x.label = tt.label;
    x.key = "input_right_stick_throttle";
    x.help = tt.help;
    x.choices = {C(Tr(C_OFF), "false", "false"), C(Tr(C_ON), "true", "true")};
    x.default_choice = 0;
    x.always_in_file = false;
    s.push_back(std::move(x));
  }
  // blur-nx (2026-11-18, the user: "add an option to the config please exposed to the user to change the button config
  // combo to open the menu"): input_menu_combo; any other set in the file shows as it is written.
  add(T_MENUBUTTONS, "input_menu_combo", false,
      {Q("A+B+X+Y+L+R", "A+B+X+Y+L+R"), Q("L+R+(-)", "L+R+MINUS"), Q("L+R+(+)", "L+R+PLUS"),
       Q("ZL+ZR+(-)", "ZL+ZR+MINUS"), Q(Tr(C_STICKS), "LSTICK+RSTICK")},
      0, TrS(H_MENUBUTTONS, file.c_str()));
  // tasm-nx (2026-12-14): no Start menu row any more (every player goes through it); T_STARTMENU / H_STARTMENU unused.
  // blur-nx (2026-11-18, the user's requests): the menu's colour and font, both at once.
  add(T_MENUCOLOR, "menu_color", false,
      {Q(Tr(C_GREEN), "Green"), Q(Tr(C_YELLOW), "Yellow"), Q(Tr(C_RED), "Red"), Q(Tr(C_BLUE), "Blue"),
       Q(Tr(C_PURPLE), "Purple"), Q(Tr(C_PINK), "Pink"), Q(Tr(C_ORANGE), "Orange"), Q(Tr(C_WHITE), "White"),
       Q(Tr(C_RAINBOW), "Rainbow")},
      2, Tr(H_MENUCOLOR));  // tasm-nx (2026-12-14): Red
  for (Setting& x : s)  // the render targets are made anew for these: once, when the menu closes
    if (x.key == "banjo_renut_render_height_handheld" || x.key == "banjo_renut_render_height_docked" ||
        x.key == "banjo_renut_dynamic_resolution_handheld" || x.key == "banjo_renut_dynamic_resolution_docked" ||
        x.key == "msaa_level" || x.key == "msaa_level_handheld" || x.key == "msaa_level_docked")
      x.apply_on_close = true;
  // tasm-nx (2026-12-09): no rows for menu_font and menu_background_opacity (the file still sets them): a
  // shorter list on the handheld screen; the system font and 80 % read best over the game.
  if ((false)) {
  add(T_MENUFONT, "menu_font", false,
      {Q(Tr(C_SYSTEM), "System"), Q(Tr(C_PIXEL), "Pixel"), Q("Roboto", "Roboto"), Q("Karla", "Karla"),
       Q("Cousine", "Cousine")},
      0, Tr(H_MENUFONT));
  // Port 180 (the user, 2026-11-18): menu_background_opacity, under the colour and the font; Right: more solid.
  {
    std::vector<Choice> opacity;
    for (int p = 0; p <= 100; p += 10)
      opacity.push_back(C(std::to_string(p) + " %", std::to_string(p), std::to_string(p)));
    add(T_MENUOPACITY, "menu_background_opacity", false, std::move(opacity), 8, Tr(H_MENUOPACITY));  // 80 %
  }
  }
  if (g_game_rows)  // banjo-nx (2026-11-19): the game's own rows (game_menu.h)
    g_game_rows(s, g_lang, file);
  return s;
}

struct XboxButton {
  const char* label;      // as it is (A, LB, ...), or
  int label_id;           // the table's (-1: none)
  const char* suffix;     // input_pN_<suffix>
  const char* by_letter;  // the default Switch button (as the file names it), by letter / by position
  const char* by_position;
};
const XboxButton kXboxButtons[] = {
    {"A", -1, "a", "A", "B"},
    {"B", -1, "b", "B", "A"},
    {"X", -1, "x", "X", "Y"},
    {"Y", -1, "y", "Y", "X"},
    {"LB", -1, "lb", "L", "L"},
    {"RB", -1, "rb", "R", "R"},
    {"LT", -1, "lt", "ZL", "ZL"},
    {"RT", -1, "rt", "ZR", "ZR"},
    {nullptr, X_START, "start", "PLUS", "PLUS"},
    {nullptr, X_BACK, "back", "MINUS", "MINUS"},
    {nullptr, X_LS, "ls", "LSTICK", "LSTICK"},
    {nullptr, X_RS, "rs", "RSTICK", "RSTICK"},
    {nullptr, C_DPAD_UP, "up", "UP", "UP"},
    {nullptr, C_DPAD_DOWN, "down", "DOWN", "DOWN"},
    {nullptr, C_DPAD_LEFT, "left", "LEFT", "LEFT"},
    {nullptr, C_DPAD_RIGHT, "right", "RIGHT", "RIGHT"},
};
constexpr const char* kResetKey = "#reset";

const char* XboxButtonName(const XboxButton& b) { return b.label ? b.label : Tr(b.label_id); }

std::vector<Setting> MakeControls(int player) {
  std::vector<Choice> buttons = {Q(Tr(C_DEFAULT), "")};
  for (const char* raw : {"A", "B", "X", "Y", "L", "R", "ZL", "ZR", "PLUS", "MINUS", "LSTICK", "RSTICK", "UP", "DOWN",
                          "LEFT", "RIGHT", "SL", "SR", "NONE"})
    buttons.push_back(Q(ButtonName(raw), raw));
  std::vector<Setting> s;
  for (const XboxButton& b : kXboxButtons) {
    Setting x;
    x.label = std::string("Xbox ") + XboxButtonName(b);
    x.key = "input_p" + std::to_string(player + 1) + "_" + b.suffix;
    x.restart = false;
    x.always_in_file = false;
    x.choices = buttons;
    x.default_choice = 0;
    x.help = TrSD(H_CONTROL, XboxButtonName(b), player + 1);
    s.push_back(std::move(x));
  }
  Setting reset;
  reset.label = Tr(R_RESET);
  reset.key = kResetKey;
  reset.choices = {C(Tr(R_PRESS), "", "")};
  reset.help = TrD(H_RESET, player + 1);
  s.push_back(std::move(reset));
  return s;
}

int FindChoice(const Setting& s, const std::string& raw) {
  // tasm-nx (2026-12-18): a two-key row's choice also has the second key's value (an empty raw2: any).
  const std::string raw2 = s.key2.empty() ? std::string() : rex::cvar::GetFlagByName(s.key2);
  for (size_t i = 0; i < s.choices.size(); ++i)
    if (rex::string::compare_case(s.choices[i].raw.c_str(), raw.c_str()) == 0 &&
        (s.choices[i].raw2.empty() || rex::string::compare_case(s.choices[i].raw2.c_str(), raw2.c_str()) == 0))
      return int(i);
  return -1;
}

std::string CurrentRaw(const Setting& s) {
  if (s.key == "frame_cap") {
    const int fps = BlurFrameCapNow();
    return fps <= 0 ? "Off" : std::to_string(fps);
  }
  return rex::cvar::GetFlagByName(s.key);
}

const ImGuiKey kGamepadKeys[] = {
    ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceUp,   ImGuiKey_GamepadFaceLeft,
    ImGuiKey_GamepadDpadUp,   ImGuiKey_GamepadDpadDown,  ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight,
    ImGuiKey_GamepadL1,       ImGuiKey_GamepadR1,        ImGuiKey_GamepadL2,       ImGuiKey_GamepadR2,
    ImGuiKey_GamepadStart,    ImGuiKey_GamepadBack,      ImGuiKey_GamepadL3,       ImGuiKey_GamepadR3,
    ImGuiKey_Escape,          ImGuiKey_F8,               ImGuiKey_Enter,
};

bool Pressed(ImGuiKey a, ImGuiKey b = ImGuiKey_None, ImGuiKey c = ImGuiKey_None, bool repeat = true) {
  return ImGui::IsKeyPressed(a, repeat) || (b != ImGuiKey_None && ImGui::IsKeyPressed(b, repeat)) ||
         (c != ImGuiKey_None && ImGui::IsKeyPressed(c, repeat));
}

// The tabs' names in the menu's language (DrawTabs).
std::string TabName(int i) {
  if (i == 0) return Tr(T_TAB_SETTINGS);
  if (i == 1) return Tr(T_TAB_ACHIEVEMENTS);
  return TrD(T_TAB_CONTROLS, i - 1);
}

}  // namespace

MenuLook GetMenuLook(const ImGuiIO& io) {
  SetTheme(REXCVAR_GET(menu_color), ImGui::GetTime());
  PickTextFont(io);
  ImFont* font = MenuFont(io);
  MenuLook look{font,        font ? MenuFontSize(io) : ImGui::GetFontSize() * 1.55f,
                g_text_font, g_text_size,
                kAccent,     kAccentDim,
                kAccentDark, kPanel,
                kText,       kTextDim,
                kWarn,       RowOfXLanguage(rex::system::EffectiveLanguage())};
  const int large = io.DisplaySize.y > 900.0f ? 1 : 0;
  look.title_font = InAtlas(io, g_font_title[large]);
  look.title_size = large ? 84.0f : 56.0f;
  return look;
}

const char* GameMenuText(int id) { return Tr(id); }  // banjo-nx (2026-11-19): game_menu.h
std::vector<GameMenuDialog::Setting> GameMenuSettingsRows(int language_row, const std::string& file) {
  const int saved = g_lang;
  g_lang = language_row >= 0 && language_row < kMenuLanguages ? language_row : 0;
  std::vector<GameMenuDialog::Setting> rows = MakeSettings(file);
  g_lang = saved;
  return rows;
}
std::string GameMenuCurrentRaw(const GameMenuDialog::Setting& s) { return CurrentRaw(s); }

// ---- Fonts ----------------------------------------------------------------------------------------------------------

void AddGameMenuFonts(ImFontAtlas* atlas) {
  if (!atlas)
    return;
  // blur-nx (2026-11-18, the user: "add a couple font options as well for the UI including the debug pixelly font but
  // keep the current as default"): menu_font, baked at start (the Switch's drawer has a fixed atlas). The others are
  // Dear ImGui's own (misc/fonts: game_menu_fonts.h, made by CMake), kept in the NRO.
  // The glyphs: Latin (with Latin Extended-A), Cyrillic, punctuation and the CJK forms the texts use; every character
  // of the menu's texts in its language at start (the language key, "System" the console's) and the languages' own
  // names; Japanese and Chinese: their common characters too (the game's achievements in them).
  static ImVector<ImWchar> s_ranges;
  {
    static const ImWchar kBase[] = {0x0020, 0x017F, 0x0400, 0x045F, 0x2010, 0x2027, 0x2190, 0x2193, 0x25B2, 0x25C0,
                                    0x3000, 0x303F, 0xFF01, 0xFF5E, 0};
    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(kBase);
    const int lang = RowOfXLanguage(rex::system::EffectiveLanguage());
    for (int i = 0; i < kMenuTextCount; ++i)
      if (kMenuTextTable[lang][i])
        builder.AddText(kMenuTextTable[lang][i]);
    for (const char* n : kMenuLanguageNames)
      builder.AddText(n);
    if (lang == 8)
      builder.AddRanges(atlas->GetGlyphRangesJapanese());
    if (lang == 10 || lang == 11)
      builder.AddRanges(atlas->GetGlyphRangesChineseSimplifiedCommon());
    s_ranges.clear();
    builder.BuildRanges(&s_ranges);
    g_cjk_sizes_once = lang >= 8;
  }
  const ImWchar* kRanges = s_ranges.Data;
  const std::string& name = REXCVAR_GET(menu_font);
  auto is = [&](const char* n) { return rex::string::compare_case(name.c_str(), n) == 0; };
  ImFontConfig config;
  config.FontDataOwnedByAtlas = false;  // static data, or the system's shared memory
  config.OversampleH = 2;
  config.OversampleV = 1;
  const void* data = nullptr;
  int size = 0;
  float sizes[4] = {22.0f, 33.0f, 18.0f, 27.0f};  // the rows' and the smaller text's, for 720 and 1080 lines
  if (is("Pixel")) {
    // ProggyTiny (10 px) at 2x and 3x, whole pixels (the debug overlay's font).
    data = kMenuFontProggyTiny;
    size = int(sizeof(kMenuFontProggyTiny));
    config.OversampleH = 1;
    config.PixelSnapH = true;
    sizes[0] = 20.0f, sizes[1] = 30.0f, sizes[2] = 20.0f, sizes[3] = 30.0f;
  } else if (is("Roboto")) {
    data = kMenuFontRoboto, size = int(sizeof(kMenuFontRoboto));
  } else if (is("Karla")) {
    data = kMenuFontKarla, size = int(sizeof(kMenuFontKarla));
  } else if (is("Cousine")) {
    data = kMenuFontCousine, size = int(sizeof(kMenuFontCousine));
    sizes[0] = 20.0f, sizes[1] = 30.0f, sizes[2] = 17.0f, sizes[3] = 25.0f;
  }
#if REX_PLATFORM_SWITCH
  const bool shared_fonts = REXCVAR_GET(menu_shared_fonts);  // port 700
  if (shared_fonts)
    plInitialize(0 /* PlServiceType_User */);  // for the shared fonts (System, and the merged ones)
  if (!data && shared_fonts) {  // System (the default): the console's shared font
    BlurPlFontData font{};
    if (plGetSharedFontByType(&font, 0 /* PlSharedFontType_Standard */) == 0 && font.address && font.size) {
      data = font.address;
      size = int(font.size);
    }
  }
#endif
  if (!data) {  // no system font (the PC): Roboto
    data = kMenuFontRoboto;
    size = int(sizeof(kMenuFontRoboto));
  }
  void* bytes = const_cast<void*>(data);
  g_size_main[0] = sizes[0], g_size_main[1] = sizes[1], g_size_text[0] = sizes[2], g_size_text[1] = sizes[3];
  // The console's fonts merged in for the glyphs the chosen one lacks (Cyrillic, CJK, the languages' own names): the
  // standard (Latin, Cyrillic, Japanese), Korean, and the two Chinese ones.
  auto add = [&](float px) {
    ImFont* f = atlas->AddFontFromMemoryTTF(bytes, size, px, &config, kRanges);
#if REX_PLATFORM_SWITCH
    for (int type : {0 /* Standard */, 4 /* KO */, 1 /* ChineseSimplified */, 3 /* ChineseTraditional */}) {
      if (!REXCVAR_GET(menu_shared_fonts))  // port 700
        break;
      BlurPlFontData shared{};
      if (plGetSharedFontByType(&shared, type) != 0 || !shared.address || !shared.size || shared.address == data)
        continue;
      ImFontConfig merge = config;
      merge.MergeMode = true;
      merge.FontDataOwnedByAtlas = false;
      merge.PixelSnapH = false;
      merge.OversampleH = 2;
      atlas->AddFontFromMemoryTTF(shared.address, int(shared.size), px, &merge, kRanges);
    }
#endif
    return f;
  };
  // Japanese and Chinese (thousands of characters) at the 720-line sizes only; a 1080-line display scales them.
  g_font_small = add(sizes[0]);
  g_font_small_text = add(sizes[2]);
  g_font_large = g_cjk_sizes_once ? g_font_small : add(sizes[1]);
  g_font_large_text = g_cjk_sizes_once ? g_font_small_text : add(sizes[3]);
  // tasm-nx (2026-12-14): the start menu's title in Syncopate Bold (Latin only; the title is English in every language).
  ImFontConfig title;
  title.FontDataOwnedByAtlas = false;
  title.OversampleH = 2;
  title.OversampleV = 1;
  void* syncopate = const_cast<unsigned char*>(kMenuFontSyncopateBold);
  g_font_title[0] = atlas->AddFontFromMemoryTTF(syncopate, int(sizeof(kMenuFontSyncopateBold)), 56.0f, &title);
  g_font_title[1] = atlas->AddFontFromMemoryTTF(syncopate, int(sizeof(kMenuFontSyncopateBold)), 84.0f, &title);
}

// ---- The dialog -----------------------------------------------------------------------------------------------------

GameMenuDialog::GameMenuDialog(rex::ui::ImGuiDrawer* drawer, std::filesystem::path config_path,
                               std::function<rex::Runtime*()> runtime,
                               std::function<rex::ui::ImmediateDrawer*()> immediate_drawer)
    : rex::ui::ImGuiDialog(drawer),
      config_path_(std::move(config_path)),
      runtime_(std::move(runtime)),
      immediate_drawer_(std::move(immediate_drawer)) {
  rex::ui::RegisterBind("bind_game_menu", "F8", "Open or close the game menu (A+B+X+Y+L+R on the Switch)",
                        [this] { Toggle(); });
}

GameMenuDialog::~GameMenuDialog() {
  rex::ui::UnregisterBind("bind_game_menu");
  if (state_ != State::kClosed)
    rex::ui::SetGameInputBlocked(false);
}

void GameMenuDialog::Toggle() {
  if (state_ == State::kClosed)
    Open();
  else if (state_ == State::kOpening || state_ == State::kOpen)
    BeginClose();
}

// pgr4-nx (2026-12-11, blacklight_reswitch's): the menu open, for frame generation's pause
// (renut_engine/gpu/backend/lsfg_present.cpp); the overlay always has a frame of its own, so its draws cannot tell.
std::atomic<bool> g_renut_game_menu_open{false};

void GameMenuDialog::Open() {
  // The menu's language: the game's (the language key's choice, "System" the console's), as the game shows it: its own
  // data's language for that one (English when the game lacks it). The rows take it at their first open, and again
  // when it differs (the game's data may load after a first open).
  const int lang = UiLanguage();
  if (!loaded_ || lang != g_lang) {
    g_lang = lang;
    if (loaded_)
      Relabel();
  }
  prof_docked_ = renut::gpu::ConsoleDocked();  // tasm-nx (2026-12-14): the console's mode's profile first
  LoadValues();
  // tasm-nx (2026-12-14): board E's full-screen layout from the start menu (no game yet).
  full_ = !(runtime_ && runtime_());
  ach_cache_read_ = false;  // the cache again (the game may have written it since)
  rex::ui::SetGameInputBlocked(true);
  state_ = State::kOpening;
  g_renut_game_menu_open.store(true, std::memory_order_relaxed);
  scroll_to_row_ = true;
  draws_since_open_ = 0;  // port 436
  REXLOG_INFO("game menu: open");
}

void GameMenuDialog::BeginClose() {
  // The heavy live settings (the resolutions, MSAA) take their last choice now, once.
  for (Setting& s : settings_)
    if (s.apply_on_close && s.dirty)
      Apply(s);
  Save();
  state_ = State::kClosing;
  g_renut_game_menu_open.store(false, std::memory_order_relaxed);
  REXLOG_INFO("game menu: closed");
}

int GameMenuDialog::UiLanguage() const {
  uint32_t lang = rex::system::EffectiveLanguage();
  rex::Runtime* runtime = runtime_ ? runtime_() : nullptr;
  if (runtime && runtime->kernel_state()) {
    const auto db = runtime->kernel_state()->title_xdbf();
    if (db.is_valid())
      lang = uint32_t(db.GetExistingLanguage(static_cast<rex::system::XLanguage>(lang)));
  }
  return RowOfXLanguage(lang);
}

void GameMenuDialog::Relabel() {
  auto copy = [](std::vector<Setting>& to, const std::vector<Setting>& from) {
    for (size_t i = 0; i < to.size() && i < from.size(); ++i) {
      to[i].label = from[i].label;
      to[i].help = from[i].help;
      for (size_t j = 0; j < to[i].choices.size() && j < from[i].choices.size(); ++j)
        to[i].choices[j].label = from[i].choices[j].label;
    }
  };
  copy(settings_, MakeSettings(config_path_.filename().string()));
  for (int p = 0; p < 4; ++p)
    copy(controls_[p], MakeControls(p));
}

void GameMenuDialog::LoadValues() {
  if (!loaded_) {
    settings_ = MakeSettings(config_path_.filename().string());
    for (int p = 0; p < 4; ++p)
      controls_[p] = MakeControls(p);
  }
  auto load = [&](Setting& s) {
    if (s.key == kResetKey)
      return;
    // A * setting keeps what was chosen for the next start; the others show what the game runs with now.
    if (loaded_ && !s.per_mode && (s.restart || s.dirty))
      return;
    const std::string raw = s.per_mode ? tasm::ModeRaw(s.key, prof_docked_) : CurrentRaw(s);
    s.value = FindChoice(s, raw);
    if (s.value < 0)
      s.custom = raw;
    if (!loaded_)
      s.running = s.value;
  };
  for (Setting& s : settings_)
    load(s);
  for (auto& player : controls_)
    for (Setting& s : player)
      load(s);
  loaded_ = true;
}

void GameMenuDialog::Change(Setting& s, int step) {
  if (s.key == kResetKey) {
    for (auto& player : controls_)
      if (&player.back() == &s)
        for (Setting& b : player)
          if (b.key != kResetKey && b.value != b.default_choice) {
            b.value = b.default_choice;
            b.dirty = true;
            Apply(b);
          }
    return;
  }
  const int n = int(s.choices.size());
  if (n == 0)
    return;
  s.value = s.value < 0 ? (step > 0 ? 0 : n - 1) : (s.value + step % n + n) % n;
  MarkDirty(s);
  if (!s.apply_on_close)
    Apply(s);
}

void GameMenuDialog::MarkDirty(Setting& s) {
  if (s.per_mode && prof_docked_)
    s.dirty_dk = true;
  else
    s.dirty = true;
}

void GameMenuDialog::SetProfile(bool docked) {
  prof_docked_ = docked;
  for (Setting& s : settings_) {
    if (!s.per_mode)
      continue;
    const std::string raw = tasm::ModeRaw(s.key, docked);
    s.value = FindChoice(s, raw);
    if (s.value < 0)
      s.custom = raw;
  }
}

void GameMenuDialog::Apply(Setting& s) {
  // tasm-nx (2026-12-14): a per-mode key's value goes to the profile the menu edits (the key itself when that mode is
  // the console's now).
  if (s.per_mode) {
    if (s.value >= 0)
      tasm::ModeSet(s.key, prof_docked_, s.choices[size_t(s.value)].raw);
    return;
  }
  // tasm-nx (2026-12-08): from the start menu the game has not started: the language counts for this start.
  if (s.key == "language" && s.value >= 0 && !(runtime_ && runtime_())) {
    rex::cvar::SetFlagByName(s.key, s.choices[size_t(s.value)].raw);
    rex::system::ReloadLanguage();
    s.running = s.value;
    return;
  }
  // tasm-nx (2026-12-14, the user asked whether a * setting changed in the start menu counts for this start): yes. The
  // game has not started, and the * settings left (the anisotropy cap: read at the game's first sampler) are read
  // after Start, so the value is set now and counts for this start too.
  if (s.restart && s.value >= 0 && !(runtime_ && runtime_())) {
    rex::cvar::SetFlagByName(s.key, s.choices[size_t(s.value)].raw);
    s.running = s.value;
    return;
  }
  if (s.restart || s.value < 0)
    return;  // read at start: written for the next one
  const Choice& c = s.choices[size_t(s.value)];
  if (s.key == "frame_cap") {
    BlurSetFrameCapLive(c.raw == "Off" ? 0 : c.raw == "Game" ? -2 : std::atoi(c.raw.c_str()));  // pgr3-nx: -2 "Game"
    return;
  }
  if (s.key == "menu_font") {  // the atlas made again before the next frame, with this font
    rex::cvar::SetFlagByName(s.key, c.raw);
    imgui_drawer()->RequestFontRebuild();
    return;
  }
  if (s.key == "input_menu_combo") {  // the driver's own copy (the key's string is read at start only), and the key
    rex::cvar::SetFlagByName(s.key, c.raw);  // (the row reads it back at the next opening: the first test showed the old)
#if REX_PLATFORM_SWITCH
    rex::input::nx::SetGameMenuCombo(c.raw);
#endif
    return;
  }
  if (!rex::cvar::SetFlagByName(s.key, c.raw))
    REXLOG_WARN("game menu: {} = {} not taken", s.key, c.raw);
  if (!s.key2.empty() && !c.raw2.empty() && !rex::cvar::SetFlagByName(s.key2, c.raw2))  // tasm-nx (2026-12-18)
    REXLOG_WARN("game menu: {} = {} not taken", s.key2, c.raw2);
#if REX_PLATFORM_SWITCH
  if (s.key.rfind("input_p", 0) == 0)
    rex::input::nx::RebuildButtonMaps();
#endif
}

void GameMenuDialog::Save() {
  std::vector<FileEdit> edits;
  bool docked_changed = false;
  auto collect = [&](Setting& s) {
    if (s.per_mode) {  // tasm-nx (2026-12-14): the key keeps handheld's value; docked's go to tasm_docked_profile
      docked_changed |= s.dirty_dk;
      s.dirty_dk = false;
      if (!s.dirty)
        return;
      s.dirty = false;
      const int v = FindChoice(s, tasm::ModeRaw(s.key, false));
      if (v < 0)
        return;
      FileEdit e;
      e.key = s.key;
      e.toml = s.choices[size_t(v)].toml;
      edits.push_back(std::move(e));
      return;
    }
    if (!s.dirty || s.key == kResetKey || s.value < 0)
      return;
    s.dirty = false;
    FileEdit e;
    e.key = s.key;
    if (!s.always_in_file && s.value == s.default_choice)
      e.remove = true;
    else
      e.toml = s.choices[size_t(s.value)].toml;
    edits.push_back(std::move(e));
    if (!s.key2.empty() && !s.choices[size_t(s.value)].toml2.empty()) {  // tasm-nx (2026-12-18): the second key too
      FileEdit e2;
      e2.key = s.key2;
      e2.toml = s.choices[size_t(s.value)].toml2;
      edits.push_back(std::move(e2));
    }
  };
  for (Setting& s : settings_)
    collect(s);
  for (auto& player : controls_)
    for (Setting& s : player)
      collect(s);
  if (docked_changed) {
    FileEdit e;
    e.key = "tasm_docked_profile";
    e.toml = "\"" + tasm::DockedProfileText() + "\"";
    edits.push_back(std::move(e));
  }
  if (edits.empty())
    return;
  const bool ok = UpdateConfigFile(config_path_, edits);
  REXLOG_INFO("game menu: {} setting(s) written to {}{}", edits.size(), config_path_.string(), ok ? "" : ": FAILED");
#if REX_PLATFORM_SWITCH
  // The four-core option's file at once (the forwarder's NPDM), so the next start has the cores it says.
  for (const FileEdit& e : edits)
    if (e.key == "four_core_mode")
      REXLOG_INFO("game menu: four-core mode {}: {}", e.toml, RexSwitchApplyFourCoreMode(e.toml == "true" ? 1 : 0));
#endif
}

rex::system::AchievementManager* GameMenuDialog::Achievements() const {
  rex::Runtime* runtime = runtime_ ? runtime_() : nullptr;
  return runtime && runtime->kernel_state() ? &runtime->kernel_state()->achievements() : nullptr;
}

bool GameMenuDialog::AnyButtonDown() const {
  for (ImGuiKey k : kGamepadKeys)
    if (ImGui::IsKeyDown(k))
      return true;
  return false;
}

int GameMenuDialog::RowCount() const {
  if (tab_ == kSettings)
    return int(settings_.size());
  if (tab_ == kAchievements) {
    rex::system::AchievementManager* manager = Achievements();
    return manager ? int(manager->ListAchievements().size()) : 0;
  }
  return int(controls_[tab_ - kP1].size());
}

void GameMenuDialog::OnDraw(ImGuiIO& io) {
  KeepAchievementCache();  // tasm-nx (2026-12-14): for the start menu's Achievements tab
  if (state_ == State::kClosed)
    return;
  rex::ui::NoteGameInputBlockDrawn();  // port 524 (lp3-nx): the input block holds while the menu is drawn
  // Port 436 (2026-11-30; Theft4-NX's U21): proof in the log that the menu is drawn and presented, not only open (its
  // first frame and its 120th), with the overlay's counts.
  if (++draws_since_open_ == 1 || draws_since_open_ == 120) {
#if BANJO_RENUT_RENDERER
    const std::string overlay = renut::gpu::OverlayDiag();
#else
    const std::string overlay = "not Renut's renderer";
#endif
    REXLOG_INFO("game menu: frame {} drawn ({:.0f}x{:.0f}); the overlay so far: {}", draws_since_open_, io.DisplaySize.x,
                io.DisplaySize.y, overlay);
  }
  if (state_ == State::kClosing) {
    // Nothing drawn; the game gets its controllers back once every button is up (the + that closed the menu too).
    if (!AnyButtonDown()) {
      rex::ui::SetGameInputBlocked(false);
      state_ = State::kClosed;
    }
    return;
  }
  if (state_ == State::kOpening && !AnyButtonDown())
    state_ = State::kOpen;  // the six buttons that opened it are up: from now on the presses are the menu's
  if (full_)
    DrawFull(io);
  else
    DrawPanel(io);  // tasm-nx (2026-12-14): board E's in-game panel on the right
}

void GameMenuDialog::DrawTabs(float width) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float font = ImGui::GetFontSize();
  const float height = font * 1.9f;
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  // L and R at the ends, the tabs between them, as the mockup: names split by bars. The names in the rows' font when
  // they fit between L and R, else in the smaller text's (the console's first test: P3 and P4 ran off the right).
  const float hint_w = font * 1.6f;
  auto hint = [&](float x, const char* t) {
    const ImVec2 a(x, origin.y + height * 0.14f), b(x + hint_w, origin.y + height * 0.86f);
    dl->AddRect(a, b, U32(kAccentDim), 5.0f, 0, 2.0f);
    const ImVec2 ts = ImGui::CalcTextSize(t);
    dl->AddText(ImVec2(a.x + (hint_w - ts.x) * 0.5f, origin.y + (height - ts.y) * 0.5f), U32(kTextDim), t);
  };
  hint(origin.x, "L");
  hint(origin.x + width - hint_w, "R");
  const float room = width - 2.0f * (hint_w + font * 0.6f);
  ImFont* tab_font = ImGui::GetFont();
  float tab_size = font;
  float sep = font * 1.1f, pad = font * 0.45f;
  auto total_of = [&](ImFont* f, float size, float s) {
    float total = 0.0f;
    for (int i = 0; i < kTabCount; ++i)
      total += f->CalcTextSizeA(size, FLT_MAX, 0.0f, TabName(i).c_str()).x + (i ? s : 0.0f);
    return total;
  };
  if (total_of(tab_font, tab_size, sep) > room) {
    tab_font = g_text_font;
    tab_size = g_text_size;
    sep = tab_size * 1.1f;
    pad = tab_size * 0.45f;
  }
  const float total = total_of(tab_font, tab_size, sep);
  float x = origin.x + hint_w + font * 0.6f + std::max(0.0f, (room - total) * 0.5f);
  for (int i = 0; i < kTabCount; ++i) {
    if (i) {
      const ImVec2 bar(x + sep * 0.5f, origin.y + height * 0.22f);
      dl->AddLine(bar, ImVec2(bar.x, origin.y + height * 0.78f), U32(kAccentDim), 2.0f);
      x += sep;
    }
    const std::string name = TabName(i);
    const ImVec2 ts = tab_font->CalcTextSizeA(tab_size, FLT_MAX, 0.0f, name.c_str());
    const ImVec2 a(x - pad, origin.y + height * 0.1f), b(x + ts.x + pad, origin.y + height * 0.9f);
    ImGui::SetCursorScreenPos(a);
    ImGui::PushID(i);
    ImGui::InvisibleButton("##tab", ImVec2(b.x - a.x, b.y - a.y));
    if (ImGui::IsItemClicked() && state_ == State::kOpen && tab_ != i) {
      tab_ = i;
      scroll_to_row_ = true;
    }
    ImGui::PopID();
    if (i == tab_)
      dl->AddRectFilled(a, b, U32(kAccent), 6.0f);
    dl->AddText(tab_font, tab_size, ImVec2(x, origin.y + (height - ts.y) * 0.5f),
                i == tab_ ? U32(kBlack, 1.0f / kBlack.w) : U32(kText), name.c_str());
    x += ts.x;
  }
  // The thick line under the tabs (with Rainbow, the hues along it, turning).
  if (g_rainbow) {
    constexpr int kParts = 12;
    const float x0 = origin.x - 4.0f, w = width + 8.0f;
    for (int i = 0; i < kParts; ++i) {
      const ImU32 c0 = U32(Hue(g_rainbow_hue + float(i) / kParts)), c1 = U32(Hue(g_rainbow_hue + float(i + 1) / kParts));
      dl->AddRectFilledMultiColor(ImVec2(x0 + w * i / kParts, origin.y + height + 2.0f),
                                  ImVec2(x0 + w * (i + 1) / kParts, origin.y + height + 6.0f), c0, c1, c1, c0);
    }
  } else {
    dl->AddRectFilled(ImVec2(origin.x - 4.0f, origin.y + height + 2.0f),
                      ImVec2(origin.x + width + 4.0f, origin.y + height + 6.0f), U32(kAccent));
  }
  ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + height + 6.0f + font * 0.5f));
  ImGui::Dummy(ImVec2(width, 0.0f));
}

void GameMenuDialog::DrawSettingsRows(std::vector<Setting>& rows, bool controls, int player) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float width = ImGui::GetContentRegionAvail().x;
  const float font = ImGui::GetFontSize();
  const float pad = font * 0.7f;
  const float value_x = width * 0.52f;
  const float value_w = width - value_x - pad;
  const float arrow_w = font * 1.6f;
  const bool by_position = rex::cvar::GetFlagByName("input_xbox_layout") == "true";
  int& selected = row_[tab_];
  for (size_t i = 0; i < rows.size(); ++i) {
    Setting& s = rows[i];
    const bool sel = int(i) == selected;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(int(i));
    ImGui::InvisibleButton("##row", ImVec2(width, row_height_));
    if (ImGui::IsItemClicked() && state_ == State::kOpen) {
      const float mx = ImGui::GetIO().MousePos.x - p.x;
      if (s.key != kResetKey && mx >= value_x && mx < value_x + arrow_w)
        Change(s, -1);
      else if (mx >= value_x + value_w - arrow_w || (sel && mx >= value_x) || s.key == kResetKey)
        Change(s, +1);
      selected = int(i);
    }
    if (sel && scroll_to_row_) {
      // Whole rows: the chosen one in the middle where the list allows.
      const int visible = std::max(1, int(ImGui::GetWindowHeight() / row_height_ + 0.01f));
      const int first = std::clamp(int(i) - visible / 2, 0, std::max(0, int(rows.size()) - visible));
      ImGui::SetScrollY(float(first) * row_height_);
      scroll_to_row_ = false;
    }
    ImGui::PopID();
    // The row: a band and a bar for the chosen one, a thin line under the others.
    const ImVec2 a(p.x, p.y + 2.0f), b(p.x + width, p.y + row_height_ - 2.0f);
    if (sel) {
      dl->AddRectFilled(a, b, U32(kAccentDark), 6.0f);
      dl->AddRectFilled(a, ImVec2(a.x + 5.0f, b.y), U32(kAccent), 2.0f);
    } else {
      dl->AddLine(ImVec2(a.x + pad, b.y + 1.0f), ImVec2(b.x - pad, b.y + 1.0f), U32(kAccentDim, 0.35f), 1.0f);
    }
    const float ty = p.y + (row_height_ - font) * 0.5f;
    std::string label = s.label;
    dl->AddText(ImVec2(p.x + pad * 1.6f, ty), U32(sel ? kText : kTextDim), label.c_str());
    if (s.restart) {
      const float lw = ImGui::CalcTextSize(label.c_str()).x;
      dl->AddText(ImVec2(p.x + pad * 1.6f + lw + font * 0.15f, ty), U32(kAccent), "*");
    }
    // The value, between its arrows.
    std::string value;
    if (s.key == kResetKey) {
      value = s.choices[0].label;
    } else if (s.value < 0) {
      value = s.custom;
    } else if (controls && s.value == 0) {
      // "Default (B)": the Switch button the layout gives this Xbox button.
      const XboxButton& xb = kXboxButtons[i < std::size(kXboxButtons) ? i : 0];
      value = TrS(C_DEFAULT_OF, ButtonName(by_position ? xb.by_position : xb.by_letter).c_str());
    } else {
      value = s.choices[size_t(s.value)].label;
    }
    const bool pending = s.restart && s.value != s.running;
    const bool warn = s.key == "four_core_mode" && s.value != s.default_choice;  // Off: the warning's colour
    const ImVec2 vs = ImGui::CalcTextSize(value.c_str());
    const float vx = p.x + value_x + (value_w - vs.x) * 0.5f;
    dl->AddText(ImVec2(vx, ty), U32(warn ? kWarn : pending ? kPending : (sel ? kAccent : kText)), value.c_str());
    if (sel && s.key != kResetKey) {
      const float cy = p.y + row_height_ * 0.5f, h = font * 0.32f;
      const float lx = p.x + value_x + arrow_w * 0.35f, rx = p.x + value_x + value_w - arrow_w * 0.35f;
      dl->AddTriangleFilled(ImVec2(lx, cy), ImVec2(lx + h * 1.3f, cy - h), ImVec2(lx + h * 1.3f, cy + h), U32(kAccent));
      dl->AddTriangleFilled(ImVec2(rx, cy), ImVec2(rx - h * 1.3f, cy - h), ImVec2(rx - h * 1.3f, cy + h), U32(kAccent));
    }
    if (pending) {
      const char* tag = Tr(F_NEXT);
      const ImVec2 tsz = TextSize(tag);
      const float tx = std::min(vx + vs.x + font * 0.6f, p.x + width - tsz.x - pad);
      dl->AddText(g_text_font, g_text_size, ImVec2(tx, ty + (font - g_text_size) * 0.7f), U32(kPending, 0.85f), tag);
    }
  }
  (void)player;
}

void GameMenuDialog::DrawAchievements() {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float width = ImGui::GetContentRegionAvail().x;
  const float font = ImGui::GetFontSize();
  const float pad = font * 0.7f;
  rex::system::AchievementManager* manager = Achievements();
  if (!manager) {
    ImGui::TextColored(kTextDim, "%s", Tr(A_NOT_LOADED));
    return;
  }
  if (!icons_) {
    rex::ui::ImmediateDrawer* immediate = immediate_drawer_ ? immediate_drawer_() : nullptr;
    rex::Runtime* runtime = runtime_ ? runtime_() : nullptr;
    if (immediate && runtime)
      icons_ = std::make_unique<rex::ui::AchievementIconCache>(immediate, runtime);
  }
  const auto list = manager->ListAchievements();
  int unlocked = 0, earned = 0, total = 0;
  for (const auto& a : list) {
    total += int(a.gamerscore);
    if (manager->IsUnlocked(a.id)) {
      ++unlocked;
      earned += int(a.gamerscore);
    }
  }
  if (list.empty()) {
    ImGui::TextColored(kTextDim, "%s", Tr(A_NONE));
    return;
  }
  // The summary and its bar.
  {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    char line[96];
    std::snprintf(line, sizeof(line), "%s", TrDD(A_UNLOCKED_OF, unlocked, int(list.size())).c_str());
    dl->AddText(ImVec2(p.x + pad, p.y), U32(kText), line);
    std::snprintf(line, sizeof(line), "%dG / %dG", earned, total);
    const float gw = ImGui::CalcTextSize(line).x;
    dl->AddText(ImVec2(p.x + width - pad - gw, p.y), U32(kAccent), line);
    const float by = p.y + font * 1.35f, bh = font * 0.32f;
    dl->AddRectFilled(ImVec2(p.x + pad, by), ImVec2(p.x + width - pad, by + bh), U32(kAccentDark), bh * 0.5f);
    const float frac = float(unlocked) / float(list.size());
    if (frac > 0.0f)
      dl->AddRectFilled(ImVec2(p.x + pad, by), ImVec2(p.x + pad + (width - 2.0f * pad) * frac, by + bh), U32(kAccent),
                        bh * 0.5f);
    ImGui::Dummy(ImVec2(width, font * 2.1f));
  }
  const float row_h = font * 2.9f;
  const float icon = row_h - font * 0.6f;
  int& selected = row_[tab_];
  ImGui::BeginChild("##ach", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar);
  ImDrawList* cl = ImGui::GetWindowDrawList();
  const float cw = ImGui::GetContentRegionAvail().x;
  for (size_t i = 0; i < list.size(); ++i) {
    const auto& a = list[i];
    const bool got = manager->IsUnlocked(a.id);
    const bool sel = int(i) == selected;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(int(i));
    ImGui::InvisibleButton("##a", ImVec2(cw, row_h));
    if (ImGui::IsItemClicked() && state_ == State::kOpen)
      selected = int(i);
    if (sel && scroll_to_row_) {
      const int visible = std::max(1, int(ImGui::GetWindowHeight() / row_h + 0.01f));
      const int first = std::clamp(int(i) - visible / 2, 0, std::max(0, int(list.size()) - visible));
      ImGui::SetScrollY(float(first) * row_h);
      scroll_to_row_ = false;
    }
    ImGui::PopID();
    const ImVec2 ra(p.x, p.y + 2.0f), rb(p.x + cw, p.y + row_h - 2.0f);
    if (sel) {
      cl->AddRectFilled(ra, rb, U32(kAccentDark), 6.0f);
      cl->AddRectFilled(ra, ImVec2(ra.x + 5.0f, rb.y), U32(kAccent), 2.0f);
    } else if (got) {
      cl->AddRectFilled(ra, rb, U32(kPanel), 6.0f);
    }
    // The game's own image (its default.xex's), dimmed while locked.
    const ImVec2 ia(p.x + pad * 1.4f, p.y + (row_h - icon) * 0.5f), ib(ia.x + icon, ia.y + icon);
    rex::ui::ImmediateTexture* tex = icons_ ? icons_->GetIcon(a) : nullptr;
    if (tex)
      cl->AddImage(reinterpret_cast<ImTextureID>(tex), ia, ib, ImVec2(0, 0), ImVec2(1, 1),
                   got ? IM_COL32_WHITE : IM_COL32(90, 110, 95, 255));
    else
      cl->AddRect(ia, ib, U32(kAccentDim), 4.0f, 0, 2.0f);
    cl->AddRect(ia, ib, U32(got ? kAccent : kAccentDim), 4.0f, 0, got ? 2.0f : 1.0f);
    const float tx = ib.x + pad;
    const float text_w = p.x + cw - pad - tx;
    char score[16];
    std::snprintf(score, sizeof(score), "%uG", a.gamerscore);
    const float sw = ImGui::CalcTextSize(score).x;
    cl->AddText(ImVec2(p.x + cw - pad - sw, p.y + font * 0.35f), U32(got ? kAccent : kTextDim), score);
    cl->AddText(ImVec2(tx, p.y + font * 0.35f), U32(got ? kText : kTextDim), a.label.c_str());
    const std::string& desc = got ? a.description : a.unachieved_description;
    const char* tag = got ? Tr(A_UNLOCKED) : nullptr;
    const float tw = tag ? TextSize(tag).x + pad : 0.0f;
    cl->AddText(g_text_font, g_text_size, ImVec2(tx, p.y + font * 1.55f), U32(kTextDim, got ? 1.0f : 0.8f), desc.c_str(),
                nullptr, text_w - tw);
    if (tag)
      cl->AddText(g_text_font, g_text_size, ImVec2(p.x + cw - pad - TextSize(tag).x, p.y + font * 1.55f), U32(kAccent), tag);
  }
  ImGui::EndChild();
}

namespace {
// The footer's texts, in the menu's language.
#define kNote Tr(F_NOTE)
#define kKeysList Tr(F_KEYS)
#define kKeysScroll Tr(F_KEYS_SCROLL)
}  // namespace

// The chosen row's help (and whether it is the four-core warning).
static const std::string* HelpOf(int tab, const int* rows, const std::vector<GameMenuDialog::Setting>& settings,
                                 const std::vector<GameMenuDialog::Setting>* controls, bool* warning) {
  if (warning)
    *warning = false;
  if (tab == 0 && rows[0] < int(settings.size())) {
    if (warning)
      *warning = settings[size_t(rows[0])].key == "four_core_mode";
    return &settings[size_t(rows[0])].help;
  }
  if (tab >= 2 && tab < 6 && rows[tab] < int(controls[tab - 2].size()))
    return &controls[tab - 2][size_t(rows[tab])].help;
  return nullptr;
}

// The footer: the chosen row's help, then the * note (the Settings tab) and the buttons, on one line when they fit
// side by side, else on two. Its height is the same on every tab (the window's too): the tallest help of any row, and
// the note's line whether shown or not. Little padding (the user: "get rid of some white space at the bottom").
float GameMenuDialog::FooterHeight(float width) const {
  const float font = ImGui::GetFontSize();
  const float line = g_text_size * 1.3f;
  float help_h = line;
  auto taller = [&](const std::vector<Setting>& rows) {
    for (const Setting& s : rows)
      if (!s.help.empty())
        help_h = std::max(help_h, TextSize(s.help.c_str(), width - font * 0.6f).y + g_text_size * 0.3f);
  };
  taller(settings_);
  taller(controls_[0]);
  const bool one_line = TextSize(kNote).x + TextSize(kKeysList).x + font * 1.5f <= width;
  return font * 0.55f + help_h + line * (one_line ? 1.0f : 2.0f);
}

float GameMenuDialog::FooterKeysHeight() const {
  return ImGui::GetFontSize() * 0.55f + g_text_size * 1.3f;
}

void GameMenuDialog::DrawFooter(float height) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float width = ImGui::GetContentRegionAvail().x;
  const float font = ImGui::GetFontSize();
  const float line = g_text_size * 1.3f;
  const ImVec2 p = ImGui::GetCursorScreenPos();
  dl->AddLine(ImVec2(p.x - 4.0f, p.y + font * 0.2f), ImVec2(p.x + width + 4.0f, p.y + font * 0.2f), U32(kAccentDim), 2.0f);
  bool warning = false;
  const std::string* help = HelpOf(tab_, row_, settings_, controls_, &warning);
  if (help && !help->empty())
    dl->AddText(g_text_font, g_text_size, ImVec2(p.x + font * 0.3f, p.y + font * 0.45f),
                U32(warning ? kWarn : kTextDim), help->c_str(), nullptr, width - font * 0.6f);
  // The * note and the buttons, at the bottom.
  const char* keys = tab_ == kAchievements ? kKeysScroll : kKeysList;
  const bool note = tab_ == kSettings;
  const bool one_line = TextSize(kNote).x + TextSize(kKeysList).x + font * 1.5f <= width;
  const float keys_y = p.y + height - line + (line - g_text_size) * 0.5f;
  dl->AddText(g_text_font, g_text_size, ImVec2(p.x + width - TextSize(keys).x - font * 0.3f, keys_y), U32(kTextDim),
              keys);
  if (note)
    dl->AddText(g_text_font, g_text_size, ImVec2(p.x + font * 0.3f, one_line ? keys_y : keys_y - line), U32(kAccent),
                kNote);
  ImGui::Dummy(ImVec2(width, height));
}

// ---- tasm-nx (2026-12-14, the user: "lanjut ke menu settings layar penuh"): board E's full-screen Settings -------------
// From the start menu (no game yet): the tabs on top, the categories on the left, the rows in the middle, the chosen
// row's help on the right, the buttons at the bottom. Board coordinates (1280x720), scaled to the display. In the game
// the menu stays the old window until the in-game panel (board G) replaces it.

namespace {

enum FullText {
  F_CAT_GRAPHICS, F_CAT_PERF, F_CAT_CONTROLS, F_CAT_INTERFACE, F_TAB_CONTROLS, F_FROM_START, F_CHANGE, F_BACK,
  F_CATEGORY, F_DEFAULT_KEY, F_TAB, F_DEFAULT, F_TAKES, F_NOW, F_ON_CLOSE, F_RESTART, F_CHIP_RESTART, F_CHIP_EXP,
  F_RESUME, F_CLOSE, F_HANDHELD, F_DOCKED, F_NOW_TAG, F_PROFILE, F_PROF_HH, F_PROF_DK, F_COUNT
};
const char* const kFullText[5][F_COUNT] = {
    {"Graphics", "Performance", "Controls", "Interface", "Controls", "Opened from the start menu", "Change", "Back",
     "Category", "Default", "Tab", "Default:", "Takes effect:", "right away", "when the menu closes", "after a restart",
     "RESTART", "EXPERIMENTAL", "Resume", "Close", "Handheld", "Docked", "NOW", "Profile", "Handheld profile: used in handheld and tabletop mode.", "Docked profile: used while the Switch is in its dock."},
    {"Graphismes", "Performances", "Commandes", "Interface", "Commandes", "Ouvert depuis le menu de démarrage",
     "Modifier", "Retour", "Catégorie", "Par défaut", "Onglet", "Par défaut :", "Prend effet :", "tout de suite",
     "à la fermeture du menu", "après un redémarrage", "REDÉMARRAGE", "EXPÉRIMENTAL", "Reprendre", "Fermer", "Portable", "Station", "ACTIF", "Profil", "Profil portable : en mode portable et sur table.", "Profil station : quand la Switch est sur sa station."},
    {"Grafik", "Leistung", "Steuerung", "Oberfläche", "Steuerung", "Aus dem Startmenü geöffnet", "Ändern", "Zurück",
     "Kategorie", "Standard", "Reiter", "Standard:", "Wirkt:", "sofort", "beim Schließen des Menüs",
     "nach einem Neustart", "NEUSTART", "EXPERIMENTELL", "Fortsetzen", "Schließen", "Handheld", "TV-Modus", "AKTIV", "Profil", "Handheld-Profil: im Handheld- und Tisch-Modus.", "TV-Profil: wenn die Switch in der Station steht."},
    {"Grafica", "Prestazioni", "Comandi", "Interfaccia", "Comandi", "Aperto dal menu iniziale", "Cambia", "Indietro",
     "Categoria", "Predefinito", "Scheda", "Predefinito:", "Effetto:", "subito", "alla chiusura del menu",
     "dopo un riavvio", "RIAVVIO", "SPERIMENTALE", "Riprendi", "Chiudi", "Portatile", "TV", "ORA", "Profilo", "Profilo portatile: in modalità portatile e da tavolo.", "Profilo TV: quando la Switch è nella base."},
    {"Gráficos", "Rendimiento", "Controles", "Interfaz", "Controles", "Abierto desde el menú de inicio", "Cambiar",
     "Atrás", "Categoría", "Predeterminado", "Pestaña", "Predeterminado:", "Se aplica:", "al momento",
     "al cerrar el menú", "tras reiniciar", "REINICIO", "EXPERIMENTAL", "Reanudar", "Cerrar", "Portátil", "Televisor", "AHORA", "Perfil", "Perfil portátil: en modo portátil y sobremesa.", "Perfil televisor: con la Switch en su base."},
};
const char* FT(int lang, FullText id) { return kFullText[lang >= 0 && lang < 5 ? lang : 0][id]; }

enum AchText {
  A2_PROGRESS, A2_OF, A2_GAMERSCORE, A2_SHOW, A2_ALL, A2_UNLOCKED, A2_LOCKED, A2_LAST, A2_NONE, A2_PLAY_ONCE,
  A2_UNLOCKED_ON, A2_LOCKED_ONE, A2_FILTER, A2_COUNT
};
const char* const kAchText[5][A2_COUNT] = {
    {"PROGRESS", "of %d unlocked", "Gamerscore", "SHOW", "All", "Unlocked", "Locked", "Last unlocked:", "none yet",
     "Start the game once: its achievements load with it, and show here from then on.", "Unlocked %s", "Locked",
     "Filter"},
    {"PROGRESSION", "sur %d débloqués", "Gamerscore", "AFFICHER", "Tous", "Débloqués", "Verrouillés",
     "Dernier débloqué :", "aucun pour l'instant",
     "Lancez le jeu une fois : ses succès se chargent avec lui, puis s'affichent ici.", "Débloqué le %s",
     "Verrouillé", "Filtre"},
    {"FORTSCHRITT", "von %d freigeschaltet", "Gamerscore", "ANZEIGEN", "Alle", "Freigeschaltet", "Gesperrt",
     "Zuletzt freigeschaltet:", "noch keiner",
     "Starte das Spiel einmal: die Erfolge laden mit ihm und stehen danach hier.", "Freigeschaltet am %s",
     "Gesperrt", "Filter"},
    {"PROGRESSI", "su %d sbloccati", "Gamerscore", "MOSTRA", "Tutti", "Sbloccati", "Bloccati", "Ultimo sbloccato:",
     "ancora nessuno", "Avvia il gioco una volta: gli obiettivi si caricano con lui e poi compaiono qui.",
     "Sbloccato il %s", "Bloccato", "Filtro"},
    {"PROGRESO", "de %d desbloqueados", "Gamerscore", "MOSTRAR", "Todos", "Desbloqueados", "Bloqueados",
     "Último desbloqueado:", "ninguno aún",
     "Inicia el juego una vez: los logros se cargan con él y desde entonces aparecen aquí.", "Desbloqueado el %s",
     "Bloqueado", "Filtro"},
};
// A FILETIME (100 ns since 1601) as the date, YYYY-MM-DD (the same in every language).
std::string AchDate(uint64_t filetime) {
  if (filetime < 116444736000000000ULL)
    return {};
  const std::time_t t = std::time_t(filetime / 10000000ULL - 11644473600ULL);
  std::tm tm{};
#if defined(_WIN32)  // tasm-nx (2026-12-15): the PC build (MSVC's CRT has gmtime_s, arguments swapped)
  if (gmtime_s(&tm, &t) != 0)
    return {};
#else
  if (!gmtime_r(&t, &tm))
    return {};
#endif
  char out[16];
  std::strftime(out, sizeof(out), "%Y-%m-%d", &tm);
  return out;
}
std::string OneLine(std::string s) {
  for (char& c : s)
    if (c == '\t' || c == '\n' || c == '\r')
      c = ' ';
  return s;
}

}  // namespace

namespace {

constexpr int kFullCats = 4;
// The board's categories, by the row's key.
int CategoryOf(const std::string& key) {
  if (key == "language" || key == "menu_color" || key == "menu_font" || key == "menu_background_opacity")
    return 3;
  if (key.rfind("input_", 0) == 0)
    return 2;
  if (key == "banjo_renut_smaa" || key.rfind("tasm_", 0) == 0)
    return 1;
  return 0;
}

ImU32 Col(int r, int g, int b, float a = 1.0f) { return IM_COL32(r, g, b, int(a * 255.0f + 0.5f)); }
const ImU32 kNavy = IM_COL32(0x0d, 0x1b, 0x3d, 255);
const ImU32 kGlass = IM_COL32(0x0d, 0x1b, 0x3d, 204);
const ImU32 kGlassLine = IM_COL32(255, 255, 255, 46);
const ImU32 kSoft = IM_COL32(0xdf, 0xe6, 0xf3, 255);
const ImU32 kMuted = IM_COL32(0xc3, 0xcf, 0xe4, 255);
const ImU32 kLabelGrey = IM_COL32(0xaa, 0xb4, 0xc8, 255);
const ImU32 kInk = IM_COL32(0x14, 0x18, 0x21, 255);

void Spaced(ImDrawList* dl, ImFont* f, float size, ImVec2 at, ImU32 col, const char* text, float em) {
  for (const char* p = text; *p;) {
    const char* next = p + 1;
    while (*next && (uint8_t(*next) & 0xC0) == 0x80)
      ++next;
    dl->AddText(f, size, at, col, p, next);
    at.x += f->CalcTextSizeA(size, FLT_MAX, 0.0f, p, next).x + size * em;
    p = next;
  }
}

}  // namespace

}  // namespace blur

extern "C" const char* RexAppBuildShort(void);  // src/build_stamp.cpp

namespace blur {


// tasm-nx (2026-12-14): the achievements before the game runs. The game loads them with its program (its XDBF), so the
// start menu has none: while the game runs, their list and the unlocks are kept in cache/achievements.txt next to the
// settings' file (the player's own data, on their card), and the start menu's Achievements tab reads that.
std::filesystem::path GameMenuDialog::AchievementCacheFile() const {
  return config_path_.parent_path() / "cache" / "achievements.txt";
}

void GameMenuDialog::KeepAchievementCache() {
  rex::system::AchievementManager* manager = Achievements();
  if (!manager)
    return;
  if (ach_written_)
    return;
  if (manager->ListAchievements().empty())
    return;  // not loaded yet
  ach_written_ = true;
  WriteAchievementCache(manager);
  if (!ach_listener_) {
    ach_listener_ = true;
    // Each unlock written at once (on the game's thread: a small file), so the next start shows it.
    manager->RegisterUnlockCallback(
        [this, manager](const rex::system::AchievementEvent&) { WriteAchievementCache(manager); });
  }
}

void GameMenuDialog::WriteAchievementCache(rex::system::AchievementManager* manager) {
  static std::mutex mutex;
  std::lock_guard<std::mutex> lock(mutex);
  const auto list = manager->ListAchievements();
  std::error_code ec;
  std::filesystem::create_directories(AchievementCacheFile().parent_path(), ec);
  std::ofstream out(AchievementCacheFile(), std::ios::binary | std::ios::trunc);
  for (const auto& a : list)
    out << a.id << '\t' << a.gamerscore << '\t' << manager->GetUnlockTime(a.id) << '\t' << OneLine(a.label) << '\t'
        << OneLine(a.description) << '\t' << OneLine(a.unachieved_description) << '\n';
  REXLOG_INFO("game menu: {} achievement(s) kept for the start menu", list.size());
}

const std::vector<GameMenuDialog::AchRow>& GameMenuDialog::AchievementRows() {
  if (rex::system::AchievementManager* manager = Achievements()) {
    ach_rows_.clear();
    for (const auto& a : manager->ListAchievements())
      ach_rows_.push_back({a.id, a.gamerscore, manager->IsUnlocked(a.id) ? std::max<uint64_t>(1, manager->GetUnlockTime(a.id)) : 0,
                           a.label, a.description, a.unachieved_description});
    return ach_rows_;
  }
  if (!ach_cache_read_) {
    ach_cache_read_ = true;
    ach_rows_.clear();
    std::ifstream in(AchievementCacheFile(), std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
      std::vector<std::string> f;
      size_t at = 0;
      for (size_t tab; (tab = line.find('\t', at)) != std::string::npos; at = tab + 1)
        f.push_back(line.substr(at, tab - at));
      f.push_back(line.substr(at));
      if (f.size() < 6)
        continue;
      ach_rows_.push_back({uint32_t(std::strtoul(f[0].c_str(), nullptr, 10)), uint32_t(std::strtoul(f[1].c_str(), nullptr, 10)),
                           std::strtoull(f[2].c_str(), nullptr, 10), f[3], f[4], f[5]});
    }
  }
  return ach_rows_;
}

// tasm-nx (2026-12-14): the Handheld | Docked bar (board E): the profile edited on the accent, NOW on the console's
// mode. Returns the half touched (-1 none).
int ProfileBar(ImDrawList* dl, ImFont* font, ImFont* small, ImVec2 a, ImVec2 b, float s, bool edited_docked,
               bool console_docked, ImU32 accent, ImU32 ink, int lang, bool can_touch) {
  dl->AddRectFilled(a, b, Col(0, 0, 0, 0.30f), 6.0f * s);
  int touched = -1;
  const float half = (b.x - a.x - 9.0f * s) * 0.5f;
  for (int k = 0; k < 2; ++k) {
    const ImVec2 ha(a.x + 3.0f * s + float(k) * (half + 3.0f * s), a.y + 3.0f * s), hb(ha.x + half, b.y - 3.0f * s);
    ImGui::PushID(1100 + k);
    ImGui::SetCursorScreenPos(ha);
    if (ImGui::InvisibleButton("##prof", {std::max(1.0f, hb.x - ha.x), std::max(1.0f, hb.y - ha.y)}) && can_touch)
      touched = k;
    ImGui::PopID();
    const bool on = (k == 1) == edited_docked;
    if (on)
      dl->AddRectFilled(ha, hb, accent, 4.0f * s);
    const char* name = FT(lang, k ? F_DOCKED : F_HANDHELD);
    const float fs = 13.0f * s;
    const ImVec2 nz = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, name);
    const bool now = (k == 1) == console_docked;
    const char* tag = FT(lang, F_NOW_TAG);
    const float ts = 9.0f * s, tw = small->CalcTextSizeA(ts, FLT_MAX, 0.0f, tag).x + 0.1f * ts * float(std::strlen(tag));
    const float total = nz.x + (now ? tw + 18.0f * s : 0.0f);
    const float x = (ha.x + hb.x - total) * 0.5f, cy = (ha.y + hb.y) * 0.5f;
    dl->AddText(font, fs, {x, cy - nz.y * 0.5f}, on ? ink : kMuted, name);
    if (now) {
      const ImVec2 ta(x + nz.x + 8.0f * s, cy - 7.0f * s), tb(ta.x + tw + 10.0f * s, cy + 7.0f * s);
      dl->AddRectFilled(ta, tb, on ? Col(255, 255, 255, 0.9f) : Col(0x7e, 0xe2, 0xa0, 0.9f), 3.0f * s);
      Spaced(dl, small, ts, {ta.x + 5.0f * s, cy - ts * 0.6f}, kNavy, tag, 0.1f);
    }
  }
  return touched;
}

void GameMenuDialog::DrawFull(ImGuiIO& io) {
  const MenuLook look = GetMenuLook(io);
  const int lang = look.language;
  ImFont* font = look.font ? look.font : ImGui::GetFont();
  ImFont* small = look.text_font ? look.text_font : font;
  const float w = io.DisplaySize.x, h = io.DisplaySize.y, s = h / 720.0f;
  const float ox = (w - 1280.0f * s) * 0.5f;  // wider than 16:9: the board centred
  auto at = [&](float x, float y) { return ImVec2(ox + x * s, y * s); };
  const ImU32 accent = U32(look.accent), white = IM_COL32_WHITE;
  const bool light = look.accent.x * 0.3f + look.accent.y * 0.59f + look.accent.z * 0.11f > 0.6f;
  const ImU32 on_white = light ? kInk : accent, accent_text = light ? kInk : white;
  // A selects, B goes back, as ImGui takes the buttons (the bottom one is A with the Xbox layout).
  const bool swap = io.ConfigNavSwapGamepadButtons;
  const ImGuiKey confirm = swap ? ImGuiKey_GamepadFaceRight : ImGuiKey_GamepadFaceDown;
  const ImGuiKey cancel = swap ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight;
  static const int kTabs[3] = {kSettings, kP1, kAchievements};
  int tab_index = tab_ == kP1 ? 1 : tab_ == kAchievements ? 2 : 0;
  tab_ = kTabs[tab_index];

  // The rows this view shows: the category's on the Settings tab, player 1's buttons on Controls.
  std::vector<int> count(kFullCats, 0);
  for (const Setting& x : settings_)
    ++count[size_t(CategoryOf(x.key))];
  if (count[size_t(cat_)] == 0)
    cat_ = 0;
  auto view = [&]() {
    std::vector<Setting*> v;
    if (tab_ == kSettings) {
      for (Setting& x : settings_)
        if (CategoryOf(x.key) == cat_)
          v.push_back(&x);
    } else if (tab_ == kP1) {
      for (Setting& x : controls_[0])
        v.push_back(&x);
    }
    return v;
  };
  std::vector<Setting*> rows = view();
  int& sel = tab_ == kSettings ? cat_row_[cat_] : row_[tab_];

  // ---- Input ----
  if (state_ == State::kOpen) {
    if (Pressed(ImGuiKey_GamepadStart, ImGuiKey_Escape, ImGuiKey_None, false) ||
        Pressed(cancel, ImGuiKey_Backspace, ImGuiKey_None, false)) {
      BeginClose();
      return;
    }
    if (Pressed(ImGuiKey_GamepadL2, ImGuiKey_None, ImGuiKey_None, false))
      tab_index = (tab_index + 2) % 3;
    if (Pressed(ImGuiKey_GamepadR2, ImGuiKey_None, ImGuiKey_None, false))
      tab_index = (tab_index + 1) % 3;
    bool moved = false;  // a new tab or category: its rows are made again below, no row input this frame
    if (kTabs[tab_index] != tab_) {
      tab_ = kTabs[tab_index];
      scroll_to_row_ = true;
      moved = true;
    }
    if (!moved && tab_ == kAchievements) {
      const int f = Pressed(ImGuiKey_GamepadL1, ImGuiKey_PageUp, ImGuiKey_None, false)   ? 2
                    : Pressed(ImGuiKey_GamepadR1, ImGuiKey_PageDown, ImGuiKey_None, false) ? 1
                                                                                            : 0;
      if (f) {
        ach_filter_ = (ach_filter_ + f) % 3;
        row_[kAchievements] = 0;
        scroll_to_row_ = true;
        moved = true;
      } else {
        const std::vector<AchRow>& all = AchievementRows();
        int n = 0;
        for (const AchRow& r : all)
          n += ach_filter_ == 0 || (ach_filter_ == 1) == (r.unlocked != 0);
        int& pick = row_[kAchievements];
        if (n > 0) {
          const int up = Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp, ImGuiKey_UpArrow) ? -2 : 0;
          const int down = Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown, ImGuiKey_DownArrow) ? 2 : 0;
          const int left = Pressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft, ImGuiKey_LeftArrow) ? -1 : 0;
          const int right = Pressed(ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight, ImGuiKey_RightArrow) ? 1 : 0;
          const int step = up + down + left + right;
          if (step)
            pick = std::clamp(pick + step, 0, n - 1);
        }
        moved = true;  // (no rows' input below)
      }
    }
    if (!moved && tab_ == kSettings && Pressed(ImGuiKey_GamepadFaceLeft, ImGuiKey_P, ImGuiKey_None, false))
      SetProfile(!prof_docked_);  // tasm-nx (2026-12-14): Y, the other mode's profile
    if (!moved && tab_ == kSettings) {
      int step = Pressed(ImGuiKey_GamepadL1, ImGuiKey_PageUp, ImGuiKey_None, false)   ? -1
                 : Pressed(ImGuiKey_GamepadR1, ImGuiKey_PageDown, ImGuiKey_None, false) ? 1
                                                                                         : 0;
      if (step) {
        do
          cat_ = (cat_ + step + kFullCats) % kFullCats;
        while (count[size_t(cat_)] == 0);
        scroll_to_row_ = true;
        moved = true;
      }
    }
    const int n = tab_ == kAchievements ? RowCount() : int(rows.size());
    if (n > 0 && !moved) {
      if (Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp, ImGuiKey_UpArrow)) {
        sel = (sel + n - 1) % n;
        scroll_to_row_ = true;
      }
      if (Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown, ImGuiKey_DownArrow)) {
        sel = (sel + 1) % n;
        scroll_to_row_ = true;
      }
      sel = std::clamp(sel, 0, n - 1);
      if (tab_ != kAchievements) {
        Setting& x = *rows[size_t(sel)];
        if (Pressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft, ImGuiKey_LeftArrow))
          Change(x, -1);
        if (Pressed(ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight, ImGuiKey_RightArrow) ||
            Pressed(confirm, ImGuiKey_Enter, ImGuiKey_None, false))
          Change(x, +1);
        if (Pressed(ImGuiKey_GamepadFaceUp, ImGuiKey_Delete, ImGuiKey_None, false) && x.key != kResetKey &&
            x.value != x.default_choice) {
          x.value = x.default_choice;
          MarkDirty(x);
          if (!x.apply_on_close)
            Apply(x);
        }
      }
    }
  }

  ImGui::SetNextWindowPos({0, 0}, ImGuiCond_Always);
  ImGui::SetNextWindowSize(io.DisplaySize, ImGuiCond_Always);
  ImGui::SetNextWindowFocus();
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav |
                                 ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse;
  if (ImGui::Begin("##blur_game_menu_full", nullptr, flags)) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto button = [&](const char* id, ImVec2 a, ImVec2 b) {
      ImGui::SetCursorScreenPos(a);
      return ImGui::InvisibleButton(id, {std::max(1.0f, b.x - a.x), std::max(1.0f, b.y - a.y)}) &&
             state_ == State::kOpen;
    };
    auto glass = [&](ImVec2 a, ImVec2 b, float r) {
      dl->AddRectFilled(a, b, kGlass, r * s);
      dl->AddRect(a, b, kGlassLine, r * s, 0, 1.0f);
    };

    // ---- The top: the title, the tabs, where it was opened from ----
    {
      const char* title = Tr(T_TAB_SETTINGS);
      const float ts = 28.0f * s;
      dl->AddText(font, ts, {at(40, 0).x, at(0, 54).y - ts * 0.55f}, white, title);
      float x = at(40, 0).x + font->CalcTextSizeA(ts, FLT_MAX, 0.0f, title).x + 20.0f * s;
      const char* names[3] = {Tr(T_TAB_SETTINGS), FT(lang, F_TAB_CONTROLS), Tr(T_TAB_ACHIEVEMENTS)};
      const float ps = 14.0f * s, pad = 16.0f * s, ph = 36.0f * s;
      float total = 4.0f * s * 2.0f;
      for (int i = 0; i < 3; ++i)
        total += small->CalcTextSizeA(ps, FLT_MAX, 0.0f, names[i]).x + 2.0f * pad + (i ? 6.0f * s : 0.0f);
      const ImVec2 ca(x, at(0, 54).y - ph * 0.5f - 4.0f * s), cb(x + total, at(0, 54).y + ph * 0.5f + 4.0f * s);
      dl->AddRectFilled(ca, cb, kGlass, (cb.y - ca.y) * 0.5f);
      dl->AddRect(ca, cb, kGlassLine, (cb.y - ca.y) * 0.5f, 0, 1.0f);
      x += 4.0f * s;
      for (int i = 0; i < 3; ++i) {
        const float tw = small->CalcTextSizeA(ps, FLT_MAX, 0.0f, names[i]).x;
        const ImVec2 a(x, ca.y + 4.0f * s), b(x + tw + 2.0f * pad, cb.y - 4.0f * s);
        ImGui::PushID(100 + i);
        if (button("##tab", a, b) && tab_ != kTabs[i]) {
          tab_ = kTabs[i];
          scroll_to_row_ = true;
        }
        ImGui::PopID();
        if (tab_ == kTabs[i])
          dl->AddRectFilled(a, b, accent, (b.y - a.y) * 0.5f);
        dl->AddText(small, ps, {a.x + pad, (a.y + b.y - ps) * 0.5f}, tab_ == kTabs[i] ? accent_text : kSoft, names[i]);
        x = b.x + 6.0f * s;
      }
      const char* from = FT(lang, F_FROM_START);
      const float fs = 12.0f * s, fw = small->CalcTextSizeA(fs, FLT_MAX, 0.0f, from).x;
      dl->AddText(small, fs, {at(1240, 0).x - fw, at(0, 54).y - fs * 0.55f}, kMuted, from);
    }
    rows = view();  // the tab may have changed by a touch
    int& chosen = tab_ == kSettings ? cat_row_[cat_] : row_[tab_];

    // ---- The categories (Settings) ----
    if (tab_ == kSettings) {
      const FullText names[kFullCats] = {F_CAT_GRAPHICS, F_CAT_PERF, F_CAT_CONTROLS, F_CAT_INTERFACE};
      float y = 104.0f;
      for (int c = 0; c < kFullCats; ++c) {
        if (count[size_t(c)] == 0)
          continue;
        const ImVec2 a = at(40, y), b = at(256, y + 48);
        ImGui::PushID(200 + c);
        if (button("##cat", a, b) && cat_ != c) {
          cat_ = c;
          scroll_to_row_ = true;
        }
        ImGui::PopID();
        const bool on = cat_ == c;
        if (on) {
          dl->AddRectFilled({a.x + 4.0f * s, a.y + 4.0f * s}, {b.x + 4.0f * s, b.y + 4.0f * s}, kNavy, 6.0f * s);
          dl->AddRectFilled(a, b, white, 6.0f * s);
        } else {
          glass(a, b, 6.0f);
        }
        const float cs = 18.0f * s;
        dl->AddText(font, cs, {a.x + 16.0f * s, (a.y + b.y - cs) * 0.5f}, on ? on_white : white, FT(lang, names[c]));
        char num[8];
        std::snprintf(num, sizeof(num), "%d", count[size_t(c)]);
        const float ns = 12.0f * s, nw = small->CalcTextSizeA(ns, FLT_MAX, 0.0f, num).x;
        dl->AddText(small, ns, {b.x - 16.0f * s - nw, (a.y + b.y - ns) * 0.5f},
                    on ? Col(0x4b, 0x55, 0x63) : kLabelGrey, num);
        y += 54.0f;
      }
    }

    if (tab_ == kAchievements) {
      // ---- Board E's Achievements: the progress on the left, the cards in two columns ----
      const std::vector<AchRow>& all = AchievementRows();
      const int lang5 = lang >= 0 && lang < 5 ? lang : 0;
      auto at_text = [&](AchText id) { return kAchText[lang5][id]; };
      int got = 0, score = 0, score_all = 0;
      const AchRow* last = nullptr;
      for (const AchRow& r : all) {
        score_all += int(r.score);
        if (r.unlocked) {
          ++got;
          score += int(r.score);
          if (!last || r.unlocked > last->unlocked)
            last = &r;
        }
      }
      // The left panel.
      const ImVec2 la = at(40, 104), lb = at(340, 644);
      glass(la, lb, 6.0f);
      const float lx = la.x + 20.0f * s, lw = lb.x - la.x - 40.0f * s;
      float y = la.y + 20.0f * s;
      Spaced(dl, small, 11.0f * s, {lx, y}, kLabelGrey, at_text(A2_PROGRESS), 0.14f);
      y += 11.0f * s * 1.3f + 14.0f * s;
      {
        char n[16];
        std::snprintf(n, sizeof(n), "%d", got);
        const float bs = 48.0f * s;
        dl->AddText(font, bs, {lx, y}, white, n);
        const float nw = font->CalcTextSizeA(bs, FLT_MAX, 0.0f, n).x;
        char of[64];
        std::snprintf(of, sizeof(of), at_text(A2_OF), int(all.size()));
        const float os = 16.0f * s;
        dl->AddText(small, os, {lx + nw + 8.0f * s, y + bs * 0.78f - os}, kMuted, of);
        y += bs + 14.0f * s;
      }
      dl->AddRectFilled({lx, y}, {lx + lw, y + 8.0f * s}, Col(255, 255, 255, 0.18f), 4.0f * s);
      if (!all.empty() && got > 0)
        dl->AddRectFilled({lx, y}, {lx + lw * float(got) / float(all.size()), y + 8.0f * s}, accent, 4.0f * s);
      y += 8.0f * s + 14.0f * s;
      {
        const float gs = 13.0f * s;
        dl->AddText(small, gs, {lx, y}, kMuted, at_text(A2_GAMERSCORE));
        char g[32];
        std::snprintf(g, sizeof(g), "%d / %d G", score, score_all);
        const float gw = font->CalcTextSizeA(gs, FLT_MAX, 0.0f, g).x;
        dl->AddText(font, gs, {lx + lw - gw, y}, white, g);
        y += gs * 1.3f + 22.0f * s;
      }
      Spaced(dl, small, 11.0f * s, {lx, y}, kLabelGrey, at_text(A2_SHOW), 0.14f);
      y += 11.0f * s * 1.3f + 14.0f * s;
      const int counts[3] = {int(all.size()), got, int(all.size()) - got};
      for (int f = 0; f < 3; ++f) {
        const ImVec2 a(lx, y), b(lx + lw, y + 44.0f * s);
        ImGui::PushID(400 + f);
        if (button("##filter", a, b) && ach_filter_ != f) {
          ach_filter_ = f;
          row_[kAchievements] = 0;
          scroll_to_row_ = true;
        }
        ImGui::PopID();
        const bool on = ach_filter_ == f;
        if (on) {
          dl->AddRectFilled({a.x + 4.0f * s, a.y + 4.0f * s}, {b.x + 4.0f * s, b.y + 4.0f * s}, kNavy, 10.0f * s);
          dl->AddRectFilled(a, b, white, 10.0f * s);
        } else {
          glass(a, b, 10.0f);
        }
        const float fs = 15.0f * s;
        dl->AddText(font, fs, {a.x + 14.0f * s, (a.y + b.y - fs) * 0.5f}, on ? on_white : white,
                    at_text(f == 0 ? A2_ALL : f == 1 ? A2_UNLOCKED : A2_LOCKED));
        char c[8];
        std::snprintf(c, sizeof(c), "%d", counts[f]);
        const float cs = 12.0f * s, cw = small->CalcTextSizeA(cs, FLT_MAX, 0.0f, c).x;
        dl->AddText(small, cs, {b.x - 14.0f * s - cw, (a.y + b.y - cs) * 0.5f},
                    on ? Col(0x4b, 0x55, 0x63) : kLabelGrey, c);
        y += 50.0f * s;
      }
      {
        // The last one unlocked, in a box at the bottom.
        std::string text = std::string(at_text(A2_LAST)) + " ";
        text += last ? last->label + ", " + AchDate(last->unlocked) : at_text(A2_NONE);
        const float ts = 12.0f * s, tw = lw - 24.0f * s;
        const float th = small->CalcTextSizeA(ts, FLT_MAX, tw, text.c_str()).y;
        const ImVec2 a(lx, lb.y - 20.0f * s - th - 20.0f * s), b(lx + lw, lb.y - 20.0f * s);
        dl->AddRect(a, b, kGlassLine, 8.0f * s, 0, 1.0f);
        dl->AddText(small, ts, {a.x + 12.0f * s, a.y + 10.0f * s}, kMuted, text.c_str(), nullptr, tw);
      }

      // The cards.
      const ImVec2 ga = at(360, 104), gb = at(1240, 644);
      glass(ga, gb, 6.0f);
      std::vector<const AchRow*> shown;
      for (const AchRow& r : all)
        if (ach_filter_ == 0 || (ach_filter_ == 1) == (r.unlocked != 0))
          shown.push_back(&r);
      if (shown.empty()) {
        const char* t = all.empty() ? at_text(A2_PLAY_ONCE) : at_text(A2_NONE);
        const float ts = 15.0f * s;
        dl->AddText(small, ts, {ga.x + 24.0f * s, ga.y + 24.0f * s}, kSoft, t, nullptr, gb.x - ga.x - 48.0f * s);
      } else {
        int& pick = row_[kAchievements];
        pick = std::clamp(pick, 0, int(shown.size()) - 1);
        const int rows_shown = 6;  // (540 - 16 + 8) / 88
        const int lines = (int(shown.size()) + 1) / 2;
        int top = ach_first_line_;
        if (scroll_to_row_ || pick / 2 < top || pick / 2 >= top + rows_shown)
          top = std::clamp(pick / 2 - rows_shown / 2, 0, std::max(0, lines - rows_shown));
        ach_first_line_ = top;
        scroll_to_row_ = false;
        const float cw = (880.0f - 16.0f - 8.0f) * 0.5f;
        dl->PushClipRect(ga, gb, true);
        for (int i = top * 2; i < std::min(int(shown.size()), (top + rows_shown) * 2); ++i) {
          const AchRow& r = *shown[size_t(i)];
          const bool on = i == pick, have = r.unlocked != 0;
          const float cx = 368.0f + float(i % 2) * (cw + 8.0f), cy = 112.0f + float(i / 2 - top) * 88.0f;
          const ImVec2 a = at(cx, cy), b = at(cx + cw, cy + 80.0f);
          ImGui::PushID(500 + i);
          if (button("##card", a, b))
            pick = i;
          ImGui::PopID();
          if (on)
            dl->AddRectFilled(a, b, white, 10.0f * s);
          else if (have)
            dl->AddRectFilled(a, b, Col(255, 255, 255, 0.06f), 10.0f * s);
          if (!on)
            dl->AddRect(a, b, Col(255, 255, 255, have ? 0.14f : 0.10f), 10.0f * s, 0, 1.0f);
          // The icon: a trophy on the accent when unlocked, a lock when not (the board's).
          const ImVec2 ia(a.x + 10.0f * s, a.y + 10.0f * s), ib(ia.x + 60.0f * s, ia.y + 60.0f * s);
          dl->AddRectFilled(ia, ib, have ? accent : Col(255, 255, 255, 0.08f), 8.0f * s);
          const ImU32 ic = have ? accent_text : on ? Col(0x4b, 0x55, 0x63) : Col(0x8f, 0x9a, 0xb0);
          const ImVec2 c((ia.x + ib.x) * 0.5f, (ia.y + ib.y) * 0.5f);
          const float u = 2.1f * s, lt = 1.8f * s;
          if (have) {  // cup, handles, stem, base
            dl->AddBezierCubic({c.x - 4 * u, c.y - 8 * u}, {c.x - 4 * u, c.y + 2 * u}, {c.x + 4 * u, c.y + 2 * u},
                               {c.x + 4 * u, c.y - 8 * u}, ic, lt);
            dl->AddLine({c.x - 4 * u, c.y - 8 * u}, {c.x + 4 * u, c.y - 8 * u}, ic, lt);
            dl->AddBezierQuadratic({c.x - 4 * u, c.y - 6 * u}, {c.x - 8 * u, c.y - 6 * u}, {c.x - 4 * u, c.y - 2 * u},
                                   ic, lt);
            dl->AddBezierQuadratic({c.x + 4 * u, c.y - 6 * u}, {c.x + 8 * u, c.y - 6 * u}, {c.x + 4 * u, c.y - 2 * u},
                                   ic, lt);
            dl->AddLine({c.x, c.y + 1 * u}, {c.x, c.y + 5 * u}, ic, lt);
            dl->AddLine({c.x - 3.5f * u, c.y + 8 * u}, {c.x + 3.5f * u, c.y + 8 * u}, ic, lt);
          } else {  // body and shackle
            dl->AddRect({c.x - 7 * u, c.y - 1 * u}, {c.x + 7 * u, c.y + 8 * u}, ic, 2 * u, 0, lt);
            dl->PathArcTo({c.x, c.y - 4 * u}, 4 * u, 3.14159265f, 6.2831853f);
            dl->PathStroke(ic, 0, lt);
            dl->AddLine({c.x - 4 * u, c.y - 4 * u}, {c.x - 4 * u, c.y - 1 * u}, ic, lt);
            dl->AddLine({c.x + 4 * u, c.y - 4 * u}, {c.x + 4 * u, c.y - 1 * u}, ic, lt);
          }
          // The score chip, top right.
          char sc[16];
          std::snprintf(sc, sizeof(sc), "%u G", r.score);
          const float ss = 13.0f * s, sw = font->CalcTextSizeA(ss, FLT_MAX, 0.0f, sc).x;
          const ImVec2 sa(b.x - 14.0f * s - sw - 16.0f * s, a.y + 12.0f * s), sb(b.x - 14.0f * s, a.y + 12.0f * s + ss + 6.0f * s);
          if (have)
            dl->AddRectFilled(sa, sb, accent, 6.0f * s);
          else
            dl->AddRect(sa, sb, Col(255, 255, 255, 0.25f), 6.0f * s, 0, 1.0f);
          dl->AddText(font, ss, {sa.x + 8.0f * s, sa.y + 3.0f * s},
                      have ? accent_text : on ? Col(0x4b, 0x55, 0x63) : kMuted, sc);
          // The name, its description, when.
          const float tx = ib.x + 12.0f * s, tw = sa.x - 8.0f * s - tx;
          const ImU32 fg = on ? kInk : have ? white : kMuted;
          auto clip_text = [&](ImFont* f, float size, float ty, ImU32 col, const std::string& text) {
            dl->PushClipRect({tx, a.y}, {tx + tw, b.y}, true);
            dl->AddText(f, size, {tx, ty}, col, text.c_str());
            dl->PopClipRect();
          };
          clip_text(font, 15.0f * s, a.y + 13.0f * s, fg, r.label);
          clip_text(small, 12.0f * s, a.y + 34.0f * s, on ? Col(0x37, 0x41, 0x51) : kMuted,
                    have ? r.description : r.locked_description);
          char when[96];
          if (have)
            std::snprintf(when, sizeof(when), at_text(A2_UNLOCKED_ON), AchDate(r.unlocked).c_str());
          else
            std::snprintf(when, sizeof(when), "%s", at_text(A2_LOCKED_ONE));
          clip_text(font, 11.0f * s, a.y + 54.0f * s,
                    on ? (have ? on_white : Col(0x4b, 0x55, 0x63)) : have ? white : Col(0x8f, 0x9a, 0xb0), when);
        }
        dl->PopClipRect();
      }
    } else if (!rows.empty()) {
      chosen = std::clamp(chosen, 0, int(rows.size()) - 1);
      const bool controls = tab_ == kP1;
      const bool by_position = rex::cvar::GetFlagByName("input_xbox_layout") == "true";
      // The text of choice v (-1: the file's own value); a control's first choice names the Switch button.
      auto value_of = [&](const Setting& x, size_t i, int v) -> std::string {
        if (x.key == kResetKey)
          return x.choices[0].label;
        if (v < 0)
          return x.custom;
        if (controls && v == 0) {
          const XboxButton& xb = kXboxButtons[i < std::size(kXboxButtons) ? i : 0];
          return TrS(C_DEFAULT_OF, ButtonName(by_position ? xb.by_position : xb.by_letter).c_str());
        }
        return x.choices[size_t(v)].label;
      };
      // ---- The rows ----
      const float left = controls ? 40.0f : 276.0f, right = 860.0f;
      const ImVec2 pa = at(left, 104), pb = at(right, 644);
      glass(pa, pb, 6.0f);
      const float row_h = 42.0f, gap = 2.0f;
      // tasm-nx (2026-12-14): Graphics and Performance start with the Handheld | Docked bar.
      const bool prof_bar = tab_ == kSettings && cat_ <= 1;
      const float top0 = prof_bar ? 160.0f : 112.0f;
      if (prof_bar) {
        const int k = ProfileBar(dl, font, small, at(left + 8, 112), at(right - 8, 152), s, prof_docked_,
                                 renut::gpu::ConsoleDocked(), accent, accent_text, lang, state_ == State::kOpen);
        if (k >= 0 && (k == 1) != prof_docked_)
          SetProfile(k == 1);
      }
      const int visible = int((644.0f - 8.0f - top0 + gap) / (row_h + gap));
      int first = scroll_first_;
      if (scroll_to_row_ || chosen < first || chosen >= first + visible)
        first = std::clamp(chosen - visible / 2, 0, std::max(0, int(rows.size()) - visible));
      scroll_first_ = first;
      scroll_to_row_ = false;
      dl->PushClipRect(pa, pb, true);
      for (int i = first; i < std::min(int(rows.size()), first + visible); ++i) {
        Setting& x = *rows[size_t(i)];
        const float y = top0 + float(i - first) * (row_h + gap);
        const ImVec2 a = at(left + 8, y), b = at(right - 8, y + row_h);
        const bool on = i == chosen;
        const float arrow = 32.0f * s, vw = 148.0f * s;
        const ImVec2 next_a(b.x - 6.0f * s - arrow, a.y), prev_a(next_a.x - vw - arrow, a.y);
        ImGui::PushID(300 + i);
        if (button("##prev", prev_a, {prev_a.x + arrow, b.y})) {
          chosen = i;
          if (x.key != kResetKey)
            Change(x, -1);
        } else if (button("##next", {prev_a.x + arrow, a.y}, b)) {
          chosen = i;
          Change(x, +1);
        } else if (button("##row", a, {prev_a.x, b.y})) {
          if (on)
            Change(x, +1);
          chosen = i;
        }
        ImGui::PopID();
        if (on)
          dl->AddRectFilled(a, b, white, 8.0f * s);
        const float ls = 15.0f * s;
        const ImU32 fg = on ? kInk : white;
        float lx = a.x + 12.0f * s;
        dl->AddText(font, ls, {lx, (a.y + b.y - ls) * 0.5f}, fg, x.label.c_str());
        lx += font->CalcTextSizeA(ls, FLT_MAX, 0.0f, x.label.c_str()).x + 8.0f * s;
        auto chip = [&](const char* t) {
          const float cs = 10.0f * s, cw = small->CalcTextSizeA(cs, FLT_MAX, 0.0f, t).x + 0.08f * cs * 10.0f;
          const ImVec2 ca(lx, (a.y + b.y) * 0.5f - 9.0f * s), cb(lx + cw + 12.0f * s, (a.y + b.y) * 0.5f + 9.0f * s);
          if (cb.x < prev_a.x - 4.0f * s) {
            dl->AddRect(ca, cb, on ? on_white : accent, 4.0f * s, 0, 1.0f);
            Spaced(dl, small, cs, {ca.x + 6.0f * s, (ca.y + cb.y - cs) * 0.5f}, on ? on_white : white, t, 0.08f);
          }
          lx = cb.x + 6.0f * s;
        };
        if (x.restart)
          chip(FT(lang, F_CHIP_RESTART));
        if (x.key == "tasm_render_rework")
          chip(FT(lang, F_CHIP_EXP));
        // The value between its arrows.
        const std::string value = value_of(x, size_t(i), x.value);
        const bool changed = x.key != kResetKey && x.value != x.default_choice;
        const float vs = 14.0f * s;
        const float vtw = small->CalcTextSizeA(vs, FLT_MAX, 0.0f, value.c_str()).x;
        dl->AddText(small, vs, {prev_a.x + arrow + (vw - vtw) * 0.5f, (a.y + b.y - vs) * 0.5f},
                    on ? on_white : changed ? Col(0xff, 0xd3, 0x7a) : kSoft, value.c_str());
        if (x.key != kResetKey) {
          const ImU32 ac = on ? on_white : Col(255, 255, 255, 0.6f);
          const float cy = (a.y + b.y) * 0.5f, th = 5.0f * s;
          const float lx2 = prev_a.x + arrow * 0.5f - th * 0.6f, rx2 = next_a.x + arrow * 0.5f + th * 0.6f;
          dl->AddTriangleFilled({lx2, cy}, {lx2 + th * 1.3f, cy - th}, {lx2 + th * 1.3f, cy + th}, ac);
          dl->AddTriangleFilled({rx2, cy}, {rx2 - th * 1.3f, cy - th}, {rx2 - th * 1.3f, cy + th}, ac);
        }
      }
      dl->PopClipRect();

      // ---- The help of the chosen row ----
      const Setting& x = *rows[size_t(chosen)];
      const ImVec2 ha = at(880, 104), hb = at(1240, 644);
      glass(ha, hb, 6.0f);
      const float hx = ha.x + 20.0f * s, hw = hb.x - ha.x - 40.0f * s;
      float y = ha.y + 20.0f * s;
      std::string cat = controls ? FT(lang, F_TAB_CONTROLS)
                                 : FT(lang, cat_ == 0   ? F_CAT_GRAPHICS
                                            : cat_ == 1 ? F_CAT_PERF
                                            : cat_ == 2 ? F_CAT_CONTROLS
                                                        : F_CAT_INTERFACE);
      for (char& c : cat)
        if (c >= 'a' && c <= 'z')
          c = char(c - 'a' + 'A');
      Spaced(dl, small, 11.0f * s, {hx, y}, kLabelGrey, cat.c_str(), 0.14f);
      y += 11.0f * s * 1.3f + 14.0f * s;
      const float ts = 22.0f * s;
      dl->AddText(font, ts, {hx, y}, white, x.label.c_str(), nullptr, hw);
      y += font->CalcTextSizeA(ts, FLT_MAX, hw, x.label.c_str()).y + 14.0f * s;
      if (x.per_mode) {  // tasm-nx (2026-12-14): which profile this value is for
        const char* pt = FT(lang, prof_docked_ ? F_PROF_DK : F_PROF_HH);
        const float ps = 13.0f * s;
        dl->AddText(font, ps, {hx, y}, accent == white ? kMuted : Col(0xff, 0xd3, 0x7a), pt, nullptr, hw);
        y += font->CalcTextSizeA(ps, FLT_MAX, hw, pt).y + 10.0f * s;
      }
      if (!x.help.empty()) {
        const float bs = 14.0f * s;
        dl->AddText(small, bs, {hx, y}, kSoft, x.help.c_str(), nullptr, hw);
        y += small->CalcTextSizeA(bs, FLT_MAX, hw, x.help.c_str()).y + 14.0f * s;
      }
      if (x.key != kResetKey && x.default_choice >= 0 && size_t(x.default_choice) < x.choices.size()) {
        const float ds = 13.0f * s;
        auto pair = [&](FullText name, const std::string& v) {
          const char* n = FT(lang, name);
          dl->AddText(small, ds, {hx, y}, kMuted, n);
          const float nw = small->CalcTextSizeA(ds, FLT_MAX, 0.0f, n).x + ds * 0.3f;
          dl->AddText(font, ds, {hx + nw, y}, white, v.c_str(), nullptr, hw - nw);
          y += font->CalcTextSizeA(ds, FLT_MAX, hw - nw, v.c_str()).y + 6.0f * s;
        };
        pair(F_DEFAULT, value_of(x, size_t(chosen), x.default_choice));
        pair(F_TAKES, FT(lang, x.restart ? F_RESTART : x.apply_on_close ? F_ON_CLOSE : F_NOW));
      }
    }

    // ---- The bottom: the buttons, the build ----
    {
      const float cy = at(0, 676).y, gs = 12.0f * s, ls = 13.0f * s;
      float x = at(40, 0).x;
      auto key = [&](std::initializer_list<const char*> glyphs, const char* label) {
        for (const char* g : glyphs) {
          const float gw = std::max(24.0f * s, small->CalcTextSizeA(gs, FLT_MAX, 0.0f, g).x + 12.0f * s);
          dl->AddRectFilled({x, cy - 12.0f * s}, {x + gw, cy + 12.0f * s}, white, 12.0f * s);
          const ImVec2 gz = font->CalcTextSizeA(gs, FLT_MAX, 0.0f, g);
          dl->AddText(font, gs, {x + (gw - gz.x) * 0.5f, cy - gz.y * 0.5f}, kInk, g);
          x += gw + 4.0f * s;
        }
        x += 4.0f * s;
        dl->AddText(small, ls, {x, cy - ls * 0.55f}, kSoft, label);
        x += small->CalcTextSizeA(ls, FLT_MAX, 0.0f, label).x + 22.0f * s;
      };
      if (tab_ != kAchievements)
        key({swap ? "A" : "B"}, FT(lang, F_CHANGE));
      key({swap ? "B" : "A"}, FT(lang, F_BACK));
      if (tab_ == kSettings)
        key({"L", "R"}, FT(lang, F_CATEGORY));
      if (tab_ == kAchievements)
        key({"L", "R"}, kAchText[lang >= 0 && lang < 5 ? lang : 0][A2_FILTER]);
      key({"ZL", "ZR"}, FT(lang, F_TAB));
      if (tab_ == kSettings)
        key({"Y"}, FT(lang, F_PROFILE));
      if (tab_ != kAchievements)
        key({"X"}, FT(lang, F_DEFAULT_KEY));
      const char* build = RexAppBuildShort();
      const float bw = small->CalcTextSizeA(gs, FLT_MAX, 0.0f, build).x;
      dl->AddText(small, gs, {at(1240, 0).x - bw, cy - gs * 0.55f}, kMuted, build);
    }
  }
  ImGui::End();
  ImGui::PopStyleVar(3);
}

// tasm-nx (2026-12-14): board E's in-game panel. The game stays in view: a light dim, stronger to the right, and a
// 460-wide navy panel on the right (board coordinates, 1280x720, scaled by the height). Three tabs (L/R): Settings in
// its categories, Achievements in a short list, Controls (player 1: the game is one player). A changes, B resumes,
// X puts the row back to its default, + closes.
void GameMenuDialog::DrawPanel(ImGuiIO& io) {
  const MenuLook look = GetMenuLook(io);
  const int lang = look.language;
  ImFont* font = look.font ? look.font : ImGui::GetFont();
  ImFont* small = look.text_font ? look.text_font : font;
  ImFont* title_font = look.title_font ? look.title_font : font;
  const float w = io.DisplaySize.x, h = io.DisplaySize.y, s = h / 720.0f;
  const ImU32 accent = U32(look.accent), white = IM_COL32_WHITE;
  const bool light = look.accent.x * 0.3f + look.accent.y * 0.59f + look.accent.z * 0.11f > 0.6f;
  const bool red = look.accent.x > 0.7f && look.accent.y < 0.2f && look.accent.z < 0.3f;
  const ImU32 ink = light ? kNavy : white;  // on the accent
  const ImU32 accent_text = look.accent.x > 0.95f && look.accent.y > 0.95f && look.accent.z > 0.95f ? kMuted
                            : red ? Col(0xff, 0x6b, 0x81)
                                  : accent;
  const bool swap = io.ConfigNavSwapGamepadButtons;
  const ImGuiKey confirm = swap ? ImGuiKey_GamepadFaceRight : ImGuiKey_GamepadFaceDown;
  const ImGuiKey cancel = swap ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight;
  static const int kTabs[3] = {kSettings, kAchievements, kP1};
  int tab_index = tab_ == kAchievements ? 1 : tab_ == kSettings ? 0 : 2;
  tab_ = kTabs[tab_index];

  // The list: the settings under their categories' heads, or player 1's buttons.
  struct Entry {
    int head = -1;  // a category's head, or
    Setting* row = nullptr;
    size_t index = 0;  // the row's place in its own list (a control's default names its button)
  };
  auto entries_of = [&]() {
    std::vector<Entry> v;
    if (tab_ == kSettings) {
      for (int c = 0; c < kFullCats; ++c) {
        bool any = false;
        for (size_t i = 0; i < settings_.size(); ++i) {
          if (CategoryOf(settings_[i].key) != c)
            continue;
          if (!any)
            v.push_back({c, nullptr, 0});
          any = true;
          v.push_back({-1, &settings_[i], i});
        }
      }
    } else if (tab_ == kP1) {
      for (size_t i = 0; i < controls_[0].size(); ++i)
        v.push_back({-1, &controls_[0][i], i});
    }
    return v;
  };
  std::vector<Entry> entries = entries_of();
  std::vector<int> items;  // the entries that are rows
  for (int i = 0; i < int(entries.size()); ++i)
    if (entries[size_t(i)].row)
      items.push_back(i);
  const std::vector<AchRow>& achs = AchievementRows();
  int& sel = row_[tab_];

  // ---- Input ----
  if (state_ == State::kOpen) {
    if (Pressed(ImGuiKey_GamepadStart, ImGuiKey_Escape, ImGuiKey_None, false) ||
        Pressed(cancel, ImGuiKey_Backspace, ImGuiKey_None, false)) {
      BeginClose();
      return;
    }
    int step = Pressed(ImGuiKey_GamepadL1, ImGuiKey_PageUp, ImGuiKey_None, false)   ? 2
               : Pressed(ImGuiKey_GamepadR1, ImGuiKey_PageDown, ImGuiKey_None, false) ? 1
                                                                                       : 0;
    if (!step && tab_ == kSettings && Pressed(ImGuiKey_GamepadFaceLeft, ImGuiKey_P, ImGuiKey_None, false))
      SetProfile(!prof_docked_);  // tasm-nx (2026-12-14): Y, the other mode's profile
    if (step) {
      tab_index = (tab_index + step) % 3;
      tab_ = kTabs[tab_index];
      panel_first_ = 0;
      scroll_to_row_ = true;
      entries = entries_of();
      items.clear();
      for (int i = 0; i < int(entries.size()); ++i)
        if (entries[size_t(i)].row)
          items.push_back(i);
    } else {
      const int n = tab_ == kAchievements ? int(achs.size()) : int(items.size());
      int& pick = row_[tab_];
      if (n > 0) {
        if (Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp, ImGuiKey_UpArrow))
          pick = (pick + n - 1) % n;
        if (Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown, ImGuiKey_DownArrow))
          pick = (pick + 1) % n;
        pick = std::clamp(pick, 0, n - 1);
        if (tab_ != kAchievements) {
          Setting& x = *entries[size_t(items[size_t(pick)])].row;
          if (Pressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft, ImGuiKey_LeftArrow) && x.key != kResetKey)
            Change(x, -1);
          if (Pressed(ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight, ImGuiKey_RightArrow) ||
              Pressed(confirm, ImGuiKey_Enter, ImGuiKey_None, false))
            Change(x, +1);
          if (Pressed(ImGuiKey_GamepadFaceUp, ImGuiKey_Delete, ImGuiKey_None, false) && x.key != kResetKey &&
              x.value != x.default_choice) {
            x.value = x.default_choice;
            MarkDirty(x);
            if (!x.apply_on_close)
              Apply(x);
          }
        }
      }
    }
  }
  const int n_rows = tab_ == kAchievements ? int(achs.size()) : int(items.size());
  if (n_rows > 0)
    sel = std::clamp(sel, 0, n_rows - 1);

  ImGui::SetNextWindowPos({0, 0}, ImGuiCond_Always);
  ImGui::SetNextWindowSize(io.DisplaySize, ImGuiCond_Always);
  ImGui::SetNextWindowFocus();
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav |
                                 ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse;
  if (ImGui::Begin("##blur_game_menu_panel", nullptr, flags)) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto button = [&](const char* id, ImVec2 a, ImVec2 b) {
      ImGui::SetCursorScreenPos(a);
      return ImGui::InvisibleButton(id, {std::max(1.0f, b.x - a.x), std::max(1.0f, b.y - a.y)}) &&
             state_ == State::kOpen;
    };
    // The game behind: a light dim, stronger towards the panel.
    dl->AddRectFilled({0, 0}, {w, h}, Col(6, 12, 30, 0.15f));
    dl->AddRectFilledMultiColor({w * 0.4f, 0}, {w, h}, Col(6, 12, 30, 0.0f), Col(6, 12, 30, 0.25f),
                                Col(6, 12, 30, 0.25f), Col(6, 12, 30, 0.0f));

    const float px = w - 24.0f * s - 460.0f * s, py = 24.0f * s;
    auto at = [&](float x, float y) { return ImVec2(px + x * s, py + y * s); };
    const ImVec2 pa = at(0, 0), pb = at(460, 672);
    dl->AddRectFilled({pa.x - 8.0f * s, pa.y + 8.0f * s}, {pb.x - 8.0f * s, pb.y + 8.0f * s}, Col(0, 0, 0, 0.35f), 6.0f * s);
    dl->AddRectFilled(pa, pb, Col(13, 27, 61, 0.88f), 6.0f * s);
    dl->PushClipRect(pa, pb, true);

    // ---- The head: the slanted band, PORT MENU, the FPS and mode chips ----
    {
      auto band = [&](float dx, ImU32 c) {
        dl->AddQuadFilled(at(-20.6f + dx, 0), at(279.4f + dx, 0), at(260.6f + dx, 58), at(-39.4f + dx, 58), c);
      };
      band(11.0f, kNavy);
      band(6.0f, white);
      band(0.0f, accent);
      const float ts = 20.0f * s;
      dl->AddText(title_font, ts, {at(20, 0).x, at(0, 29).y - ts * 0.6f}, ink, "PORT MENU");
      const float fps = RenutShownFps();
      char fv[16];
      std::snprintf(fv, sizeof(fv), "%.1f", double(fps));
      const bool docked = renut::gpu::ConsoleDocked();
      const unsigned hw = renut::gpu::InternalHeightsWord();
      const unsigned height = docked ? (hw >> 16) : (hw & 0xffffu);
      char rv[16];
      if (height)
        std::snprintf(rv, sizeof(rv), "%up", height);
      else
        std::snprintf(rv, sizeof(rv), "-");
      struct Chip {
        const char* k;
        const char* v;
        ImU32 c;
      } chips[2] = {{"FPS", fv,
                     fps >= 29.5f ? Col(0x7e, 0xe2, 0xa0) : fps >= 26.0f ? Col(0xff, 0xd2, 0x3f) : Col(0xff, 0x8a, 0x8a)},
                    {docked ? "DOCKED" : "HANDHELD", rv, white}};
      float x = at(446, 0).x;
      for (int i = 1; i >= 0; --i) {
        const float ks = 9.0f * s, vs = 13.0f * s;
        const float kw = small->CalcTextSizeA(ks, FLT_MAX, 0.0f, chips[i].k).x + 0.14f * ks * float(std::strlen(chips[i].k));
        const float vw = font->CalcTextSizeA(vs, FLT_MAX, 0.0f, chips[i].v).x;
        const float cw = std::max(kw, vw) + 16.0f * s;
        const ImVec2 a(x - cw, at(0, 13).y), b(x, at(0, 45).y);
        dl->AddRectFilled(a, b, Col(0, 0, 0, 0.30f), 4.0f * s);
        Spaced(dl, small, ks, {b.x - 8.0f * s - kw, a.y + 3.0f * s}, kMuted, chips[i].k, 0.14f);
        dl->AddText(font, vs, {b.x - 8.0f * s - vw, b.y - 3.0f * s - vs * 1.15f}, chips[i].c, chips[i].v);
        x = a.x - 6.0f * s;
      }
    }

    // ---- The tabs: L, three, R ----
    {
      const float gy = at(0, 87).y;
      auto lr = [&](float x, const char* g) {
        const ImVec2 a(x, gy - 10.0f * s), b(x + 24.0f * s, gy + 10.0f * s);
        dl->AddRect(a, b, kMuted, 4.0f * s, 0, 1.5f * s);
        const float gs = 11.0f * s;
        const ImVec2 gz = font->CalcTextSizeA(gs, FLT_MAX, 0.0f, g);
        dl->AddText(font, gs, {(a.x + b.x - gz.x) * 0.5f, gy - gz.y * 0.5f}, kMuted, g);
      };
      lr(at(14, 0).x, "L");
      lr(at(422, 0).x, "R");
      const char* names[3] = {Tr(T_TAB_SETTINGS), Tr(T_TAB_ACHIEVEMENTS), FT(lang, F_TAB_CONTROLS)};
      const float x0 = 46.0f, x1 = 414.0f, gap = 8.0f, tw = (x1 - x0 - 2.0f * gap) / 3.0f;
      for (int i = 0; i < 3; ++i) {
        const ImVec2 a = at(x0 + float(i) * (tw + gap), 70), b = at(x0 + float(i) * (tw + gap) + tw, 104);
        ImGui::PushID(700 + i);
        if (button("##tab", a, b) && tab_index != i) {
          tab_index = i;
          tab_ = kTabs[i];
          panel_first_ = 0;
          scroll_to_row_ = true;
        }
        ImGui::PopID();
        const bool on = tab_index == i;
        if (on) {
          dl->AddRectFilled({a.x + 3.0f * s, a.y + 3.0f * s}, {b.x + 3.0f * s, b.y + 3.0f * s}, kNavy, 4.0f * s);
          dl->AddRectFilled(a, b, white, 4.0f * s);
        } else {
          dl->AddRectFilled(a, b, Col(255, 255, 255, 0.07f), 4.0f * s);
        }
        const float fs = 14.0f * s;
        const ImVec2 tz = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, names[i]);
        dl->PushClipRect(a, b, true);
        dl->AddText(font, fs, {std::max(a.x + 4.0f * s, (a.x + b.x - tz.x) * 0.5f), (a.y + b.y - tz.y) * 0.5f},
                    on ? kNavy : kSoft, names[i]);
        dl->PopClipRect();
      }
    }
    if (tab_ != kAchievements && tab_ != kSettings && tab_ != kP1)
      tab_ = kSettings;
    entries = entries_of();
    items.clear();
    for (int i = 0; i < int(entries.size()); ++i)
      if (entries[size_t(i)].row)
        items.push_back(i);
    int& pick = row_[tab_];

    float list_top = 114.0f;
    const float list_bottom = tab_ == kAchievements ? 620.0f : 568.0f;
    if (tab_ == kSettings) {  // the Handheld | Docked bar under the tabs
      const int k = ProfileBar(dl, font, small, at(14, 112), at(446, 144), s, prof_docked_, renut::gpu::ConsoleDocked(),
                               accent, ink, lang, state_ == State::kOpen);
      if (k >= 0 && (k == 1) != prof_docked_)
        SetProfile(k == 1);
      list_top = 152.0f;
    }
    if (tab_ == kAchievements) {
      // ---- Achievements: the count, the bar, the gamerscore, a short list ----
      const int lang5 = lang >= 0 && lang < 5 ? lang : 0;
      int got = 0, score = 0, score_all = 0;
      for (const AchRow& r : achs) {
        score_all += int(r.score);
        if (r.unlocked) {
          ++got;
          score += int(r.score);
        }
      }
      float y = list_top + 4.0f;
      {
        char n[16], of[16];
        std::snprintf(n, sizeof(n), "%d", got);
        std::snprintf(of, sizeof(of), " / %d", int(achs.size()));
        const float bs = 30.0f * s, os = 15.0f * s;
        const ImVec2 p = at(14, y);
        dl->AddText(font, bs, p, white, n);
        const float nw = font->CalcTextSizeA(bs, FLT_MAX, 0.0f, n).x;
        dl->AddText(font, os, {p.x + nw, p.y + bs * 0.95f - os * 1.1f}, kMuted, of);
        const float ow = font->CalcTextSizeA(os, FLT_MAX, 0.0f, of).x;
        const float bx = p.x + nw + ow + 12.0f * s, bw = at(446, 0).x - bx;
        const float by = p.y + 8.0f * s;
        dl->AddRectFilled({bx, by}, {bx + bw, by + 8.0f * s}, Col(255, 255, 255, 0.15f), 4.0f * s);
        if (!achs.empty() && got > 0)
          dl->AddRectFilled({bx, by}, {bx + bw * float(got) / float(achs.size()), by + 8.0f * s},
                            light ? kMuted : accent, 4.0f * s);
        char g[64];
        std::snprintf(g, sizeof(g), "%s %d / %d", kAchText[lang5][A2_GAMERSCORE], score, score_all);
        dl->AddText(small, 11.0f * s, {bx, by + 13.0f * s}, kMuted, g);
        y += 44.0f;
      }
      if (achs.empty()) {
        dl->AddText(small, 13.0f * s, at(14, y + 8), kSoft, kAchText[lang5][A2_PLAY_ONCE], nullptr, 432.0f * s);
      } else {
        const float row_h = 44.0f, gap = 8.0f;
        const int visible = std::max(1, int((list_bottom - y + gap) / (row_h + gap)));
        int first = panel_first_;
        if (pick < first)
          first = pick;
        if (pick >= first + visible)
          first = pick - visible + 1;
        first = std::clamp(first, 0, std::max(0, int(achs.size()) - visible));
        panel_first_ = first;
        scroll_to_row_ = false;
        for (int i = first; i < std::min(int(achs.size()), first + visible); ++i) {
          const AchRow& r = achs[size_t(i)];
          const bool on = i == pick, have = r.unlocked != 0;
          const ImVec2 a = at(14, y), b = at(446, y + row_h);
          ImGui::PushID(800 + i);
          if (button("##ach", a, b))
            pick = i;
          ImGui::PopID();
          if (on) {
            dl->AddRectFilled({a.x + 3.0f * s, a.y + 3.0f * s}, {b.x + 3.0f * s, b.y + 3.0f * s}, kNavy, 4.0f * s);
            dl->AddRectFilled(a, b, white, 4.0f * s);
          } else {
            dl->AddRectFilled(a, b, Col(255, 255, 255, 0.05f), 4.0f * s);
          }
          // The icon: a star on the accent when unlocked, a lock when not.
          const ImVec2 ia(a.x + 8.0f * s, a.y + 7.0f * s), ib(ia.x + 30.0f * s, ia.y + 30.0f * s);
          dl->AddRectFilled(ia, ib, have ? accent : on ? Col(0x0d, 0x1b, 0x3d, 0.10f) : Col(255, 255, 255, 0.10f), 4.0f * s);
          const ImVec2 c((ia.x + ib.x) * 0.5f, (ia.y + ib.y) * 0.5f);
          const ImU32 ic = have ? ink : on ? Col(0x4b, 0x55, 0x63) : kMuted;
          if (have) {
            ImVec2 star[10];
            for (int k = 0; k < 10; ++k) {
              const float ang = -1.5707963f + float(k) * 0.62831853f, rad = (k % 2 ? 3.4f : 8.0f) * s;
              star[k] = {c.x + std::cos(ang) * rad, c.y + std::sin(ang) * rad};
            }
            dl->AddConcavePolyFilled(star, 10, ic);
          } else {
            const float u = 1.0f * s, lt = 1.5f * s;
            dl->AddRect({c.x - 6 * u, c.y - 1 * u}, {c.x + 6 * u, c.y + 7 * u}, ic, 1.5f * u, 0, lt);
            dl->PathArcTo({c.x, c.y - 4 * u}, 3.5f * u, 3.14159265f, 6.2831853f);
            dl->PathStroke(ic, 0, lt);
            dl->AddLine({c.x - 3.5f * u, c.y - 4 * u}, {c.x - 3.5f * u, c.y - 1 * u}, ic, lt);
            dl->AddLine({c.x + 3.5f * u, c.y - 4 * u}, {c.x + 3.5f * u, c.y - 1 * u}, ic, lt);
          }
          char sc[16];
          std::snprintf(sc, sizeof(sc), "%uG", r.score);
          const float ss = 12.0f * s, sw = font->CalcTextSizeA(ss, FLT_MAX, 0.0f, sc).x;
          dl->AddText(font, ss, {b.x - 10.0f * s - sw, (a.y + b.y - ss) * 0.5f},
                      on ? (have ? kNavy : Col(0x4b, 0x55, 0x63)) : have ? accent_text : Col(0x87, 0x96, 0xb4), sc);
          const float tx = ib.x + 10.0f * s, tmax = b.x - 18.0f * s - sw;
          dl->PushClipRect({tx, a.y}, {tmax, b.y}, true);
          const ImU32 name_c = on ? kNavy : have ? white : Col(255, 255, 255, 0.55f);
          dl->AddText(font, 13.0f * s, {tx, a.y + 6.0f * s}, name_c, r.label.c_str());
          char when[96];
          if (have)
            std::snprintf(when, sizeof(when), kAchText[lang5][A2_UNLOCKED_ON], AchDate(r.unlocked).c_str());
          else
            std::snprintf(when, sizeof(when), "%s", kAchText[lang5][A2_LOCKED_ONE]);
          dl->AddText(small, 11.0f * s, {tx, a.y + 25.0f * s}, on ? Col(0x37, 0x41, 0x51) : kMuted, when);
          dl->PopClipRect();
          y += row_h + gap;
        }
      }
    } else if (!items.empty()) {
      // ---- Settings or Controls: the heads and rows, the chosen one's help below ----
      pick = std::clamp(pick, 0, int(items.size()) - 1);
      const int chosen_entry = items[size_t(pick)];
      const float row_h = 30.0f, head_h = 22.0f, gap = 3.0f;
      auto height_of = [&](int e) { return (entries[size_t(e)].row ? row_h : head_h) + gap; };
      int first = std::clamp(panel_first_, 0, int(entries.size()) - 1);
      if (chosen_entry < first)
        first = chosen_entry;
      if (first > 0 && first == chosen_entry && !entries[size_t(first - 1)].row)
        first -= 1;  // the head above it too
      for (;;) {
        float used = 0.0f;
        for (int e = first; e <= chosen_entry; ++e)
          used += height_of(e);
        if (used <= list_bottom - list_top + gap || first >= chosen_entry)
          break;
        ++first;
      }
      panel_first_ = first;
      scroll_to_row_ = false;
      const bool by_position = rex::cvar::GetFlagByName("input_xbox_layout") == "true";
      auto value_of = [&](const Entry& en, int v) -> std::string {
        const Setting& x = *en.row;
        if (x.key == kResetKey)
          return x.choices[0].label;
        if (v < 0)
          return x.custom;
        if (tab_ == kP1 && v == 0) {
          const XboxButton& xb = kXboxButtons[en.index < std::size(kXboxButtons) ? en.index : 0];
          return TrS(C_DEFAULT_OF, ButtonName(by_position ? xb.by_position : xb.by_letter).c_str());
        }
        return x.choices[size_t(v)].label;
      };
      const FullText cats[kFullCats] = {F_CAT_GRAPHICS, F_CAT_PERF, F_CAT_CONTROLS, F_CAT_INTERFACE};
      dl->PushClipRect(at(0, list_top), at(460, list_bottom), true);
      float y = list_top;
      for (int e = first; e < int(entries.size()) && y < list_bottom; ++e) {
        const Entry& en = entries[size_t(e)];
        if (!en.row) {
          std::string head = FT(lang, cats[en.head]);
          for (char& c : head)
            if (c >= 'a' && c <= 'z')
              c = char(c - 'a' + 'A');
          Spaced(dl, font, 10.0f * s, at(18, y + 8), accent_text, head.c_str(), 0.2f);
          y += head_h + gap;
          continue;
        }
        Setting& x = *en.row;
        const int item = int(std::find(items.begin(), items.end(), e) - items.begin());
        const bool on = e == chosen_entry;
        const ImVec2 a = at(14, y), b = at(446, y + row_h);
        const float arrow = 24.0f * s, vw = 118.0f * s;
        const ImVec2 next_a(b.x - 3.0f * s - arrow, a.y + 3.0f * s), prev_a(next_a.x - vw - 6.0f * s - arrow, a.y + 3.0f * s);
        ImGui::PushID(900 + e);
        if (on && button("##prev", prev_a, {prev_a.x + arrow, prev_a.y + arrow})) {
          if (x.key != kResetKey)
            Change(x, -1);
        } else if (on && button("##next", next_a, {next_a.x + arrow, next_a.y + arrow})) {
          Change(x, +1);
        } else if (button("##row", a, b)) {
          if (on)
            Change(x, +1);
          pick = item;
        }
        ImGui::PopID();
        if (on) {
          dl->AddRectFilled({a.x + 3.0f * s, a.y + 3.0f * s}, {b.x + 3.0f * s, b.y + 3.0f * s}, kNavy, 4.0f * s);
          dl->AddRectFilled(a, b, white, 4.0f * s);
        }
        const float ls = 13.0f * s;
        float lx = a.x + 8.0f * s;
        const float label_max = (on ? prev_a.x : b.x - vw - 8.0f * s) - 6.0f * s;
        dl->PushClipRect({a.x, a.y}, {label_max, b.y}, true);
        dl->AddText(font, ls, {lx, (a.y + b.y - ls) * 0.5f}, on ? kNavy : white, x.label.c_str());
        lx += font->CalcTextSizeA(ls, FLT_MAX, 0.0f, x.label.c_str()).x + 6.0f * s;
        auto chip = [&](const char* t, ImU32 bg) {
          const float cs = 9.0f * s, cw = small->CalcTextSizeA(cs, FLT_MAX, 0.0f, t).x + 0.08f * cs * float(std::strlen(t));
          const ImVec2 ca(lx, (a.y + b.y) * 0.5f - 7.0f * s), cb(lx + cw + 8.0f * s, (a.y + b.y) * 0.5f + 7.0f * s);
          dl->AddRectFilled(ca, cb, bg, 3.0f * s);
          Spaced(dl, small, cs, {ca.x + 4.0f * s, (ca.y + cb.y - cs) * 0.5f}, kNavy, t, 0.08f);
          lx = cb.x + 4.0f * s;
        };
        if (x.restart)
          chip(FT(lang, F_CHIP_RESTART), Col(255, 210, 63, 0.9f));
        if (x.key == "tasm_render_rework")
          chip(FT(lang, F_CHIP_EXP), Col(255, 255, 255, 0.85f));
        dl->PopClipRect();
        const std::string value = value_of(en, x.value);
        const bool changed = x.key != kResetKey && x.value != x.default_choice;
        const float vs = 13.0f * s;
        const ImVec2 vz = font->CalcTextSizeA(vs, FLT_MAX, 0.0f, value.c_str());
        const float vx1 = on ? next_a.x - 6.0f * s : b.x - 8.0f * s;
        dl->PushClipRect({vx1 - vw, a.y}, {vx1, b.y}, true);
        dl->AddText(font, vs, {vx1 - vz.x, (a.y + b.y - vz.y) * 0.5f},
                    on ? kNavy : changed ? Col(0xff, 0xd3, 0x7a) : white, value.c_str());
        dl->PopClipRect();
        if (on && x.key != kResetKey) {
          for (int k = 0; k < 2; ++k) {
            const ImVec2 ba = k ? next_a : prev_a, bb(ba.x + arrow, ba.y + arrow);
            dl->AddRectFilled(ba, bb, accent, 4.0f * s);
            const float cy = (ba.y + bb.y) * 0.5f, cx = (ba.x + bb.x) * 0.5f, th = 4.5f * s;
            if (k)
              dl->AddTriangleFilled({cx + th * 0.7f, cy}, {cx - th * 0.6f, cy - th}, {cx - th * 0.6f, cy + th}, ink);
            else
              dl->AddTriangleFilled({cx - th * 0.7f, cy}, {cx + th * 0.6f, cy - th}, {cx + th * 0.6f, cy + th}, ink);
          }
        }
        y += row_h + gap;
      }
      dl->PopClipRect();
      // The help.
      const Setting& x = *entries[size_t(chosen_entry)].row;
      const ImVec2 ha = at(14, 576), hb = at(446, 628);
      dl->AddRectFilled(ha, hb, Col(0, 0, 0, 0.25f), 4.0f * s);
      dl->PushClipRect(ha, hb, true);
      dl->AddText(small, 12.0f * s, {ha.x + 12.0f * s, ha.y + 8.0f * s}, kSoft, x.help.c_str(), nullptr,
                  hb.x - ha.x - 24.0f * s);
      dl->PopClipRect();
    }

    // ---- The keys ----
    {
      const float cy = at(0, 650).y, gs = 11.0f * s, ls = 12.0f * s;
      float x = at(14, 0).x;
      auto key = [&](const char* g, const char* label) {
        const float gw = std::max(20.0f * s, font->CalcTextSizeA(gs, FLT_MAX, 0.0f, g).x + 10.0f * s);
        dl->AddRectFilled({x, cy - 10.0f * s}, {x + gw, cy + 10.0f * s}, white, 10.0f * s);
        const ImVec2 gz = font->CalcTextSizeA(gs, FLT_MAX, 0.0f, g);
        dl->AddText(font, gs, {x + (gw - gz.x) * 0.5f, cy - gz.y * 0.5f}, kInk, g);
        x += gw + 6.0f * s;
        dl->AddText(small, ls, {x, cy - ls * 0.55f}, kSoft, label);
        x += small->CalcTextSizeA(ls, FLT_MAX, 0.0f, label).x + 14.0f * s;
      };
      if (tab_ != kAchievements)
        key(swap ? "A" : "B", FT(lang, F_CHANGE));
      key(swap ? "B" : "A", FT(lang, F_RESUME));
      if (tab_ != kAchievements)
        key("X", FT(lang, F_DEFAULT_KEY));
      if (tab_ == kSettings)
        key("Y", FT(lang, F_PROFILE));
      key("+", FT(lang, F_CLOSE));
    }
    dl->PopClipRect();
  }
  ImGui::End();
  ImGui::PopStyleVar(3);
}

}  // namespace blur
