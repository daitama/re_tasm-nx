// blur-nx (2026-11-18, the user: "make an imgui overlay opened up with the button combination of A+B+X+Y+L+R and
// closed with the start button the game doesn't accept input when the overlay is up ... make it look nice with green
// and black colours. any settings that can't be changed during the game running is marked with a *"): the game menu.
//
// Tabs: Settings (the player's file's nine keys and rumble), Achievements (the game's own list, names, gamerscores and
// images, read from its default.xex at run time: nothing of the game's is in the NRO), P1 to P4 Controls (the Switch
// buttons that press each Xbox 360 button, input_p1_* ... input_p4_*).
//
// - Opened by A+B+X+Y+L+R held together (switch_input_driver.cpp sends F8, this dialog's bind; F8 on the PC too).
//   The six buttons still held are ignored until they are released.
// - Closed by + (Start; Escape or F8 on the PC). The game sees untouched controllers from the opening until every
//   button is released after the close (rex::ui::GameInputBlocked), so the + that closes it does not pause the game.
// - Up / Down choose, Left / Right (or the confirm button) change, L / R change tabs; the touch screen works too.
// - Settings the running game can take apply at once; the others (marked *) are written for the next start. The
//   player's file (blur.toml, or the test builds' renut.toml) is written when the menu closes, key by key: the rest of
//   the file is kept as it is.
#pragma once

#include <cstdint>
#include <atomic>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <imgui.h>

#include <rex/ui/imgui_dialog.h>

struct ImFont;
struct ImFontAtlas;
struct ImGuiIO;

namespace rex {
class Runtime;
namespace system {
class AchievementManager;
}  // namespace system
namespace ui {
class AchievementIconCache;
class ImmediateDrawer;
class ImmediateTexture;
}  // namespace ui
}  // namespace rex

namespace blur {

// The menu's fonts (the console's own shared font at two sizes, on the Switch); from the app's OnConfigureFonts.
void AddGameMenuFonts(ImFontAtlas* atlas);

class GameMenuDialog : public rex::ui::ImGuiDialog {
 public:
  // The runtime and the immediate drawer are asked for when drawn: the dialogs are made before the runtime (the
  // console's first test showed "not loaded" for the achievements: the runtime given then was null).
  GameMenuDialog(rex::ui::ImGuiDrawer* drawer, std::filesystem::path config_path,
                 std::function<rex::Runtime*()> runtime, std::function<rex::ui::ImmediateDrawer*()> immediate_drawer);
  ~GameMenuDialog() override;

  // The F8 bind (the UI thread): opens the menu, or closes it when open.
  void Toggle();
  // tasm-nx (2026-12-14): the achievements' list and unlocks kept on the card for the start menu (once loaded).
  void KeepAchievementCache();
  bool AchievementsKept() const { return ach_written_; }
  void DiagOpenPanel(int tab) {  // tasm-nx (2026-12-14), scripted runs: the in-game panel on a tab (0-2)
    Toggle();
    tab_ = tab == 1 ? kAchievements : tab == 2 ? kP1 : kSettings;
  }
  void DiagOpenCategory(int c) {  // 0-3: a category of Settings; 4: Achievements
    // tasm-nx (2026-12-18): the board's pages (Graphics with Performance, Controls, Interface, Achievements)
    page_ = c == 4 ? 3 : c == 3 ? 2 : c == 2 ? 1 : 0;
  }  // tasm-nx: tasm_diag_open_settings
  bool WantsFrame() const override { return state_ != State::kClosed; }

