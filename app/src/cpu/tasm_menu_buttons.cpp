// tasm-nx (2026-12-11, the user: "menerapkan seluruh kontrol ala nintendo ke port kita (A select, B back) tapi kontrol
// permainan tetap tidak berpengaruh"). In the game's menus A selects and B goes back, as in Nintendo games; the game's
// own controls stay by position (the bottom button jumps, as on the Xbox 360 pad).
//
// The game's part (notes 71). The game reads its logic inputs through the engine's input API (a table of functions at
// *0x82F22820, filled at start: 0x827AB890 GetInput, 0x827AB8C8 IsInputDown, 0x827ABCC0 IsInputUp, 0x827ABD20 the
// delta, the Wii U's INInputMgrBase functions in that order). Each takes (input, context mask): the input indexes the
// input manager's values (0x82D46790: +52 now, +56 the frame before) and the mask (+92, the active contexts) gates it.
// The game's own controls use context 128 and the inputs 44-88 (the control presets at 0x82CACB88 bind those). The
// menus use context 4 and the inputs below 44: 16 and 17 the menu inputs read most (the Wii U's 60 and 61 there:
// HUDMainMenu, HUDPauseMenu, the yes/no and choice windows, the apartment's exit and objects).
// A first try swapped the presets' entries 34 and 35 and changed nothing in the menus (they are not bound there).
//
// TasmMenuInput is called at the first line of those four (tools/tasm_city_life.py) and hands back the input to read:
// the input that tasm_menu_swap_inputs names in its place while input_nintendo_menus is on and the face buttons are by position
// (input_xbox_layout; by letter the Switch's A already is the game's A). Inputs 44 and up (the game's controls) are
// never touched.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_set>

#include <rex/cvar.h>
#include <rex/platform.h>  // REX_PLATFORM_SWITCH (tasm-nx, 2026-12-15)
#include <rex/logging.h>

#if REX_PLATFORM_SWITCH
REXCVAR_DECLARE(bool, input_xbox_layout);     // sdk/src/input/switch/switch_input_driver.cpp
REXCVAR_DECLARE(bool, input_nintendo_menus);  // sdk/src/ui/window_switch.cpp (the port's own menus there)
#endif
REXCVAR_DEFINE_STRING(tasm_menu_swap_inputs, "16:18,17:16,18:16", "TASM",
                      "Diagnostics: the menu inputs (below 44) read in place of others for the Nintendo menu buttons, "
                      "as input:read_instead");

namespace {
// Each menu input (below 44) and the input read in its place. Select (16) is on the Xbox A, back (17) and cancel (18,
// the yes/no and choice windows) on the Xbox B: by position the Switch's A is the Xbox B, so select reads the Xbox B's
// input and back and cancel read 16's. Select reads 18, not 17: the menus' context (4) sets both 17 and 18 with the
// Xbox B, the apartment's (2) only 18 (17 stays 0 there; tasm_menu_input_log shows it), so 17 left the apartment's
// objects (wardrobe, door, missions) with no button that selects.
struct Map {
  uint8_t to[44];
  bool any = false;
};
// Read once, at the first menu input: a diagnostic setting, from the toml only.
const Map &Inputs() {
  static const Map map = [] {
    Map m;
    for (uint32_t i = 0; i < 44; ++i) m.to[i] = uint8_t(i);
    const std::string s = REXCVAR_GET(tasm_menu_swap_inputs);
    const char *c = s.c_str();
    std::string done;
    while (*c) {
      char *end = nullptr;
      const unsigned long x = std::strtoul(c, &end, 10);
      if (end == c || *end != ':') break;
      const char *v = end + 1;
      const unsigned long y = std::strtoul(v, &end, 10);
      if (end == v) break;
      if (x < 44 && y < 44 && x != y) {
        m.to[x] = uint8_t(y), m.any = true;
        done += (done.empty() ? "" : ", ") + std::to_string(x) + " reads " + std::to_string(y);
      }
      c = end;
      while (*c == ',' || *c == ' ') ++c;
    }
    REXLOG_INFO("[tasm] menu buttons: {} while the Nintendo menu buttons are on",
                m.any ? done : std::string("setting not usable, nothing changed"));
    return m;
  }();
  return map;
}
}  // namespace

extern "C" uint32_t TasmMenuInput(uint32_t input) {
#if REX_PLATFORM_SWITCH
  if (input >= 44 || !REXCVAR_GET(input_nintendo_menus) || !REXCVAR_GET(input_xbox_layout)) return input;
#else  // tasm-nx (2026-12-15): the PC build has neither key (both live in the Switch's input and window code)
  return input;
#endif
  return Inputs().to[input];
}

REXCVAR_DEFINE_BOOL(tasm_menu_input_log, false, "TASM",
                    "Diagnostics: log each reader and menu input (below 44) the first time it is read, and the menu inputs' state");

