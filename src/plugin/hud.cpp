// SPDX-License-Identifier: MIT
#include "pch.h"

#include "plugin/menu_framework.h"

#include "plugin/controller.h"
#include "plugin/hud.h"

namespace tvk::plugin::Hud {

namespace {

std::atomic<bool> g_overlay{ false };
std::atomic<double> g_previewUntil{ 0.0 };
SKSEMenuFramework::Model::HudElement* g_element = nullptr;

constexpr const char* kSampleLine = "Equipped Flames (right)";
constexpr float kFallbackFontSize = 13.0f;

ImGuiMCP::ImU32 Rgba(int r, int g, int b, float a)
{
    return IM_COL32(r, g, b, static_cast<int>(std::clamp(a, 0.0f, 1.0f) * 255.0f));
}

// The menu font at an element's scale. Without a font (never seen) text is drawn unscaled.
struct Text {
    ImGuiMCP::ImFont* font = nullptr;
    float size = kFallbackFontSize;
};

Text TextAt(float scale)
{
    Text t;
    t.font = ImGuiMCP::GetFont();
    t.size = (t.font ? ImGuiMCP::GetFontSize() : kFallbackFontSize) * scale;
    return t;
}

float Width(const Text& t, const char* s)
{
    if (!t.font) return static_cast<float>(std::strlen(s)) * 0.55f * t.size;
    return ImGuiMCP::ImFontManger::CalcTextSizeA(t.font, t.size, std::numeric_limits<float>::max(), 0.0f, s, nullptr, nullptr).x;
}

void Draw(ImGuiMCP::ImDrawList* draw, const Text& t, float x, float y, ImGuiMCP::ImU32 color, const char* s)
{
    if (t.font) {
        ImGuiMCP::ImDrawListManager::AddText(draw, t.font, t.size, ImGuiMCP::ImVec2{ x, y }, color, s);
    } else {
        ImGuiMCP::ImDrawListManager::AddText(draw, ImGuiMCP::ImVec2{ x, y }, color, s);
    }
}

// The left edge of something `width` wide whose left edge, center or right edge (per align) sits
// at anchorX, kept on screen with `margin` to spare.
float LeftEdge(float anchorX, float width, HudAlign align, float screenW, float margin = 0.0f)
{
    float left = anchorX - width;
    if (align == HudAlign::Left) left = anchorX;
    else if (align == HudAlign::Center) left = anchorX - 0.5f * width;
    return std::clamp(left, margin, std::max(margin, screenW - width - margin));
}

// A dot and a word; the element's x is where it lines up (per its alignment), y its top.
void DrawIndicator(ImGuiMCP::ImDrawList* draw, float w, float h, const HudElement& e, const char* label, ImGuiMCP::ImU32 dot)
{
    const Text t = TextAt(e.scale);
    const float radius = 0.3f * t.size;
    const float gap = 0.45f * t.size;
    const float width = 2.0f * radius + gap + Width(t, label);
    const float left = LeftEdge(w * e.x, width, e.align, w);
    const float top = h * e.y;
    ImGuiMCP::ImDrawListManager::AddCircleFilled(draw, ImGuiMCP::ImVec2{ left + radius, top + 0.5f * t.size }, radius, dot, 12);
    Draw(draw, t, left + 2.0f * radius + gap, top, Rgba(230, 230, 230, 0.75f), label);
}

// The text on a dark backing; the element's x is where the text lines up (per its alignment),
// y its top.
void DrawLine(ImGuiMCP::ImDrawList* draw, float w, float h, const HudElement& e, const std::string& text, bool ok, float alpha)
{
    const Text t = TextAt(e.scale);
    const float padX = 0.6f * t.size;
    const float padY = 0.25f * t.size;
    const float textW = Width(t, text.c_str());
    const float x = LeftEdge(w * e.x, textW, e.align, w, padX);
    const float top = h * e.y;
    ImGuiMCP::ImDrawListManager::AddRectFilled(draw, ImGuiMCP::ImVec2{ x - padX, top - padY },
                                              ImGuiMCP::ImVec2{ x + textW + padX, top + t.size + padY },
                                              Rgba(0, 0, 0, 0.45f * alpha), 0.3f * t.size, 0);
    const auto color = ok ? Rgba(235, 225, 200, alpha) : Rgba(240, 150, 130, alpha);
    Draw(draw, t, x, top, color, text.c_str());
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
    const bool preview = SteadySeconds() < g_previewUntil.load();
    // Like the game's own HUD: nothing on the main menu or loading screens (the settings page's
    // preview still shows where the elements sit).
    if (c.HudHidden() && !preview) return;

    if (hud.indicator.show && (c.GetSettings().voiceEnabled || preview)) {
        const char* label = "Listening";
        ImGuiMCP::ImU32 dot = Rgba(80, 200, 120, 0.9f);
        if (c.Muted()) {
            label = "Muted";
            dot = Rgba(200, 80, 80, 0.9f);
        } else if (c.Exec().ListeningPaused()) {
            label = "Paused";
            dot = Rgba(200, 170, 60, 0.9f);
        } else if (c.GetSettings().mode == ListenMode::PushToTalk && c.GetSettings().pushToTalkToggle) {
            label = c.PushToTalkHeld() ? "Listening" : "Listening off";
            dot = c.PushToTalkHeld() ? Rgba(80, 200, 120, 0.95f) : Rgba(150, 150, 150, 0.6f);
        } else if (c.GetSettings().mode == ListenMode::PushToTalk) {
            label = c.PushToTalkHeld() ? "Push-to-talk" : "Push-to-talk (released)";
            dot = c.PushToTalkHeld() ? Rgba(80, 200, 120, 0.95f) : Rgba(150, 150, 150, 0.6f);
        } else if (!c.ListeningActive()) {
            label = "Not listening";
            dot = Rgba(150, 150, 150, 0.6f);
        }
        if (const auto mic = c.MicProblem(); !mic.empty()) {
            // Windows or the headset has the microphone muted: Tinvaak hears only silence.
            label = mic.starts_with("muted") ? "Mic muted" : "No mic sound";
            dot = Rgba(200, 80, 80, 0.9f);
        }
        if (c.Listener().GetState() != Supervisor::State::Ready) {
            label = "Listener starting";
            dot = Rgba(150, 150, 150, 0.6f);
            if (c.Listener().GetState() == Supervisor::State::Failed) {
                label = "Listener stopped";
                dot = Rgba(200, 80, 80, 0.9f);
            }
        }
        DrawIndicator(draw, w, h, hud.indicator, label, dot);
    }
    const auto state = c.Hud();
    if (hud.line.show || state.sticky) {  // Teach prompts show even with the result line off
        const double age = SteadySeconds() - state.shownAt;
        if (!state.line.empty() && (state.sticky || age < hud.fadeSec + 0.5)) {
            const float alpha = state.sticky || age < hud.fadeSec ? 1.0f : static_cast<float>(1.0 - (age - hud.fadeSec) / 0.5);
            DrawLine(draw, w, h, hud.line, state.line, state.ok, alpha);
        } else if (preview) {
            DrawLine(draw, w, h, hud.line, kSampleLine, true, 1.0f);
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

void Preview() { g_previewUntil = SteadySeconds() + 0.5; }

void Show(const std::string& text, bool)
{
    if (g_overlay) {
        return;  // drawn by Render()
    }
    RE::SendHUDMessage::ShowHUDMessage(text.c_str(), nullptr, true);
}

}  // namespace tvk::plugin::Hud