  // One choice of a setting: its text, its value as the key takes it (SetFlagByName) and as the file writes it.
  struct Choice {
    std::string label, raw, toml;
    std::string raw2, toml2;  // tasm-nx (2026-12-18): the second key's value (Setting::key2), when the row has one
  };
  struct Setting {
    std::string label, key, help;
    // tasm-nx (2026-12-18, the user: one row per mode for the resolution): a second key the row writes with the first
    // (each choice's raw2 / toml2). The row's choice: the first key's, and among choices of the same first value the one
    // whose raw2 the second key has; a choice with an empty raw2 matches any second value.
    std::string key2;
    bool restart = false;          // * (read at start): written for the next start, not applied
    bool restart_chip = false;     // tasm-nx (2026-12-19): applied as usual, but the game takes it at its next start
    bool always_in_file = true;    // one of the player's file's keys; else written only when not the default
    bool apply_on_close = false;   // live, but taken when the menu closes (a heavy change: the render targets)
    std::vector<Choice> choices;
    int value = 0;                 // the choice shown (-1: a value of the file's that is none of them, `custom`)
    int running = 0;               // the choice the game runs with (a * setting's value at start)
    int default_choice = 0;
    std::string custom;            // the raw value when value is -1
    bool dirty = false;
    bool per_mode = false;   // tasm-nx (2026-12-14): a value per mode (tasm_mode_profile.h); dirty: handheld's
    bool dirty_dk = false;   // the docked value changed
    // tasm-nx (2026-12-18, the user's menu design): a row of each profile's own key (key handheld's, key_dk docked's),
    // each profile's choice in pair; value shows the edited profile's. Written to its key when the menu closes.
    std::string key_dk;
    int pair[2] = {-1, -1};
    // Shown only while the row show_key (a pair row) has the choice raw show_raw in the edited profile (Resolution:
    // Dynamic shows the lowest and highest, Static the fixed size); drawn indented under it.
    std::string show_key, show_raw;
    bool preset = false;  // the Preset row (Default, Xbox 360, Custom): each profile's, from its rows' values
  };
  // tasm-nx (2026-12-18): a page's entry: a section's head or a row.
  struct Entry {
    int head = -1;          // a section's head (MenuText2), or
    Setting* row = nullptr;
    size_t index = 0;       // a button mapping row's place in kXboxButtons
  };

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  enum class State { kClosed, kOpening, kOpen, kClosing };
  enum Tab { kSettings, kAchievements, kP1, kP2, kP3, kP4, kTabCount };

  void Open();
  void BeginClose();
  void LoadValues();
  void Change(Setting& s, int step);
  void Apply(Setting& s);
  void Save();
  bool AnyButtonDown() const;
  int UiLanguage() const;  // the game's language's row in game_menu_text.h
  void Relabel();          // the rows' texts again in the menu's language
  rex::system::AchievementManager* Achievements() const;
  int RowCount() const;

  void DrawTabs(float width);
  void DrawSettingsRows(std::vector<Setting>& rows, bool controls, int player);
  void DrawAchievements();
  void DrawFooter(float height);
  void DrawPanel(ImGuiIO& io);  // tasm-nx (2026-12-14): board E's in-game panel (right side, the game behind)
  // tasm-nx (2026-12-18, the user's menu design): a page's list, its section heads between the rows. Pages: 0 Graphics
  // (the Preset, Resolution, Image, City, Both modes), 1 Controls (with player 1's button mapping), 2 Interface; the
  // in-game panel's Settings tab is 0 and 2 together (with_ui).
  std::vector<Entry> PageEntries(int page, bool with_ui);
  bool Shown(const Setting& s);
  // tasm-nx (2026-12-24): why a chosen row's setting does nothing now (LSFG without its shader cache), over its help; else
  // null. The card is looked at once per opening of the menu.
  const char* RowNote(const Setting& s);
  int lsfg_status_[2] = {-1, -1};
  Setting* Row(const std::string& key);
  std::string RowRaw(Setting& s, bool docked);
  void SetRowRaw(Setting& s, bool docked, const std::string& raw);
  int PresetOf(bool docked);
  void RefreshPreset();
  void KeepCustomPreset(bool docked);
  void ResetRow(Setting& s);  // X: the row's default (the Preset row: Default)
  void UsePreset(int preset);  // the edited profile's rows set to Default (0), Xbox 360 (1) or its kept Custom set (2)
  void SyncFaceDefaults();     // the face buttons' defaults after the Xbox button layout changed
  int page_ = 0;              // DrawFull's page (0-3)
  bool custom_dirty_[2] = {false, false};
  int panel_first_ = 0;
  bool prof_docked_ = false;     // the profile the menu edits (tasm-nx 2026-12-14)
  void SetProfile(bool docked);  // the per-mode rows show that mode's values
  void MarkDirty(Setting& s);   // dirty or dirty_dk, by the profile          // its list's first entry shown
  void DrawFull(ImGuiIO& io);  // tasm-nx (2026-12-14): board E's full-screen Settings (from the start menu)
  float FooterHeight(float width) const;
  float FooterKeysHeight() const;  // the footer with the buttons' line alone (the Achievements tab)

