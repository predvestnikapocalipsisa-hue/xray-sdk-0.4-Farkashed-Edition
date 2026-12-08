#pragma once
#include "imgui.h"
#include "ModernUI.h"
#include "SDKBackdrop.h"
#include <cfloat>
#include <cmath>

// Modal windows of the launcher and editors with the look of the loading window and dialogs.
// Sizes are not in pixels, they are multiplied by the scale.
namespace SDKUI
{
    inline float TextWidth(const char* text, float size) { return ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.f, ModernUI::DisplayText(text)).x; }

    inline void Text(const ImVec2& pos, float size, const ImVec4& color, float alpha, const char* text, const ImVec4* clip = nullptr)
    {
        ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), size, ImVec2(std::floor(pos.x), std::floor(pos.y)),
            SDKBackdrop::Color(color, alpha), ModernUI::DisplayText(text), nullptr, 0.f, clip);
    }

    class Panel
    {
        SDKBackdrop::Embers embers;
        ImVec2 light = ImVec2(.5f, .3f); // in parts of the window
        double opened = 0.;
        ImDrawListFlags savedFlags = 0;

    public:
        ImVec2 min, max, size;
        ImVec4 base, ink, accent;
        float s = 1.f, rounding = 0.f, breath = .5f;
        float elapsed = 0.f; // since the window was opened
        float time = 0.f;    // 0 without motion
        bool motion = true;

        // 0..1, elements of the window come one after another
        float Appear(float delay) const
        {
            if (!motion) return 1.f;
            const float t = (elapsed - delay) / .5f;
            return ModernUI::EaseOut(t < 0.f ? 0.f : t > 1.f ? 1.f : t);
        }

        // The window has exactly this size: there is nothing to scroll. It is never larger than the main window.
        // After true call End().
        bool Begin(const char* name, float width, float height, float scale)
        {
            const ImGuiViewport* viewport = ImGui::GetMainViewport();
            const float fitX = viewport->Size.x / (width + 40.f), fitY = viewport->Size.y / (height + 40.f);
            s = fitX < fitY ? fitX : fitY;
            s = s > scale ? scale : s < .1f ? .1f : s;
            size = ImVec2(std::floor(width * s), std::floor(height * s));
            const ImVec2 center = viewport->GetCenter();
            ImGui::SetNextWindowPos(ImVec2(std::floor(center.x - size.x * .5f), std::floor(center.y - size.y * .5f)));
            ImGui::SetNextWindowSize(size);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
            const bool visible = ImGui::BeginPopupModal(name, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings);
            ImGui::PopStyleVar(2);
            if (!visible) return false;
            if (ImGui::IsWindowAppearing())
            {
                opened = ImGui::GetTime();
                light = ImVec2(.5f, .3f);
            }
            const ImGuiStyle& style = ImGui::GetStyle();
            motion = style.MotionSpeed > 0.f;
            elapsed = float(ImGui::GetTime() - opened);
            time = motion ? elapsed : 0.f;
            breath = motion ? .5f + .5f * std::sin(time * 1.7f) : .5f;
            min = ImGui::GetWindowPos();
            max = ImVec2(min.x + size.x, min.y + size.y);
            rounding = 14.f * s;
            ink = style.Colors[ImGuiCol_Text];
            accent = style.Colors[ImGuiCol_CheckMark];
            base = SDKBackdrop::Mix(style.Colors[ImGuiCol_WindowBg], ink, .02f);
            base.w = 1.f;
            ImDrawList* draw = ImGui::GetWindowDrawList();
            savedFlags = draw->Flags;
            draw->Flags |= ImDrawListFlags_AntiAliasedLines | ImDrawListFlags_AntiAliasedFill;
            // Liquid glass: what is behind the window is copied before the shadow darkens it
            const bool glass = style.LiquidGlass > 0.f;
            if (glass)
                ModernUI::GlassCapture(draw);
            draw->PushClipRectFullScreen();
            SDKBackdrop::Shadow(draw, min, max, rounding, 24.f * s, 1.f);
            draw->PopClipRect();
            if (glass)
                ModernUI::GlassSurface(draw, min, max, rounding, ImDrawFlags_RoundCornersAll, SDKBackdrop::Color(base), style.LiquidGlass,
                    ImGui::GetWindowViewport()->Pos, ImGui::GetWindowViewport()->Size);
            else
                draw->AddRectFilled(min, max, SDKBackdrop::Color(base), rounding);
            return true;
        }

        // The light follows the cursor, without it the light wanders around its place
        void Background(const ImVec4& color, float radius, size_t sparks, float restX = .5f, float restY = .3f)
        {
            const ImGuiIO& io = ImGui::GetIO();
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const SDKBackdrop::Shape shape = { min, max, rounding };
            const bool inside = motion && io.MousePos.x >= min.x && io.MousePos.y >= min.y && io.MousePos.x < max.x && io.MousePos.y < max.y;
            const ImVec2 wanted = inside ? ImVec2((io.MousePos.x - min.x) / size.x, (io.MousePos.y - min.y) / size.y) :
                ImVec2(restX + .18f * std::sin(time * .5f), restY + .06f * std::cos(time * .37f));
            light = ImVec2(ModernUI::Step(light.x, wanted.x, 4.f), ModernUI::Step(light.y, wanted.y, 4.f));
            SDKBackdrop::Glow(draw, ImVec2(min.x + light.x * size.x, min.y + light.y * size.y), (radius + 16.f * breath) * s, color, .20f + .04f * breath, &shape);
            SDKBackdrop::Horizon(draw, shape, min.y + size.y * .45f, color, .16f);
            if (motion) embers.Draw(draw, min, max, time, io.DeltaTime < .05f ? io.DeltaTime : .05f, s, color, 1.f, sparks, rounding);
        }

        // Badge and name at the top, true when the cross is pressed
        bool Caption(const char* title, bool closable)
        {
            SDKBackdrop::Badge(ImGui::GetWindowDrawList(), ImVec2(min.x + 26.f * s, min.y + 24.f * s), 9.f * s, time * 1.6f, SDKBackdrop::Color(accent));
            const float x = min.x + 44.f * s, y = min.y + 16.f * s;
            Text(ImVec2(x, y), 15.f * s, ink, 1.f, "X-RAY SDK");
            Text(ImVec2(x + TextWidth("X-RAY SDK", 15.f * s) + 10.f * s, y), 15.f * s, ink, .5f, title);
            if (!closable) return false;
            const float tool = 28.f * s;
            ImGui::SetCursorScreenPos(ImVec2(max.x - 12.f * s - tool, min.y + 10.f * s));
            return ModernUI::IconButton("##close panel", "Close", tool);
        }

        // Returns the upper edge of the footer
        float Footer(float height)
        {
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const float y = std::floor(max.y - height * s);
            draw->AddRectFilled(ImVec2(min.x, y), max, SDKBackdrop::Color(ImVec4(0, 0, 0, 1), .18f), rounding, ImDrawFlags_RoundCornersBottom);
            draw->AddLine(ImVec2(min.x, y), ImVec2(max.x, y), SDKBackdrop::Color(ink, .08f));
            return y;
        }

        void End(const ImVec4& border)
        {
            ImDrawList* draw = ImGui::GetWindowDrawList();
            draw->AddRect(ImVec2(min.x + .5f, min.y + .5f), ImVec2(max.x - .5f, max.y - .5f), SDKBackdrop::Color(border, .5f + .15f * breath), rounding, 0, 1.3f * s);
            draw->Flags = savedFlags;
            ImGui::EndPopup();
        }

        bool Button(const char* label, const char* icon, const ImVec2& pos, const ImVec2& area, bool primary = false, float appear = 1.f) const
        {
            using SDKBackdrop::Color;
            ImGui::SetCursorScreenPos(pos);
            const bool clicked = ImGui::InvisibleButton(label, area);
            const ImGuiID id = ImGui::GetID(label);
            ImGuiStorage* storage = ImGui::GetStateStorage();
            const float over = ModernUI::AnimateState(storage, id ^ 0x51AD9C33u, ImGui::IsItemHovered());
            const float down = ModernUI::AnimateState(storage, id ^ 0x2C6B15F7u, ImGui::IsItemActive(), 26.f);
            const float ring = ModernUI::AnimateState(storage, id ^ 0x77E10B29u, ImGui::IsItemFocused() && ImGui::GetIO().NavVisible, 14.f);
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const float corner = 9.f * s, sink = down * s, shift = (1.f - appear) * 22.f * s;
            const ImVec2 a(pos.x + sink + shift, pos.y + sink), b(pos.x + area.x - sink + shift, pos.y + area.y - sink);
            ImVec4 caption = ink;
            if (primary)
            {
                ImVec4 fill = SDKBackdrop::Mix(SDKBackdrop::Mix(accent, ImVec4(1, 1, 1, 1), over * .13f), ImVec4(0, 0, 0, 1), down * .18f);
                fill.w = 1.f;
                caption = SDKBackdrop::Contrast(accent);
                if (over > 0.f) SDKBackdrop::Shadow(draw, a, b, corner, 8.f * s, over * appear);
                draw->AddRectFilled(a, b, Color(fill, appear), corner);
            }
            else
            {
                draw->AddRectFilled(a, b, Color(SDKBackdrop::Mix(base, ink, .07f), .85f * appear), corner);
                if (over > .01f)
                {
                    const SDKBackdrop::Shape shape = { a, b, corner };
                    SDKBackdrop::Glow(draw, ImGui::GetIO().MousePos, 90.f * s, accent, .34f * over * appear, &shape);
                }
                draw->AddRect(a, b, Color(SDKBackdrop::Mix(ink, accent, over), (.12f + .5f * over) * appear), corner);
            }
            if (ring > 0.f)
                draw->AddRect(ImVec2(a.x - 3.f * s, a.y - 3.f * s), ImVec2(b.x + 3.f * s, b.y + 3.f * s), Color(accent, ring * .55f), corner + 3.f * s, 0, 1.5f * s);
            const float textSize = 15.f * s, glyph = 16.f * s;
            float x = icon ? a.x + 14.f * s : (a.x + b.x - TextWidth(label, textSize)) * .5f;
            if (icon)
            {
                ModernUI::DrawPath(ModernUI::IconPath(icon), ImVec2(x, (a.y + b.y - glyph) * .5f), glyph,
                    Color(SDKBackdrop::Mix(caption, accent, primary ? 0.f : over), appear), draw);
                x += glyph + 10.f * s;
            }
            Text(ImVec2(x, (a.y + b.y - textSize) * .5f), textSize, caption, appear, label);
            return clicked;
        }

        // Bar with a running highlight, it runs from side to side while the length of the work is unknown
        void Progress(const ImVec2& pos, float length, float fraction, bool measured) const
        {
            using SDKBackdrop::Color;
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const float h = 8.f * s;
            const ImVec2 finish(pos.x + length, pos.y + h);
            draw->AddRectFilled(pos, finish, Color(SDKBackdrop::Mix(base, ink, .13f)), h * .5f);
            float left = pos.x, right;
            if (measured)
            {
                fraction = fraction < 0.f ? 0.f : fraction > 1.f ? 1.f : fraction;
                right = left + length * fraction;
                if (right < left + h) right = left + h;
            }
            else
            {
                // An indicator of activity has to move even without other animation
                const float run = std::fmod(elapsed * .65f, 1.f) * 1.4f - .2f;
                left = pos.x + length * (run - .2f);
                right = pos.x + length * (run + .2f);
                if (left < pos.x) left = pos.x;
                if (right > finish.x) right = finish.x;
                if (right - left < h) return;
            }
            SDKBackdrop::Glow(draw, ImVec2(measured ? right : (left + right) * .5f, pos.y + h * .5f), 22.f * s, accent, .5f);
            draw->AddRectFilled(ImVec2(left, pos.y), ImVec2(right, finish.y), Color(accent), h * .5f);
            if (!measured || !motion || right - left < h * 2.f) return;
            const float run = std::fmod(time * .7f, 1.f) * 1.5f - .25f, center = left + (right - left) * run, half = 46.f * s;
            draw->PushClipRect(ImVec2(left + h * .5f, pos.y), ImVec2(right - h * .5f, finish.y), true);
            const ImU32 none = Color(ImVec4(1, 1, 1, 1), 0.f), bright = Color(ImVec4(1, 1, 1, 1), .38f);
            draw->AddRectFilledMultiColor(ImVec2(center - half, pos.y), ImVec2(center, finish.y), none, bright, bright, none);
            draw->AddRectFilledMultiColor(ImVec2(center, pos.y), ImVec2(center + half, finish.y), bright, none, none, bright);
            draw->PopClipRect();
        }
    };
}
