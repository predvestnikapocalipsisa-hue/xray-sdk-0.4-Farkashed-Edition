#pragma once
#include "imgui.h"
#include "imgui_internal.h"
#include "ModernUI.h"
#include <cstdio>
#include <algorithm>

// Pages of settings: cards with rows, the name and a hint on the left, the control on the right.
//   SettingsUI::PageHeader("Layout", "Size and shape of the interface");
//   if (SettingsUI::BeginCard("shape", "Shape", "Panel")) {
//       SettingsUI::Row("Rounding", "Corners of panels and controls");
//       changed |= ImGui::SliderFloat("##rounding", &value, 0.f, 14.f);
//       SettingsUI::RowEnd();
//   }
//   SettingsUI::EndCard();
namespace SettingsUI
{
inline float Dpi() { return ImGui::GetIO().FontGlobalScale > 0.f ? ImGui::GetIO().FontGlobalScale : 1.f; }

struct CardState
{
    ImDrawListSplitter split;
    ImDrawList* draw = nullptr;
    ImVec2 min;
    float width = 0.f, pad = 0.f;
    int rows = 0;
    // The row being laid out
    float rowTop = 0.f, labelBottom = 0.f;
    bool open = false;
};

inline CardState& Card()
{
    static CardState state;
    return state;
}

inline float InnerWidth() { const CardState& c = Card(); return c.open ? c.width - c.pad * 2.f : ImGui::GetContentRegionAvail().x; }
inline float InnerLeft() { const CardState& c = Card(); return c.open ? c.min.x + c.pad : ImGui::GetCursorScreenPos().x; }

// The title of a page with a line of explanation
inline void PageHeader(const char* title, const char* text = nullptr)
{
    const float dpi = Dpi();
    ImGui::PushFont(ModernUI::BoldFont());
    ImGui::SetWindowFontScale(1.25f);
    ImGui::TextUnformatted(title);
    ImGui::SetWindowFontScale(1.f);
    ImGui::PopFont();
    if (text)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(0, 8.f * dpi));
}

// A rounded surface holding rows. Always call EndCard().
inline bool BeginCard(const char* id, const char* title = nullptr, const char* icon = nullptr, const char* subtitle = nullptr)
{
    CardState& c = Card();
    IM_ASSERT(!c.open && "SettingsUI cards do not nest");
    const float dpi = Dpi();
    ImGui::PushID(id);
    c.open = true;
    c.rows = 0;
    c.pad = 14.f * dpi;
    c.draw = ImGui::GetWindowDrawList();
    c.split.Split(c.draw, 2);
    c.split.SetCurrentChannel(c.draw, 1);
    c.min = ImGui::GetCursorScreenPos();
    c.width = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorScreenPos(ImVec2(c.min.x + c.pad, c.min.y + c.pad));
    ImGui::BeginGroup();
    if (title)
    {
        const ImGuiStyle& style = ImGui::GetStyle();
        const float badge = 28.f * dpi;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        float textX = p.x;
        if (icon)
        {
            const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
            c.draw->AddRectFilled(p, ImVec2(p.x + badge, p.y + badge), ImGui::GetColorU32(ModernUI::Alpha(accent, .16f)), 8.f * dpi);
            const float size = 16.f * dpi;
            ModernUI::DrawPath(ModernUI::IconPath(icon), ImVec2(p.x + (badge - size) * .5f, p.y + (badge - size) * .5f), size,
                ImGui::GetColorU32(accent), c.draw);
            textX += badge + 10.f * dpi;
        }
        const float lines = subtitle ? ImGui::GetTextLineHeight() * 2.f + 1.f * dpi : ImGui::GetTextLineHeight();
        const float top = p.y + (icon ? (badge - lines) * .5f : 0.f);
        ImGui::SetCursorScreenPos(ImVec2(textX, top));
        ImGui::PushFont(ModernUI::BoldFont());
        ImGui::TextUnformatted(title);
        ImGui::PopFont();
        if (subtitle)
        {
            ImGui::SetCursorScreenPos(ImVec2(textX, ImGui::GetCursorScreenPos().y - style.ItemSpacing.y + 1.f * dpi));
            ImGui::TextDisabled("%s", subtitle);
        }
        const float bottom = (std::max)(p.y + (icon ? badge : 0.f), ImGui::GetCursorScreenPos().y - style.ItemSpacing.y);
        ImGui::SetCursorScreenPos(ImVec2(p.x, bottom + 12.f * dpi));
    }
    return true;
}

