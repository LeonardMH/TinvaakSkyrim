// SPDX-License-Identifier: MIT
#include "pch.h"

#include "plugin/menu_framework.h"

#include "plugin/controller.h"
#include "plugin/hud.h"

namespace tvk::plugin::Hud {

namespace {

std::atomic<bool> g_overlay{ false };
SKSEMenuFramework::Model::HudElement* g_element = nullptr;

ImGuiMCP::ImU32 Rgba(int r, int g, int b, float a)
{
    return IM_COL32(r, g, b, static_cast<int>(std::clamp(a, 0.0f, 1.0f) * 255.0f));
}

void __stdcall Render()
{
    auto& c = Controller::Get();
    const auto& hud = c.GetSettings().hud;
    auto* io = ImGuiMCP::GetIO();
    auto* draw = ImGuiMCP::GetForegroundDrawList();
    if (!io || !draw) return;
    const float w = io->DisplaySize.x;
    const float h = io->DisplaySize.y;
    const float right = w * hud.x;
    float y = h * hud.y;

    if (hud.showIndicator && c.GetSettings().voiceEnabled) {
        const char* label = "Listening";
        ImGuiMCP::ImU32 dot = Rgba(80, 200, 120, 0.9f);
        if (c.Muted()) {
            label = "Muted";
            dot = Rgba(200, 80, 80, 0.9f);
        } else if (c.Exec().ListeningPaused()) {
            label = "Paused";
            dot = Rgba(200, 170, 60, 0.9f);
        } else if (c.GetSettings().mode == ListenMode::PushToTalk) {
            label = c.PushToTalkHeld() ? "Push-to-talk" : "Push-to-talk (released)";
            dot = c.PushToTalkHeld() ? Rgba(80, 200, 120, 0.95f) : Rgba(150, 150, 150, 0.6f);
        } else if (!c.ListeningActive()) {
            label = "Not listening";
            dot = Rgba(150, 150, 150, 0.6f);
        }
        if (c.Listener().GetState() != Supervisor::State::Ready) {
            label = "Listener starting";
            dot = Rgba(150, 150, 150, 0.6f);
            if (c.Listener().GetState() == Supervisor::State::Failed) {
                label = "Listener stopped";
                dot = Rgba(200, 80, 80, 0.9f);
            }
        }
        const float textW = static_cast<float>(std::strlen(label)) * 7.0f;
        const float x = right - textW - 14.0f;
        ImGuiMCP::ImDrawListManager::AddCircleFilled(draw, ImGuiMCP::ImVec2{ x, y + 7.0f }, 4.0f, dot, 12);
        ImGuiMCP::ImDrawListManager::AddText(draw, ImGuiMCP::ImVec2{ x + 10.0f, y }, Rgba(230, 230, 230, 0.75f), label);
        y += 20.0f;
    }
    if (hud.showLine) {
        const auto state = c.Hud();
        const double age = SteadySeconds() - state.shownAt;
        if (!state.line.empty() && age < hud.fadeSec + 0.5) {
            const float alpha = age < hud.fadeSec ? 1.0f : static_cast<float>(1.0 - (age - hud.fadeSec) / 0.5);
            const float textW = static_cast<float>(state.line.size()) * 7.5f;
            const float x = right - textW;
            ImGuiMCP::ImDrawListManager::AddRectFilled(draw, ImGuiMCP::ImVec2{ x - 8.0f, y - 3.0f },
                                                      ImGuiMCP::ImVec2{ right + 6.0f, y + 18.0f }, Rgba(0, 0, 0, 0.45f * alpha), 4.0f, 0);
            const auto color = state.ok ? Rgba(235, 225, 200, alpha) : Rgba(240, 150, 130, alpha);
            ImGuiMCP::ImDrawListManager::AddText(draw, ImGuiMCP::ImVec2{ x, y }, color, state.line.c_str());
        }
    }
}

}  // namespace

void Register()
{
    if (REL::Module::IsVR()) {
        logs::info("HUD: VR, using game notifications");
        return;
    }
    if (!SKSEMenuFramework::IsInstalled()) {
        logs::info("HUD: SKSE Menu Framework not installed, using game notifications");
        return;
    }
    g_element = SKSEMenuFramework::AddHudElement(Render);
    g_overlay = g_element != nullptr && GetMenuFrameworkModule() != nullptr;
    logs::info("HUD: {}", g_overlay ? "Menu Framework overlay" : "game notifications");
}

bool UsingOverlay() { return g_overlay; }

void Show(const std::string& text, bool)
{
    if (g_overlay) {
        return;  // drawn by Render()
    }
    RE::SendHUDMessage::ShowHUDMessage(text.c_str(), nullptr, true);
}

}  // namespace tvk::plugin::Hud
