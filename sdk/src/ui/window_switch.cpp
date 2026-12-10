/**
 * @file        ui/window_switch.cpp
 * @brief       Window for Nintendo Switch: the fullscreen default NWindow
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 */

#include <rex/ui/window_switch.h>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/surface_switch.h>
#include <rex/ui/switch_imgui_input.h>
#include <rex/ui/windowed_app_context_switch.h>

#include <switch.h>

#include <chrono>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "rex/ui/switch_saltynx.h"

REXCVAR_DECLARE(bool, input_xbox_layout);  // defined in switch_input_driver.cpp
// tasm-nx (2026-12-11, the user: A select, B back): the menus as in Nintendo games while the game's own controls stay
// by position. Here the port's menus (ImGui accepts with A); the game's menus in app/src/cpu/tasm_menu_buttons.cpp.
REXCVAR_DEFINE_BOOL(input_nintendo_menus, true, "Input",
                    "Menus as in Nintendo games: A selects, B goes back (the port's menus at once, the game's at its "
                    "next start). The game's own controls stay as they are. Off: the bottom button selects, as on the "
                    "Xbox 360");
REXCVAR_DEFINE_STRING(input_menu_script, "", "Input",
                      "Test automation for the game menu: seconds:button presses, comma separated (MENU = the six buttons "
                      "that open it, UP, DOWN, LEFT, RIGHT, A, B, PLUS, MINUS, L, R). Needs a connected pad. Empty: none")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace rex::ui {

bool ViNWindowSurface::GetSizeImpl(uint32_t& width_out, uint32_t& height_out) const {
  width_out = owner_.GetActualPhysicalWidth();
  height_out = owner_.GetActualPhysicalHeight();
  return width_out && height_out;
}

std::unique_ptr<Window> Window::Create(WindowedAppContext& app_context,
                                       const std::string_view title, uint32_t desired_logical_width,
                                       uint32_t desired_logical_height) {
  return std::make_unique<WindowSwitch>(app_context, title, desired_logical_width,
                                        desired_logical_height);
}

WindowSwitch::WindowSwitch(WindowedAppContext& app_context, const std::string_view title,
                           uint32_t desired_logical_width, uint32_t desired_logical_height)
    : Window(app_context, title, desired_logical_width, desired_logical_height) {}

WindowSwitch::~WindowSwitch() {
  EnterDestructor();
  if (nwindow_) {
    switch_app_context().UnregisterWindow(this);
    nwindow_ = nullptr;
  }
}

SwitchWindowedAppContext& WindowSwitch::switch_app_context() const {
  return static_cast<SwitchWindowedAppContext&>(app_context());
}

/*
 * The effective mode rules, not the real display.
 *
 * Taking appletGetDefaultDisplayResolution and returning made the Reverse-NX line below dead code:
 * with the console in the dock and Reverse-NX on "Fake Handheld", the window stayed at 1920x1080
 * while the scene, which does obey Reverse-NX, went to 1280x720. Result: 720p drawn in the corner of
 * a 1080p surface, with the rest uninitialized. The ReverseNX-RT overlay itself said so: "Default
 * Display Resolution was not checked!".
 *
 * The applet's resolution is only used if it agrees with the effective mode; otherwise the mode rules.
 */
void WindowSwitch::QueryDisplayResolution(uint32_t& width_out, uint32_t& height_out) {
  const bool docked =
      rex::ui::switch_saltynx::BaseMode(appletGetOperationMode() == AppletOperationMode_Console);
  s32 width = 0;
  s32 height = 0;
  if (R_SUCCEEDED(appletGetDefaultDisplayResolution(&width, &height)) && width > 0 && height > 0 &&
      (width >= 1920) == docked) {
    width_out = uint32_t(width);
    height_out = uint32_t(height);
    return;
  }
  width_out = docked ? 1920 : 1280;
  height_out = docked ? 1080 : 720;
}

bool WindowSwitch::OpenImpl() {
  // There is one display and the application owns all of it: the desired size
  // passed to Window::Create is ignored.
  nwindow_ = nwindowGetDefault();
  if (!nwindow_ || !nwindowIsValid(nwindow_)) {
    REXLOG_ERROR("WindowSwitch: no default NWindow");
    nwindow_ = nullptr;
    return false;
  }
  switch_app_context().RegisterWindow(this);

  uint32_t width, height;
  QueryDisplayResolution(width, height);
  REXLOG_INFO("WindowSwitch: {} mode, display resolution {}x{}",
              rex::ui::switch_saltynx::BaseMode(appletGetOperationMode() == AppletOperationMode_Console) ? "docked" : "handheld",
              width, height);

  // Actualize state for the common Window code. Listener dispatch is handled
  // by Window::Open after OpenImpl returns; these only record initial state.
  WindowDestructionReceiver destruction_receiver(this);
  OnActualSizeUpdate(width, height, destruction_receiver);
  if (destruction_receiver.IsWindowDestroyed()) {
    return true;
  }
  has_focus_ = appletGetFocusState() == AppletFocusState_InFocus;
  if (has_focus_) {
    OnFocusUpdate(true, destruction_receiver);
  }
  return true;
}

void WindowSwitch::RequestCloseImpl() {
  PerformClose();
}

void WindowSwitch::PerformClose() {
  WindowDestructionReceiver destruction_receiver(this);
  OnBeforeClose(destruction_receiver);
  if (destruction_receiver.IsWindowDestroyed()) {
    return;
  }
  if (nwindow_) {
    switch_app_context().UnregisterWindow(this);
    nwindow_ = nullptr;
  }
  OnAfterClose();
}

std::unique_ptr<Surface> WindowSwitch::CreateSurfaceImpl(Surface::TypeFlags allowed_types) {
  if (!nwindow_ || !(allowed_types & Surface::kTypeFlag_ViNWindow)) {
    return nullptr;
  }
  return std::make_unique<ViNWindowSurface>(nwindow_, *this);
}

void WindowSwitch::RequestPaintImpl() {
  // Coalesce: at most one pending paint at a time.
  if (paint_pending_.exchange(true, std::memory_order_acq_rel)) {
    return;
  }
  switch_app_context().WakeUILoop();
}

void WindowSwitch::HandlePendingPaint() {
  if (!paint_pending_.exchange(false, std::memory_order_acq_rel)) {
    return;
  }
  // Without focus (HOME menu, sleep, an overlay applet) the display stack may
  // stop taking frames, and a present could block the UI thread.
  if (has_focus_) {
    OnPaint();
  }
}

void WindowSwitch::HandleDisplayModeChange() {
  uint32_t width, height;
  QueryDisplayResolution(width, height);
  if (width == GetActualPhysicalWidth() && height == GetActualPhysicalHeight()) {
    return;
  }
  REXLOG_INFO("WindowSwitch: display resolution {}x{} -> {}x{}", GetActualPhysicalWidth(),
              GetActualPhysicalHeight(), width, height);
  WindowDestructionReceiver destruction_receiver(this);
  OnActualSizeUpdate(width, height, destruction_receiver);
}

void WindowSwitch::HandleFocusChange(bool has_focus) {
  if (has_focus == has_focus_) {
    return;
  }
  has_focus_ = has_focus;
  WindowDestructionReceiver destruction_receiver(this);
  OnFocusUpdate(has_focus, destruction_receiver);
  if (has_focus && !destruction_receiver.IsWindowDestroyed()) {
    // Frames requested while out of focus were dropped.
    OnPaint(true);
  }
}

void WindowSwitch::HandleCloseRequest() {
  WindowDestructionReceiver destruction_receiver(this);
  if (SendCloseRequestToListeners(destruction_receiver) &&
      !destruction_receiver.IsWindowDestroyed()) {
    PerformClose();
  }
}

namespace nx {

// switch_imgui_input.h repeats these bits so it does not include switch.h.
static_assert(kButtonA == HidNpadButton_A && kButtonB == HidNpadButton_B &&
                  kButtonX == HidNpadButton_X && kButtonY == HidNpadButton_Y &&
                  kButtonStickL == HidNpadButton_StickL && kButtonStickR == HidNpadButton_StickR &&
                  kButtonL == HidNpadButton_L && kButtonR == HidNpadButton_R &&
                  kButtonZL == HidNpadButton_ZL && kButtonZR == HidNpadButton_ZR &&
                  kButtonPlus == HidNpadButton_Plus && kButtonMinus == HidNpadButton_Minus &&
                  kButtonLeft == HidNpadButton_Left && kButtonTop == HidNpadButton_Up &&
                  kButtonRight == HidNpadButton_Right && kButtonBottom == HidNpadButton_Down,
              "switch_imgui_input.h: the bits do not match libnx HidNpadButton");

// tasm-nx (2026-12-08): input_menu_script, the port menu driven in an emulator without a pad (input_script only reaches the
// game). Empty (the default): one test.
uint64_t MenuScriptButtons() {
  struct Press {
    double at;
    uint64_t buttons;
  };
  static const std::vector<Press> presses = [] {
    std::vector<Press> out;
    static const std::pair<const char*, uint64_t> kNames[] = {
        {"MENU", HidNpadButton_A | HidNpadButton_B | HidNpadButton_X | HidNpadButton_Y | HidNpadButton_L | HidNpadButton_R},
        {"UP", HidNpadButton_Up},     {"DOWN", HidNpadButton_Down}, {"LEFT", HidNpadButton_Left},
        {"RIGHT", HidNpadButton_Right}, {"PLUS", HidNpadButton_Plus},
        {"A", HidNpadButton_A}, {"B", HidNpadButton_B}, {"MINUS", HidNpadButton_Minus}, {"L", HidNpadButton_L}, {"R", HidNpadButton_R}};
    const std::string text = REXCVAR_GET(input_menu_script);
    for (size_t at = 0; at < text.size();) {
      size_t end = text.find(',', at);
      if (end == std::string::npos) end = text.size();
      const std::string item = text.substr(at, end - at);
      at = end + 1;
      const size_t colon = item.find(':');
      if (colon == std::string::npos) continue;
      for (const auto& [name, bits] : kNames)
        if (item.compare(colon + 1, std::string::npos, name) == 0) out.push_back({std::atof(item.c_str()), bits});
    }
    return out;
  }();
  if (presses.empty()) return 0;
  static const auto start = std::chrono::steady_clock::now();
  const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  uint64_t held = 0;
  for (const Press& p : presses)
    if (now >= p.at && now < p.at + 0.2) held |= p.buttons;
  return held;
}

void ReadUiEntry(UiEntry& output, float touch_to_logical_x, float touch_to_logical_y) {
  // Only called by ImGuiDrawer::Draw, on the UI thread, so the state can be
  // static. The PadState is our own: the game's input driver reads its own from
  // the guest threads, and HID shared memory can be read from several threads at
  // once.
  static bool prepared = false;
  static PadState gamepad{};
  if (!prepared) {
    // Reference-counted in libnx: the menu does not depend on the input driver
    // having started HID first.
    hidInitialize();
    hidInitializeTouchScreen();
    padConfigureInput(4, HidNpadStyleSet_NpadStandard);
    padInitializeAny(&gamepad);
    prepared = true;
  }

  output = UiEntry{};
  output.per_position = REXCVAR_GET(input_xbox_layout) && !REXCVAR_GET(input_nintendo_menus);
  padUpdate(&gamepad);
  output.connected_gamepad = padIsConnected(&gamepad);
  if (output.connected_gamepad) {
    output.buttons = padGetButtons(&gamepad) | MenuScriptButtons();
    const HidAnalogStickState left = padGetStickPos(&gamepad, 0);
    const HidAnalogStickState right = padGetStickPos(&gamepad, 1);
    output.stick_left_x = left.x;
    output.stick_left_y = left.y;
    output.stick_right_x = right.x;
    output.stick_right_y = right.y;
  }

  HidTouchScreenState touch{};
  if (hidGetTouchScreenStates(&touch, 1) != 0 && touch.count > 0) {
    output.touching = true;
    output.touch_x = float(touch.touches[0].x) * touch_to_logical_x;
    output.touch_y = float(touch.touches[0].y) * touch_to_logical_y;
  }
}

}  // namespace nx

}  // namespace rex::ui