inline void EndCard()
{
    CardState& c = Card();
    if (!c.open) return;
    const float dpi = Dpi();
    ImGui::EndGroup();
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec2 max(c.min.x + c.width, ImGui::GetItemRectMax().y + c.pad);
    c.split.SetCurrentChannel(c.draw, 0);
    const float rounding = 12.f * dpi;
    ImVec4 surface = ModernUI::Mix(style.Colors[ImGuiCol_WindowBg], style.Colors[ImGuiCol_Text], .035f);
    surface.w = (std::max)(surface.w, .9f);
    c.draw->AddRectFilled(c.min, max, ImGui::GetColorU32(surface), rounding);
    c.draw->AddRect(c.min, max, ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_Text], .07f)), rounding);
    c.split.Merge(c.draw);
    c.open = false;
    ImGui::SetCursorScreenPos(ImVec2(c.min.x, max.y));
    ImGui::Dummy(ImVec2(c.width, 10.f * dpi));
    ImGui::PopID();
}

inline float SwitchWidth() { return 38.f * Dpi(); }

// The width from the cursor to the right edge of the card: -FLT_MIN would reach the edge of the window
inline float Rest() { return (std::max)(1.f, InnerLeft() + InnerWidth() - ImGui::GetCursorScreenPos().x); }

// The name and the hint of a setting; the control follows on the same row, right-aligned.
// controlWidth 0: a part of the card. The next item gets the width; several items go into one group.
inline void Row(const char* label, const char* hint = nullptr, float controlWidth = 0.f)
{
    CardState& c = Card();
    const float dpi = Dpi(), width = InnerWidth(), left = InnerLeft();
    const float control = controlWidth > 0.f ? controlWidth : (std::max)(160.f * dpi, width * .46f);
    const float gap = 16.f * dpi;
    const ImGuiStyle& style = ImGui::GetStyle();
    float y = ImGui::GetCursorScreenPos().y;
    if (c.open && c.rows > 0)
    {
        // A hairline between rows
        c.draw->AddLine(ImVec2(left, y - 5.f * dpi), ImVec2(left + width, y - 5.f * dpi),
            ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_Text], .06f)), 1.f);
        y += 4.f * dpi;
    }
    ++c.rows;
    c.rowTop = y;
    const float textWidth = (std::max)(60.f * dpi, width - control - gap);
    ImGui::SetCursorScreenPos(ImVec2(left, y));
    ImGui::PushTextWrapPos(left + textWidth - ImGui::GetWindowPos().x);
    ImGui::TextUnformatted(label);
    float bottom = ImGui::GetItemRectMax().y;
    if (hint && *hint)
    {
        ImGui::SetCursorScreenPos(ImVec2(left, bottom + 1.f * dpi));
        ImGui::PushStyleColor(ImGuiCol_Text, style.Colors[ImGuiCol_TextDisabled]);
        ImGui::TextUnformatted(hint);
        ImGui::PopStyleColor();
        bottom = ImGui::GetItemRectMax().y;
    }
    ImGui::PopTextWrapPos();
    c.labelBottom = bottom;
    // Controls are centred on the name: one control line against the first text line
    const float frame = ImGui::GetFrameHeight();
    const float controlTop = (std::max)(y, y + (ImGui::GetTextLineHeight() - frame) * .5f + (hint ? (bottom - y - ImGui::GetTextLineHeight()) * .5f : 0.f));
    ImGui::SetCursorScreenPos(ImVec2(left + width - control, controlTop));
    ImGui::BeginGroup();
    ImGui::SetNextItemWidth(control);
    ImGui::PushItemWidth(control);
}

inline void RowEnd()
{
    CardState& c = Card();
    const float dpi = Dpi();
    ImGui::PopItemWidth();
    ImGui::EndGroup();
    const float bottom = (std::max)(c.labelBottom, ImGui::GetItemRectMax().y);
    ImGui::SetCursorScreenPos(ImVec2(InnerLeft(), bottom + 10.f * dpi));
}

// Text in the place of a control, and a full-width note under the rows
inline void Note(const char* text, bool accent = false)
{
    const ImGuiStyle& style = ImGui::GetStyle();
    ImGui::SetCursorScreenPos(ImVec2(InnerLeft(), ImGui::GetCursorScreenPos().y));
    ImGui::PushTextWrapPos(InnerLeft() + InnerWidth() - ImGui::GetWindowPos().x);
    ImGui::PushStyleColor(ImGuiCol_Text, accent ? style.Colors[ImGuiCol_CheckMark] : style.Colors[ImGuiCol_TextDisabled]);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
}

