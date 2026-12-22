// tasm-nx (2026-12-22, the user: "berikan toast notification diawal tombol yang digunakan untuk membuka port menu",
// "di pojok ... sesaat setelah game dimuat (setelah menekan tombol START), berikan juga animasi sederhana untuk
// transisi"): once a run, when the game's first pictures are on the display, a small panel top right (the FPS counter is
// top left, the achievements bottom right) with the buttons that open the port's menu (input_menu_combo). It slides in,
// stays a few seconds and slides out; it takes no input, and opening the menu sends it away.
#pragma once

#include <chrono>

#include <rex/ui/imgui_dialog.h>

namespace tasm {

class MenuHintDialog : public rex::ui::ImGuiDialog {
 public:
  explicit MenuHintDialog(rex::ui::ImGuiDrawer* drawer) : rex::ui::ImGuiDialog(drawer) {}
  bool WantsFrame() const override;

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  using Clock = std::chrono::steady_clock;
  bool started_ = false, leaving_ = false, done_ = false;
  Clock::time_point shown_, left_;
};

}  // namespace tasm
