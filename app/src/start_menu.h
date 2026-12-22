// tasm-nx (2026-12-08, the user: "Tambahkan menu awal sebelum game dimulai yang berisi Start dan Settings, lalu checklist
// data file game dan dlcnya. Jika data file game tidak ada maka Start di disable"): the start menu, shown before the game
// is loaded. Start, Settings (the game menu, game_menu.h) and what is on the SD card: the disc's files (tasm_files.h),
// without which Start is disabled, and the DLC packages, which are optional.
//
// A or B chooses (both, so the button layout does not matter here), - looks at the files again, and the touch screen works.
// Every player goes through it (tasm-nx 2026-12-14); tasm_diag_skip_start_menu is for scripted emulator runs only.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <rex/ui/imgui_dialog.h>
#include <rex/ui/immediate_drawer.h>

#include "game_menu.h"
#include "tasm_files.h"

namespace tasm {

class StartMenuDialog : public rex::ui::ImGuiDialog {
 public:
  StartMenuDialog(rex::ui::ImGuiDrawer* drawer, blur::GameMenuDialog* settings,
                  std::function<rex::ui::ImmediateDrawer*()> immediate);

  // Looks at the files in game_root. False: nothing to show (tasm_diag_skip_start_menu and every file there), the caller
  // starts the game. True: the menu is up, and on_start is called once, in an ImGui frame, when Start is chosen.
  bool Show(std::string game_root, std::function<void()> on_start);

  bool WantsFrame() const override;

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  enum class State { kHidden, kMenu, kLoading };
  struct Dlc {
    const char* name;
    bool found, other_size, unplayable;
  };

  void Check();
  void Choose(int row);
  // tasm-nx (2026-12-14): board E's start menu (start_menu.cpp).
  void LoadWallpaper();
  void DrawBack(const blur::MenuLook& look, ImDrawList* dl, float w, float h, bool settings);
  float DrawGuide(const blur::MenuLook& look, ImDrawList* dl, float s, bool cores);

  blur::GameMenuDialog* settings_;
  std::function<rex::ui::ImmediateDrawer*()> immediate_;
  std::unique_ptr<rex::ui::ImmediateTexture> art_, fill_, web_;  // the key art, its blurred fill, the Settings' web
  bool wallpaper_tried_ = false;
  bool diag_settings_done_ = false;
  bool watch_achievements_ = false;  // the game loading: its achievements to keep (start_menu.cpp)
  int watch_frames_ = 0;
  bool diag_panel_done_ = false;  // tasm_diag_open_panel
  int diag_panel_frames_ = 0;
  double diag_panel_since_ = 0.0;
  std::string root_;
  std::function<void()> on_start_;
  State state_ = State::kHidden;
  int loading_frames_ = 0;
  bool first_frame_logged_ = false;  // tasm-nx (2026-12-09)
  int row_ = 0;
  // tasm-nx (2026-12-14, the user: "opsi 4 core mode di hilangkan? Gantinya tunjukan status core yang terpakai"): the
  // process's cores, and whether it runs from the Album (an applet: three cores and too little memory). From the Album,
  // Start cannot be chosen and the menu shows how to install a forwarder.
  int cores_ = 4;
  bool album_ = false;
  // tasm-nx (2026-12-19, the user: "berjalan dengan 3 core tidak bisa start (start di disable)"): three cores lock Start
  // too (a homebrew launch or a 3-core forwarder; tasm_require_four_cores, off in the emulator runs).
  bool CoresLocked() const;
  bool CanStart() const { return files_.Ready() && !album_ && !CoresLocked(); }
  // tasm-nx (2026-12-19, the user: in applet mode the start menu, "bagian start kini bertuliskan install"): from the
  // Album, START is INSTALL (the HOME Menu icon, switch_shortcut/forwarder.cpp) until it is installed.
  bool StartUsable() const { return CanStart() || (album_ && install_ != 3); }
  int install_ = 0;  // 0 not asked, 1 asked (this frame says so), 2 runs at the next frame, 3 installed, 4 failed
  std::string install_error_;
  GameFiles files_;
  std::vector<Dlc> dlc_;
};

}  // namespace tasm