// An on/off switch with a sliding knob
inline bool Switch(const char* id, bool* value)
{
    const float dpi = Dpi(), w = SwitchWidth(), h = 20.f * dpi, frame = ImGui::GetFrameHeight();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(id, ImVec2(w, (std::max)(h, frame)));
    if (pressed) *value = !*value;
    const ImGuiStyle& style = ImGui::GetStyle();
    ImGuiStorage* storage = ImGui::GetStateStorage();
    const ImGuiID key = ImGui::GetItemID();
    const float on = ModernUI::AnimateState(storage, key ^ 0x5A17C4u, *value, 16.f);
    const float over = ModernUI::AnimateState(storage, key ^ 0x51AD9C33u, ImGui::IsItemHovered(), 16.f);
    const float held = ModernUI::AnimateState(storage, key ^ 0x7E11D00Du, ImGui::IsItemActive(), 24.f);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 min(at.x, at.y + ((std::max)(h, frame) - h) * .5f), max(min.x + w, min.y + h);
    const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
    const ImVec4 offTrack = ModernUI::Mix(style.Colors[ImGuiCol_FrameBg], style.Colors[ImGuiCol_FrameBgHovered], over);
    draw->AddRectFilled(min, max, ImGui::GetColorU32(ModernUI::Mix(offTrack, accent, on)), h * .5f);
    draw->AddRect(min, max, ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_Text], .10f * (1.f - on))), h * .5f);
    const float r = h * .5f - 3.f * dpi, stretch = held * 4.f * dpi;
    const float x0 = min.x + h * .5f, x1 = max.x - h * .5f, cx = x0 + (x1 - x0) * ModernUI::EaseOut(on);
    const ImVec4 knob = ModernUI::Mix(ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], .5f + .5f * over),
        ModernUI::Contrast(accent), on);
    const ImVec2 center(cx, (min.y + max.y) * .5f);
    draw->AddCircleFilled(ImVec2(center.x, center.y + 1.f * dpi), r + .5f * dpi, IM_COL32(0, 0, 0, 50), 20);
    draw->AddRectFilled(ImVec2(center.x - r - stretch * (1.f - on), center.y - r), ImVec2(center.x + r + stretch * on, center.y + r),
        ImGui::GetColorU32(knob), r);
    if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible)
        draw->AddRect(ImVec2(min.x - 2.f, min.y - 2.f), ImVec2(max.x + 2.f, max.y + 2.f), ImGui::GetColorU32(ImGuiCol_NavHighlight), h * .5f + 2.f);
    return pressed;
}

// One of several choices; the selection slides. value -1: none of them (a custom setting).
inline bool Segmented(const char* id, int* value, const char* const* items, int count, float width = 0.f)
{
    const float dpi = Dpi();
    if (width <= 0.f) width = ImGui::CalcItemWidth();
    const float h = ImGui::GetFrameHeight() + 2.f * dpi, pad = 3.f * dpi;
    ImGui::PushID(id);
    const ImVec2 min = ImGui::GetCursorScreenPos(), max(min.x + width, min.y + h);
    ImGui::Dummy(ImVec2(width, h));
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImGuiStyle& style = ImGui::GetStyle();
    const float rounding = (std::min)(style.FrameRounding + 2.f * dpi, h * .5f);
    draw->AddRectFilled(min, max, ImGui::GetColorU32(ImGuiCol_FrameBg), rounding);
    const float segment = (width - pad * 2.f) / count;
    ImGuiStorage* storage = ImGui::GetStateStorage();
    const ImGuiID key = ImGui::GetID("thumb");
    const float target = *value >= 0 ? float(*value) : -1.f;
    float at = storage->GetFloat(key, target);
    if (target >= 0.f) at = at < 0.f ? target : ModernUI::Step(at, target, 18.f);
    storage->SetFloat(key, target >= 0.f ? at : -1.f);
    const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
    if (target >= 0.f)
    {
        const ImVec2 a(min.x + pad + segment * at, min.y + pad), b(a.x + segment, max.y - pad);
        draw->AddRectFilled(a, b, ImGui::GetColorU32(ModernUI::Alpha(accent, .9f)), rounding - pad * .5f);
    }
    bool changed = false;
    for (int i = 0; i < count; ++i)
    {
        const ImVec2 a(min.x + pad + segment * i, min.y + pad), b(a.x + segment, max.y - pad);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##segment", ImVec2((std::max)(segment, 1.f), b.y - a.y)) && *value != i) { *value = i; changed = true; }
        const float over = ModernUI::AnimateState(storage, ImGui::GetItemID() ^ 0x51AD9C33u, ImGui::IsItemHovered());
        const bool selected = *value == i;
        if (!selected && over > 0.f)
            draw->AddRectFilled(a, b, ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_ButtonHovered], over * .7f)), rounding - pad * .5f);
        const char* text = ModernUI::DisplayText(items[i]);
        const ImVec2 size = ImGui::CalcTextSize(text);
        const ImVec4 ink = selected ? ModernUI::Contrast(accent) : ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], .5f + .5f * over);
        draw->PushClipRect(a, b, true);
        draw->AddText(ImVec2(floorf((a.x + b.x - size.x) * .5f), floorf((a.y + b.y - size.y) * .5f)), ImGui::GetColorU32(ink), text);
        draw->PopClipRect();
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(ImVec2(min.x, max.y));
    ImGui::Dummy(ImVec2(0, 0));
    ImGui::PopID();
    return changed;
}

