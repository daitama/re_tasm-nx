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
// the two of tasm_menu_swap_inputs exchanged while input_nintendo_menus is on and the face buttons are by position
// (input_xbox_layout; by letter the Switch's A already is the game's A). Inputs 44 and up (the game's controls) are
// never touched.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DECLARE(bool, input_xbox_layout);     // sdk/src/input/switch/switch_input_driver.cpp
REXCVAR_DECLARE(bool, input_nintendo_menus);  // sdk/src/ui/window_switch.cpp (the port's own menus there)
REXCVAR_DEFINE_STRING(tasm_menu_swap_inputs, "16,17", "TASM",
                      "Diagnostics: the two menu inputs (below 44) exchanged for the Nintendo menu buttons");

namespace {
struct Pair {
  uint32_t one = 16, two = 17;
  bool ok = false;
};
// Read once, at the first menu input: a diagnostic setting, from the toml only.
const Pair &Inputs() {
  static const Pair pair = [] {
    Pair p;
    const std::string s = REXCVAR_GET(tasm_menu_swap_inputs);
    char *end = nullptr;
    const unsigned long x = std::strtoul(s.c_str(), &end, 10);
    const unsigned long y = (end && *end == ',') ? std::strtoul(end + 1, nullptr, 10) : 1000;
    p.ok = x < 44 && y < 44 && x != y;
    if (p.ok) p.one = uint32_t(x), p.two = uint32_t(y);
    REXLOG_INFO("[tasm] menu buttons: inputs {} and {} {}", p.one, p.two,
                p.ok ? "exchanged while the Nintendo menu buttons are on" : "(setting not usable, nothing exchanged)");
    return p;
  }();
  return pair;
}
}  // namespace

extern "C" uint32_t TasmMenuInput(uint32_t input) {
  if (input >= 44 || !REXCVAR_GET(input_nintendo_menus) || !REXCVAR_GET(input_xbox_layout)) return input;
  const Pair &p = Inputs();
  if (!p.ok) return input;
  return input == p.one ? p.two : input == p.two ? p.one : input;
}

// The menus' button icons. The prompt texts name a tag (\MENUSELECT\, \MENUBACK\), and a table in the image (75 tags
// at 0x82C96260, 60 bytes each: the name, 20 wide characters, then the logic input) gives each tag its input.
// sub_8249E528 (the input manager's tag refresh, a slot of its vtable at 0x820A5AB8) asks for the icon of each tag's
// input and hands it to the text manager (SetTagValue). TasmMenuInput is also called there, on the input it reads
// (tools/tasm_city_life.py), so \MENUSELECT\ shows the icon of the button that now selects. TasmMenuTagSeen (at the
// loop's second half, r31 = the tag's icon text at +44) logs the icons of the menu tags once per refresh.
extern "C" void TasmMenuTagSeen(uint8_t *base, uint32_t icon) {
  static const struct { uint32_t entry; const char *name; } kTags[] = {
      {0x82C96260 + 10 * 60, "MENUSELECT"}, {0x82C96260 + 11 * 60, "MENUBACK"}, {0x82C96260 + 12 * 60, "MENUCANCEL"}};
  for (const auto &t : kTags) {
    if (icon != t.entry + 44) continue;
    std::string s;
    for (uint32_t i = 0; i < 8; ++i) {
      const uint16_t c = uint16_t(base[icon + 2 * i] << 8 | base[icon + 2 * i + 1]);
      if (!c) break;
      char buf[8];
      std::snprintf(buf, sizeof(buf), "%s%04X", s.empty() ? "" : " ", c);
      s += buf;
    }
    REXLOG_INFO("[tasm] menu buttons: tag {} shows {}", t.name, s.empty() ? std::string("nothing") : s);
  }
}
