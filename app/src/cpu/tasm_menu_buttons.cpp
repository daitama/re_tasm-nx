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
#include <cstring>

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DECLARE(bool, input_xbox_layout);     // sdk/src/input/switch/switch_input_driver.cpp
REXCVAR_DECLARE(bool, input_nintendo_menus);  // sdk/src/ui/window_switch.cpp (the port's own menus there)

namespace {
constexpr uint32_t kPresets = 0x82CACB88u, kPresetSize = 44 * 112, kEntry = 112;
constexpr uint32_t kMenuSelect = 34, kMenuBack = 35;  // the presets' entries for ButtonMenuSelect and ButtonMenuBack
constexpr uint32_t kButtonA = 1, kButtonB = 2;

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

extern "C" void TasmMenuButtons(uint8_t *base, uint32_t preset) {
  static uint32_t logged = 0;
  if (preset != kPresets && preset != kPresets + kPresetSize) {
    if (logged++ < 4) REXLOG_WARN("[tasm] menu buttons: preset {:#x} is not one of the two known ones; left", preset);
    return;
  }
  const uint32_t select = preset + kMenuSelect * kEntry + 4, back = preset + kMenuBack * kEntry + 4;
  const uint32_t now_select = Load(base, select), now_back = Load(base, back);
  if (Load(base, select - 4) != 1 || Load(base, back - 4) != 1 ||
      !((now_select == kButtonA && now_back == kButtonB) || (now_select == kButtonB && now_back == kButtonA))) {
    if (logged++ < 4)
      REXLOG_WARN("[tasm] menu buttons: preset {:#x} holds {} / {} for select / back, not A and B; left", preset,
                  now_select, now_back);
    return;
  }
  const bool nintendo = REXCVAR_GET(input_nintendo_menus) && REXCVAR_GET(input_xbox_layout);
  const uint32_t want = nintendo ? kButtonB : kButtonA;  // the game's B is the Switch's A, by position
  if (now_select != want) {
    Store(base, select, want);
    Store(base, back, want == kButtonA ? kButtonB : kButtonA);
  }
  if (logged++ < 8)
    REXLOG_INFO("[tasm] menu buttons: preset {} takes {} (select on the game's {})", (preset - kPresets) / kPresetSize,
                nintendo ? "A select, B back (Nintendo)" : "the game's own", want == kButtonB ? "B" : "A");
}
