#pragma once
#include <rex/cvar.h>

REXCVAR_DECLARE(bool, deadpool_fps_overlay_skip_empty);
REXCVAR_DECLARE(bool, banjo_show_fps);  // profiler.cpp  // renut_engine/FPS.cpp (deadpool-nx)
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/keybinds.h>
#include "imgui.h"
#include "renut_engine/overlays/app_imgui.h"  // renut-ultimate (port 66)
#include <atomic>
#include <chrono>
#include <cfloat>
#include <cstdio>
#include <memory>
#include <vector>
#include <string>

extern std::atomic<float> g_renut_lsfg_shown_fps;  // katamari_keys.cpp, set by lsfg_present.cpp

inline double cpuMS;
inline double gpuMS;
inline int flock;

class FPSCounter {
public:
    std::string name;
    void Tick();
    int AverageCount = 100;
    std::vector<float> frameTimes;
    float averageFps = 0.0f;
    float averageMs = 0.0f;
    std::chrono::steady_clock::time_point lastTick = std::chrono::steady_clock::now();
};

class FPSManager {
public:
    std::vector<std::unique_ptr<FPSCounter>> counters;
    bool showFPS = true;

    FPSCounter* GetCreateCounter(const std::string& name) {
        for (auto& counter : counters) {
            if (counter->name == name) return counter.get();
        }
        auto newCounter = std::make_unique<FPSCounter>();
        newCounter->name = name;
        FPSCounter* ptr = newCounter.get();
        counters.push_back(std::move(newCounter));
        return ptr;
    }
};

class FpsOverlayDialog : public rex::ui::ImGuiDialog {
public:
    explicit FpsOverlayDialog(rex::ui::ImGuiDrawer* drawer) : rex::ui::ImGuiDialog(drawer) {
        rex::ui::RegisterBind("bind_fps_overlay", "F1", "Toggle FPS overlay", [this] {
            if (fpsManager) fpsManager->showFPS = !fpsManager->showFPS;
            });
    }

    ~FpsOverlayDialog() {
        rex::ui::UnregisterBind("bind_fps_overlay");
    }

    FPSManager* fpsManager = nullptr;

    // blur-nx (2026-11-18, #27): only while the counter shows.
    // tasm-nx (2026-12-09): the game menu's FPS counter row sets the key while the game runs: a change of the key
    // turns the counter on or off (F1 still toggles it between changes).
    bool WantsFrame() const override {
        if (!fpsManager) return false;
        const bool key = REXCVAR_GET(banjo_show_fps);
        if (key != shown_key_) { shown_key_ = key; fpsManager->showFPS = key; }
        return fpsManager->showFPS;
    }
    mutable bool shown_key_ = REXCVAR_GET(banjo_show_fps);

    void OnDraw(ImGuiIO& io) override {

        //Limit draw to every 10 frames
        if(flock > 120){ flock = 0;}
        else{ flock++; }

        if (!fpsManager || !fpsManager->showFPS) return;
        if (!AppImGuiReady()) return;  // renut-ultimate (port 66)

        // deadpool-nx (2026-11-19, v1.0.0): no window when there is nothing to show in it (no counter yet, no host or
        // generated rate): an empty dark box in the corner otherwise.
        float hostFps = static_cast<float>(rex::cvar::Query<double>("present_host_fps"));
        float generatedFps = g_renut_lsfg_shown_fps.load(std::memory_order_relaxed);  // tasm-nx (2026-12-24)
        if (REXCVAR_GET(deadpool_fps_overlay_skip_empty) && fpsManager->counters.empty() && hostFps <= 0.5f &&
            generatedFps <= 0.5f)
            return;

        // tasm-nx (2026-12-18, the user: "buat sederhana saja agar tidak mengganggu pengalaman bermain"): board H's
        // counter: one small line top left ("29 FPS", " · 59 LSFG" with frame generation), green at 29.5 and up, yellow
        // at 26, red below, on a light shade. Was a window with each counter, cpu / gpu ms and the host's rate.
        const float fps = !fpsManager->counters.empty() ? fpsManager->counters.front()->averageFps : hostFps;
        char text[48];
        if (generatedFps > 0.5f)
            std::snprintf(text, sizeof(text), "%.0f FPS \xC2\xB7 %.0f LSFG", double(fps), double(generatedFps));
        else
            std::snprintf(text, sizeof(text), "%.0f FPS", double(fps));
        const float sc = io.DisplaySize.y / 720.0f, size = 12.0f * sc;
        ImFont* font = ImGui::GetFont();
        const ImVec2 tz = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
        const ImVec2 a(10.0f * sc, 10.0f * sc), b(a.x + tz.x + 12.0f * sc, a.y + tz.y + 6.0f * sc);
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        dl->AddRectFilled(a, b, IM_COL32(0, 0, 0, 89), 4.0f * sc);
        const ImU32 c = fps >= 29.5f ? IM_COL32(0x7e, 0xe2, 0xa0, 255)
                        : fps >= 26.0f ? IM_COL32(0xff, 0xd2, 0x3f, 255)
                                       : IM_COL32(0xff, 0x8a, 0x8a, 255);
        // A bold look: the line drawn twice, a pixel apart.
        dl->AddText(font, size, {a.x + 6.0f * sc, a.y + 3.0f * sc}, c, text);
        dl->AddText(font, size, {a.x + 6.0f * sc + 1.0f, a.y + 3.0f * sc}, c, text);
    }
};