// The input API's readers of a logic input (tools/tasm_city_life.py): which says the reader (0 GetInput, 1 IsInputDown,
// 2 IsInputUp, 3 the delta, 4 pressed this frame, 5 the change since the last frame).
namespace {
uint32_t LoadBE32(const uint8_t *p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
// Diagnostics: the input manager (0x82D46790: +52 the current values, floats by input; +92 the active contexts) as the
// readers see it: the contexts and the values of the menu inputs 16, 17 and 18, logged when they change.
void LogMenuState(const uint8_t *base) {
  constexpr uint32_t kManager = 0x82D46790;
  const uint32_t mask = LoadBE32(base + kManager + 92), values = LoadBE32(base + kManager + 52);
  if (!values) return;
  uint32_t v[3];
  for (int i = 0; i < 3; ++i) v[i] = LoadBE32(base + values + 4 * (16 + i));
  static std::mutex lock;
  static uint32_t last[4] = {~0u, ~0u, ~0u, ~0u};
  static int count = 0;
  std::lock_guard<std::mutex> hold(lock);
  if (count >= 300 || (mask == last[0] && v[0] == last[1] && v[1] == last[2] && v[2] == last[3])) return;
  last[0] = mask, last[1] = v[0], last[2] = v[1], last[3] = v[2];
  ++count;
  auto f = [](uint32_t bits) { float x; std::memcpy(&x, &bits, 4); return x; };
  REXLOG_INFO("[tasm] menu input state: contexts {:08X}, input 16 = {:.2f}, 17 = {:.2f}, 18 = {:.2f}", mask, f(v[0]),
              f(v[1]), f(v[2]));
}
}  // namespace

extern "C" uint32_t TasmMenuInputAt(uint32_t input, uint32_t which, uint8_t *base) {
  if (REXCVAR_GET(tasm_menu_input_log)) LogMenuState(base);
  if (input < 44 && REXCVAR_GET(tasm_menu_input_log)) {
    static std::mutex lock;
    static std::unordered_set<uint64_t> seen;
    const uint64_t key = which << 8 | input;
    std::lock_guard<std::mutex> hold(lock);
    if (seen.size() < 400 && seen.insert(key).second)
      REXLOG_INFO("[tasm] menu input read: input {} by reader {}", input, which);
  }
  return TasmMenuInput(input);
}

// The menus' button icons. The prompt texts name a tag (\MENUSELECT\, \MENUBACK\), and a table in the image (75 tags
// at 0x82C96260, 60 bytes each: the name, 20 wide characters, then the logic input) gives each tag its input.
// sub_8249E528 (the input manager's tag refresh, a slot of its vtable at 0x820A5AB8) asks for the icon of each tag's
// input and hands it to the text manager (SetTagValue). TasmMenuInput is also called there, on the input it reads
// (tools/tasm_city_life.py), so \MENUSELECT\ shows the icon of the button that now selects. TasmMenuTagSeen (at the
// loop's second half, r31 = the tag's icon text at +44) logs the icons of the menu tags once per refresh.
extern "C" void TasmMenuTagSeen(uint8_t *base, uint32_t icon) {
  constexpr uint32_t kTable = 0x82C96260, kTags = 75, kSize = 60;
  if (icon < kTable + 44 || icon >= kTable + kTags * kSize || (icon - kTable - 44) % kSize) return;
  const uint32_t entry = icon - 44, index = (entry - kTable) / kSize;
  const uint32_t input = uint32_t(base[entry + 40]) << 24 | uint32_t(base[entry + 41]) << 16 |
                         uint32_t(base[entry + 42]) << 8 | base[entry + 43];
  // The three menu tags at every refresh, the other tags of the menu inputs (below 44) at the first.
  static bool first_done = false;
  const bool menu = index >= 10 && index <= 12;
  if (!menu && (first_done || input >= 44)) {
    if (index == kTags - 1) first_done = true;
    return;
  }
  auto text = [&](uint32_t at, uint32_t chars) {
    std::string s;
    for (uint32_t i = 0; i < chars; ++i) {
      const uint16_t c = uint16_t(base[at + 2 * i] << 8 | base[at + 2 * i + 1]);
      if (!c) break;
      s += c < 128 ? char(c) : '?';
    }
    return s;
  };
  std::string glyphs;
  for (uint32_t i = 0; i < 8; ++i) {
    const uint16_t c = uint16_t(base[icon + 2 * i] << 8 | base[icon + 2 * i + 1]);
    if (!c) break;
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%s%04X", glyphs.empty() ? "" : " ", c);
    glyphs += buf;
  }
  REXLOG_INFO("[tasm] menu buttons: tag {} (input {}) shows {}", text(entry, 20), input,
              glyphs.empty() ? std::string("nothing") : glyphs);
}