// A wide swatch with the hex code; a click opens the picker
inline bool ColorField(const char* id, float color[4], float width = 0.f)
{
    const float dpi = Dpi();
    if (width <= 0.f) width = ImGui::CalcItemWidth();
    ImGui::PushID(id);
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const float h = ImGui::GetFrameHeight();
    const bool open = ImGui::InvisibleButton("##swatch", ImVec2(width, h));
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 max = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImGuiStyle& style = ImGui::GetStyle();
    const float rounding = style.FrameRounding;
    const ImVec4 value(color[0], color[1], color[2], color[3]);
    // Transparency shows over a checkerboard
    if (color[3] < 1.f)
        ImGui::RenderColorRectWithAlphaCheckerboard(draw, min, max, ImGui::GetColorU32(ImVec4(color[0], color[1], color[2], 1.f)),
            8.f * dpi, ImVec2(0, 0), rounding);
    draw->AddRectFilled(min, max, ImGui::ColorConvertFloat4ToU32(value), rounding);
    const float over = ModernUI::AnimateState(ImGui::GetStateStorage(), ImGui::GetItemID() ^ 0x51AD9C33u, hovered);
    draw->AddRect(min, max, ImGui::GetColorU32(ModernUI::Mix(ModernUI::Alpha(style.Colors[ImGuiCol_Text], .18f), style.Colors[ImGuiCol_CheckMark], over)),
        rounding, 0, 1.f + over);
    char hex[16];
    snprintf(hex, sizeof(hex), "#%02X%02X%02X", int(color[0] * 255.f + .5f), int(color[1] * 255.f + .5f), int(color[2] * 255.f + .5f));
    const ImVec4 ink = ModernUI::Contrast(ImVec4(color[0], color[1], color[2], 1.f));
    draw->AddText(ImVec2(min.x + 9.f * dpi, floorf((min.y + max.y - ImGui::GetFontSize()) * .5f)), ImGui::GetColorU32(ModernUI::Alpha(ink, .85f)), hex);
    if (color[3] < .995f)
    {
        char alpha[16];
        snprintf(alpha, sizeof(alpha), "%d%%", int(color[3] * 100.f + .5f));
        const float aw = ImGui::CalcTextSize(alpha).x;
        draw->AddText(ImVec2(max.x - aw - 9.f * dpi, floorf((min.y + max.y - ImGui::GetFontSize()) * .5f)), ImGui::GetColorU32(ModernUI::Alpha(ink, .65f)), alpha);
    }
    if (open) ImGui::OpenPopup("##picker");
    bool changed = false;
    ImGui::SetNextWindowPos(ImVec2(min.x, max.y + 6.f * dpi), ImGuiCond_Appearing);
    if (ImGui::BeginPopup("##picker"))
    {
        ImGui::SetNextItemWidth(220.f * dpi);
        changed = ImGui::ColorPicker4("##pick", color, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf |
            ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_NoSidePreview);
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return changed;
}

// A button in the accent color: the main action of a card
inline bool PrimaryButton(const char* label, const ImVec2& size = ImVec2(0, 0))
{
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
    ImGui::PushStyleColor(ImGuiCol_Button, ModernUI::Alpha(accent, .85f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, accent);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ModernUI::Mix(accent, ImVec4(0, 0, 0, 1), .2f));
    ImGui::PushStyleColor(ImGuiCol_Text, ModernUI::Contrast(accent));
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor(4);
    return pressed;
}
}
