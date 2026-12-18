/**
 * @file        ui/overlay/achievement_toast.cpp
 * @brief       Achievement toast implementation. See achievement_toast.h for details.
 *
 * @copyright   Copyright (c) 2026 Rien Gupta <rgupta9@scu.edu>
 *              All rights reserved.
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 */
#include <rex/ui/overlay/achievement_toast.h>
#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include <rex/cvar.h>

#include <rex/ui/immediate_drawer.h>

namespace rex::ui {

AchievementToastDialog::AchievementToastDialog(ImGuiDrawer* drawer,
                                               ImmediateDrawer* immediate_drawer,
                                               rex::Runtime* runtime)
    : AchievementNotificationDialog(drawer), icon_cache_(immediate_drawer, runtime) {}

AchievementToastDialog::~AchievementToastDialog() {}

void AchievementToastDialog::Push(const rex::system::AchievementEvent& event) {
  std::lock_guard<std::mutex> lock(mutex_);
  queue_.push_back({event, std::chrono::steady_clock::now()});
}

void AchievementToastDialog::OnDraw(ImGuiIO& io) {
  auto now = std::chrono::steady_clock::now();

  PendingToast toast;
  float age = 0.0f;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    while (!queue_.empty()) {
      if (!queue_.front().visible_since) {
        queue_.front().visible_since = now;
      }
      age = std::chrono::duration<float>(now - *queue_.front().visible_since).count();
      if (age >= kDisplaySeconds) {
        queue_.pop_front();
      } else {
        break;
      }
    }
    if (queue_.empty()) {
      return;
    }
    toast = queue_.front();
  }

  float alpha = 1.0f;
  if (age < 0.3f)
    alpha = age / 0.3f;
  else if (age > kDisplaySeconds - 0.5f)
    alpha = (kDisplaySeconds - age) / 0.5f;
  alpha = std::max(0.0f, std::min(1.0f, alpha));

  // tasm-nx (2026-12-18, the user: "buat sederhana saja agar tidak mengganggu pengalaman bermain", "notification
  // toastnya nanti juga menampilkan icon achievementnya"): board H's toast: small, bottom right, the achievement's own
  // icon, one grey line (unlocked, its G) over its name, on the menu's navy with the menu colour's edge. Drawn over the
  // game (no window: nothing to take input). Was a 320x70 window with "Achievement Unlocked".
  const float sc = io.DisplaySize.y / 720.0f;
  const float w = 300.0f * sc, h = 64.0f * sc, margin = 20.0f * sc;
  const ImVec2 a(io.DisplaySize.x - w - margin, io.DisplaySize.y - h - margin), b(a.x + w, a.y + h);
  struct Named {
    const char* name;
    float r, g, b;
  };
  static const Named kColours[] = {{"Green", 0.20f, 0.93f, 0.42f}, {"Yellow", 0.98f, 0.86f, 0.20f},
                                   {"Red", 0.784f, 0.063f, 0.180f}, {"Blue", 0.27f, 0.56f, 1.00f},
                                   {"Purple", 0.67f, 0.42f, 1.00f}, {"Pink", 1.00f, 0.44f, 0.76f},
                                   {"Orange", 1.00f, 0.58f, 0.17f}, {"White", 0.93f, 0.93f, 0.93f}};
  ImVec4 edge(0.784f, 0.063f, 0.180f, 1.0f);  // red (Rainbow too)
  const std::string colour = rex::cvar::GetFlagByName("menu_color");
  for (const Named& n : kColours)
    if (colour == n.name)
      edge = ImVec4(n.r, n.g, n.b, 1.0f);
  auto col = [alpha](float r, float g, float b, float a) {
    return ImGui::GetColorU32(ImVec4(r, g, b, a * alpha));
  };
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  ImFont* font = ImGui::GetFont();
  dl->AddRectFilled(a, b, col(13 / 255.0f, 27 / 255.0f, 61 / 255.0f, 0.78f), 6.0f * sc);
  dl->AddRectFilled(a, {a.x + 3.0f * sc, b.y}, col(edge.x, edge.y, edge.z, 1.0f), 6.0f * sc,
                    ImDrawFlags_RoundCornersLeft);
  const float icon = 48.0f * sc;
  const ImVec2 ia(a.x + 11.0f * sc, a.y + (h - icon) * 0.5f), ib(ia.x + icon, ia.y + icon);
  if (ImmediateTexture* tex = icon_cache_.GetIcon(toast.event.achievement))
    dl->AddImage(reinterpret_cast<ImTextureID>(tex), ia, ib, ImVec2(0, 0), ImVec2(1, 1),
                 col(1.0f, 1.0f, 1.0f, 1.0f));
  else
    dl->AddRectFilled(ia, ib, col(edge.x, edge.y, edge.z, 1.0f), 4.0f * sc);
  char line[64];
  std::snprintf(line, sizeof(line), "Achievement unlocked \xC2\xB7 %dG",
                static_cast<int>(toast.event.achievement.gamerscore));
  const float tx = ib.x + 12.0f * sc;
  dl->PushClipRect({tx, a.y}, {b.x - 10.0f * sc, b.y}, true);
  dl->AddText(font, 11.0f * sc, {tx, a.y + 14.0f * sc}, col(0.76f, 0.81f, 0.89f, 1.0f), line);
  dl->AddText(font, 15.0f * sc, {tx, a.y + 31.0f * sc}, col(1.0f, 1.0f, 1.0f, 1.0f),
              toast.event.achievement.label.c_str());
  dl->PopClipRect();
}

}  // namespace rex::ui