  std::filesystem::path config_path_;
  std::function<rex::Runtime*()> runtime_;
  std::function<rex::ui::ImmediateDrawer*()> immediate_drawer_;
  std::unique_ptr<rex::ui::AchievementIconCache> icons_;

  State state_ = State::kClosed;
  int tab_ = kSettings;
  int row_[kTabCount] = {};
  bool scroll_to_row_ = false;
  std::vector<Setting> settings_;
  std::vector<Setting> controls_[4];
  bool loaded_ = false;
  float row_height_ = 0.0f;
  bool full_ = false;      // tasm-nx: opened from the start menu (DrawFull)
  int cat_ = 0;            // DrawFull's category
  int cat_row_[4] = {};    // its chosen row in each category
  int scroll_first_ = 0;   // its first row shown
  // tasm-nx (2026-12-14): DrawFull's Achievements (live in the game, else from the cache the game keeps).
  struct AchRow {
    uint32_t id = 0, score = 0;
    uint64_t unlocked = 0;  // its FILETIME; 0: locked
    std::string label, description, locked_description;
    uint32_t image_id = 0;  // tasm-nx (2026-12-18): its icon in the game's data (0: from the cache's file)
  };
  // tasm-nx (2026-12-18): the achievements' own icons, for both menus: the game's data while it runs, else
  // cache/achievement_icons/<id>.png (kept on the player's card by KeepAchievementCache).
  rex::ui::ImmediateTexture* AchIcon(const AchRow& r);
  std::map<uint32_t, std::unique_ptr<rex::ui::ImmediateTexture>> ach_icons_;
  bool ach_icons_written_ = false;
  std::filesystem::path AchievementCacheFile() const;
  void WriteAchievementCache(rex::system::AchievementManager* manager);
  const std::vector<AchRow>& AchievementRows();
  std::vector<AchRow> ach_rows_;
  bool ach_cache_read_ = false, ach_written_ = false, ach_listener_ = false;
  int ach_filter_ = 0;      // 0 all, 1 unlocked, 2 locked
  int ach_first_line_ = 0;  // the first line of cards shown
  uint32_t draws_since_open_ = 0;  // port 436: the frames drawn since Open (the log's first and 120th)
};

// banjo-nx (2026-11-19, the user: "the menu ... to have all the current items in the toml exposed to the user from
// 1.0.2"; a handoff for the base): a game's own rows on the Settings tab. The hook gets the rows as the base makes them
// (each time they are made: the menu's language may have changed), the menu's language row (game_menu_text.h:
// 0 English ... 11 Chinese (Traditional)) and the player's file's name, and may change, add, remove or reorder rows.
// Set once, before the menu is first drawn (the app's OnCreateDialogs). None set: the base's rows.
using GameMenuRowsHook = void (*)(std::vector<GameMenuDialog::Setting>& settings, int language_row,
                                  const std::string& file);
void SetGameMenuRows(GameMenuRowsHook hook);
// tasm-nx (2026-12-08): the menu's look this frame (its fonts, menu_color's colours, the language's row), for the start menu
// (start_menu.cpp). Within an ImGui frame. font: null when the context's atlas lacks the menu's.
struct MenuLook {
  ImFont* font;
  float size;
  ImFont* text_font;
  float text_size;
  ImVec4 accent, accent_dim, accent_dark, panel, text, text_dim, warn;
  int language;
  ImFont* title_font = nullptr;  // tasm-nx (2026-12-14): Syncopate Bold (Latin only), the start menu's title
  float title_size = 0.0f;
};
MenuLook GetMenuLook(const ImGuiIO& io);
// The menu's own text (game_menu_text.h's MenuText ids: On, Off, System ...) in the menu's language.
const char* GameMenuText(int id);
// The Settings tab's rows as the menu makes them in a language row (game hook included), for a check without the UI.
std::vector<GameMenuDialog::Setting> GameMenuSettingsRows(int language_row, const std::string& file);
// The value the menu shows for a row's key now (as the row's choices' raw values are written).
std::string GameMenuCurrentRaw(const GameMenuDialog::Setting& s);

}  // namespace blur
