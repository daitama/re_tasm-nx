// tasm-nx (2026-12-11, the user: "menerapkan seluruh kontrol ala nintendo ke port kita (A select, B back) tapi kontrol
// permainan tetap tidak berpengaruh"). In the game's menus A selects and B goes back, as in Nintendo games; the game's
// own controls stay by position (the bottom button jumps, as on the Xbox 360 pad).
//
// The game's part (notes 71). The game reads logic inputs, each bound to a pad button by a control preset: 44 entries of
// 112 bytes, two presets (the Controls Scheme setting) at 0x82CACB88 in the XEX's data. sub_82659948 (the Wii U's
// InputManagerImp::LoadControlPreset, GameLogic.rpl, whose symbols name it) hands the chosen one to the input manager.
// An entry: +0 the device (1, the pad), +4 the button (the engine's own numbers: 1 is A, 2 is B), +24 flags, then up to
// three more bindings. The menus have logic inputs of their own (ButtonMenuSelect, ButtonMenuBack, ... in Main.pkz),
// apart from the game's: the presets' entries 34 (select, A) and 35 (back, B). The Wii U build's table
// (InputManager_WiiU.cpp's static initialiser) is the same entry for entry (its 55-69 are the 360's 29-43), by position
// for the menus too: it did not swap them. Its symbols name the readers: the game's choice windows (YesNoWindowComponent,
// ChoiceWindowComponent, ThreeChoiceWindowComponent: the yes/no questions and the choice windows, likely the apartment's
// free roam / suit / mission choices too; TextWindowComponent only the first) read its 60 and 61, the 360's 34 and 35.
//
// Called there (tools/tasm_city_life.py, at the line that adds the preset's offset), each time a preset is taken, before
// the input manager copies it: entries 34 and 35 swap their button when the face buttons are by position
// (input_xbox_layout; by letter the Switch's A already is the game's A) and input_nintendo_menus is on.
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DECLARE(bool, input_xbox_layout);     // sdk/src/input/switch/switch_input_driver.cpp
REXCVAR_DECLARE(bool, input_nintendo_menus);  // sdk/src/ui/window_switch.cpp (the port's own menus there)
REXCVAR_DEFINE_STRING(tasm_menu_swap_entries, "34,35", "TASM",
                      "Diagnostics: the control presets' entries (0-43, or 'all') whose two buttons in "
                      "tasm_menu_swap_buttons are exchanged for input_nintendo_menus; read at each preset load");
REXCVAR_DEFINE_STRING(tasm_menu_swap_buttons, "1,2", "TASM",
                      "Diagnostics: the two engine button numbers exchanged in tasm_menu_swap_entries");

namespace {
constexpr uint32_t kPresets = 0x82CACB88u, kPresetSize = 44 * 112, kEntry = 112, kEntries = 44;
constexpr uint32_t kBindings[4] = {4, 28 + 4, 56 + 4, 84 + 4};  // each entry's button words (the first and three more)

uint32_t Load(const uint8_t *base, uint32_t at) {
  uint32_t v;
  std::memcpy(&v, base + at, 4);
  return __builtin_bswap32(v);
}
void Store(uint8_t *base, uint32_t at, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(base + at, &v, 4);
}
std::vector<int> Numbers(const std::string &s) {
  std::vector<int> out;
  const char *p = s.c_str();
  while (*p) {
    char *end;
    const long v = std::strtol(p, &end, 10);
    if (end == p) {
      ++p;
      continue;
    }
    out.push_back(int(v));
    p = end;
  }
  return out;
}
// The presets as the disc has them, taken the first time each is seen (the writes below are undone from these).
uint32_t g_game[2][kEntries][4];
bool g_taken[2] = {};
}  // namespace

extern "C" void TasmMenuButtons(uint8_t *base, uint32_t preset) {
  static uint32_t logged = 0;
  if (preset != kPresets && preset != kPresets + kPresetSize) {
    if (logged++ < 4) REXLOG_WARN("[tasm] menu buttons: preset {:#x} is not one of the two known ones; left", preset);
    return;
  }
  const int which = int((preset - kPresets) / kPresetSize);
  if (!g_taken[which]) {
    for (uint32_t e = 0; e < kEntries; ++e)
      for (int b = 0; b < 4; ++b) g_game[which][e][b] = Load(base, preset + e * kEntry + kBindings[b]);
    g_taken[which] = true;
  }
  const bool nintendo = REXCVAR_GET(input_nintendo_menus) && REXCVAR_GET(input_xbox_layout);
  const std::string list = REXCVAR_GET(tasm_menu_swap_entries);
  std::vector<int> entries;
  if (list == "all") {
    for (uint32_t e = 0; e < kEntries; ++e) entries.push_back(int(e));
  } else {
    entries = Numbers(list);
  }
  const std::vector<int> pair = Numbers(REXCVAR_GET(tasm_menu_swap_buttons));
  const uint32_t one = pair.size() == 2 ? uint32_t(pair[0]) : 1u, two = pair.size() == 2 ? uint32_t(pair[1]) : 2u;
  bool swap[kEntries] = {};
  if (nintendo)
    for (int e : entries)
      if (e >= 0 && e < int(kEntries)) swap[e] = true;
  int changed = 0;
  for (uint32_t e = 0; e < kEntries; ++e) {
    for (int b = 0; b < 4; ++b) {
      const uint32_t game = g_game[which][e][b];
      uint32_t want = game;
      // A binding of the pad (device 1) only: an empty one is all zeros.
      if (Load(base, preset + e * kEntry + kBindings[b] - 4) != 1) continue;
      if (swap[e] && game == one) want = two;
      else if (swap[e] && game == two) want = one;
      const uint32_t at = preset + e * kEntry + kBindings[b];
      if (Load(base, at) != want) Store(base, at, want);
      changed += want != game;
    }
  }
  if (logged++ < 8)
    REXLOG_INFO("[tasm] menu buttons: preset {} takes {} (entries '{}', buttons {} <-> {}: {} bindings changed)", which,
                nintendo ? "A select, B back (Nintendo)" : "the game's own", list, one, two, changed);
}
