// tasm-nx (2026-12-11, the user: "menerapkan seluruh kontrol ala nintendo ke port kita (A select, B back) tapi kontrol
// permainan tetap tidak berpengaruh"). In the game's menus A selects and B goes back, as in Nintendo games; the game's
// own controls stay by position (the bottom button jumps, as on the Xbox 360 pad).
//
// The game's part (notes 71). The game reads logic inputs, each bound to a pad button by a control preset: 44 entries of
// 112 bytes, two presets (the Controls Scheme setting) at 0x82CACB88 in the XEX's data. sub_82659948 (the Wii U's
// InputManagerImp::LoadControlPreset, GameLogic.rpl, whose symbols name it) hands the chosen one to the input manager,
// which (sub_8249EFB8) binds a player's own copy of it (0x82F4E168 + player * 4928) with sub_8249EC00, the Wii U's
// InputManager::ApplyInputMap: the 44 entries, each to its logic input.
// An entry: +0 the device (1, the pad), +4 the button (the engine's own numbers: 1 is A, 2 is B), +24 flags, then up to
// three more bindings. The menus have logic inputs of their own (ButtonMenuSelect, ButtonMenuBack, ... in Main.pkz),
// apart from the game's: the presets' entries 34 (select, A) and 35 (back, B). The Wii U build's table
// (InputManager_WiiU.cpp's static initialiser) is the same entry for entry (its 55-69 are the 360's 29-43), by position
// for the menus too: it did not swap them. Its symbols name the readers: the game's choice windows (YesNoWindowComponent,
// ChoiceWindowComponent, ThreeChoiceWindowComponent: the yes/no questions and the choice windows, likely the apartment's
// free roam / suit / mission choices too; TextWindowComponent only the first) read its 60 and 61, the 360's 34 and 35.
//
// Called at the top of sub_8249EC00 (tools/tasm_city_life.py) with the map it is about to bind (a preset or a player's
// copy; a first build patched the preset in sub_82659948 and changed nothing, notes 71): entries 34 and 35 hold A and B
// as the game has them, B and A for input_nintendo_menus while the face buttons are by position (input_xbox_layout;
// by letter the Switch's A already is the game's A). A map whose entries hold anything else is left as it is.
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DECLARE(bool, input_xbox_layout);     // sdk/src/input/switch/switch_input_driver.cpp
REXCVAR_DECLARE(bool, input_nintendo_menus);  // sdk/src/ui/window_switch.cpp (the port's own menus there)

namespace {
constexpr uint32_t kEntry = 112;
constexpr uint32_t kMenuSelect = 34, kMenuBack = 35;  // the maps' entries for ButtonMenuSelect and ButtonMenuBack
constexpr uint32_t kButtonA = 1, kButtonB = 2;        // the engine's numbers

uint32_t Load(const uint8_t *base, uint32_t at) {
  uint32_t v;
  std::memcpy(&v, base + at, 4);
  return __builtin_bswap32(v);
}
void Store(uint8_t *base, uint32_t at, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(base + at, &v, 4);
}
}  // namespace

extern "C" void TasmMenuButtons(uint8_t *base, uint32_t map) {
  static uint32_t logged = 0;
  // Diagnostics (notes 71): the engine's input API (0x82F22820, the menus call its offset 0 and 4 with (input, 4)).
  if (logged < 2) {
    const uint32_t api = Load(base, 0x82F22820u);
    if (api) {
      uint32_t w[12];
      for (int i = 0; i < 12; ++i) w[i] = Load(base, api + 4 * i);
      REXLOG_INFO("[tasm] input api {:#x}: {:#x} {:#x} {:#x} {:#x} {:#x} {:#x} {:#x} {:#x} {:#x} {:#x} {:#x} {:#x}", api,
                  w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9], w[10], w[11]);
    }
  }
  const uint32_t select = map + kMenuSelect * kEntry, back = map + kMenuBack * kEntry;
  const uint32_t now_select = Load(base, select + 4), now_back = Load(base, back + 4);
  if (Load(base, select) != 1 || Load(base, back) != 1 ||
      !((now_select == kButtonA && now_back == kButtonB) || (now_select == kButtonB && now_back == kButtonA))) {
    if (logged++ < 8)
      REXLOG_WARN("[tasm] menu buttons: map {:#x} holds {} / {} for select / back, not A and B; left", map, now_select,
                  now_back);
    return;
  }
  const bool nintendo = REXCVAR_GET(input_nintendo_menus) && REXCVAR_GET(input_xbox_layout);
  const uint32_t want = nintendo ? kButtonB : kButtonA;  // the game's B is the Switch's A, by position
  if (now_select != want) {
    Store(base, select + 4, want);
    Store(base, back + 4, want == kButtonA ? kButtonB : kButtonA);
  }
  if (logged++ < 8)
    REXLOG_INFO("[tasm] menu buttons: map {:#x} binds {}", map,
                nintendo ? "A select, B back (Nintendo)" : "the game's own (select on the bottom button)");
}
