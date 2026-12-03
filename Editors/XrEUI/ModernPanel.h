#pragma once
#include "ModernUI.h"
#include "imgui_internal.h"

// Widgets of the tool panels: sections, actions, switches and segmented selectors.
// Every list of functions in the editors is built from them, so the panels look and behave alike.
// Nothing is allocated per frame; a section at rest costs no more than plain items.
namespace ModernUI
{
namespace Panel
{
inline float Dpi() { return ImGui::GetIO().FontGlobalScale; }
inline float Max(float a, float b) { return a > b ? a : b; }

// ---------------------------------------------------------------------------------------------
// Sections. if (BeginSection(...)) { ...; EndSection(); } - like TreeNode/TreePop.
// While the section opens or closes its body is clipped to an animated height; there is no child
// window, so the ids and the state of the items inside do not change during the animation.
struct SectionFrame
{
    ImGuiID heightKey;
    float start, shown, phase, maxY;
    bool animated;
};

inline ImVector<SectionFrame>& SectionStack()
{
    static ImVector<SectionFrame> stack;
    return stack;
}

// forceOpen: shown open without changing the state, e.g. while a search is typed
inline bool BeginSection(const char* name, const char* icon = nullptr, const char* note = nullptr, bool defaultOpen = true, bool forceOpen = false)
{
    const float dpi = Dpi(), height = 26.f * dpi, font = ImGui::GetFontSize();
    const ImGuiStyle& style = ImGui::GetStyle();
    ImGuiStorage* storage = ImGui::GetStateStorage();
    ImGui::PushID(name);
    const ImGuiID openKey = ImGui::GetID("##open");
    bool open = storage->GetBool(openKey, defaultOpen);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    if (ImGui::InvisibleButton("##header", ImVec2(width > 1.f ? width : 1.f, height)) && !forceOpen)
        storage->SetBool(openKey, open = !open);
    open = open || forceOpen;
    const bool hovered = ImGui::IsItemHovered();
    const float over = AnimateState(storage, ImGui::GetID("##over"), hovered);
    const float phase = Animate(storage, ImGui::GetID("##phase"), open ? 1.f : 0.f, 15.f);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 end(p.x + width, p.y + height);
    const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
    if (over > 0.f)
        draw->AddRectFilled(p, end, ImGui::GetColorU32(Alpha(style.Colors[ImGuiCol_FrameBgHovered], over)), style.FrameRounding);
    // A hairline under the header, the accent part grows while the section is open
    draw->AddLine(ImVec2(p.x, end.y - .5f), ImVec2(end.x, end.y - .5f), ImGui::GetColorU32(ImGuiCol_Border, .7f));
    if (phase > 0.f)
        draw->AddLine(ImVec2(p.x, end.y - .5f), ImVec2(p.x + width * .25f * EaseOut(phase), end.y - .5f), ImGui::GetColorU32(Alpha(accent, .8f * phase)), 1.5f);
    const float y = std::floor(p.y + (height - font) * .5f);
    float x = p.x + 4.f * dpi;
    if (const char* path = icon ? IconPath(icon) : nullptr)
    {
        const float size = font * .95f;
        DrawPath(path, ImVec2(x, p.y + (height - size) * .5f), size, ImGui::GetColorU32(Mix(Alpha(accent, .75f), accent, over)), draw);
        x += size + 7.f * dpi;
    }
    const char* label_end = ImGui::FindRenderedTextEnd(name);
    draw->AddText(BoldFont(), font, ImVec2(x, y), ImGui::GetColorU32(Mix(Mix(style.Colors[ImGuiCol_Text], style.Colors[ImGuiCol_TextDisabled], .25f), style.Colors[ImGuiCol_Text], Max(over, phase))), name, label_end);
    // The chevron is on the right, it turns while the section opens
    const float chevron = 3.5f * dpi;
    Chevron(draw, ImVec2(end.x - 10.f * dpi, p.y + height * .5f), chevron, 1.f - phase, ImGui::GetColorU32(Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], over)));
    if (note && note[0])
    {
        const ImVec2 size = ImGui::CalcTextSize(note);
        const float padX = 6.f * dpi, pillH = font + 2.f * dpi;
        const ImVec2 a(end.x - 22.f * dpi - size.x - padX * 2.f, p.y + (height - pillH) * .5f), b(end.x - 22.f * dpi, a.y + pillH);
        draw->AddRectFilled(a, b, ImGui::GetColorU32(ImGuiCol_FrameBg), pillH * .5f);
        draw->AddText(ImVec2(a.x + padX, std::floor(a.y + (pillH - size.y) * .5f)), ImGui::GetColorU32(ImGuiCol_TextDisabled), note);
    }
    ImGui::Dummy(ImVec2(0, 3.f * dpi));
    if (phase <= 0.f)
    {
        ImGui::PopID();
        ImGui::Dummy(ImVec2(0, 1.f * dpi));
        return false;
    }
    SectionFrame frame;
    frame.heightKey = ImGui::GetID("##height");
    frame.start = ImGui::GetCursorScreenPos().y;
    frame.phase = phase;
    frame.animated = phase < 1.f;
    frame.shown = 0.f;
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    frame.maxY = window->DC.CursorMaxPos.y;
    if (frame.animated)
    {
        const float full = storage->GetFloat(frame.heightKey, 0.f);
        frame.shown = std::floor(full * EaseOut(phase));
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, style.Alpha * phase);
        ImGui::PushClipRect(ImVec2(window->ClipRect.Min.x, frame.start), ImVec2(window->ClipRect.Max.x, frame.start + frame.shown), true);
    }
    SectionStack().push_back(frame);
    return true;
}

inline void EndSection()
{
    ImVector<SectionFrame>& stack = SectionStack();
    IM_ASSERT(stack.Size > 0 && "EndSection() without BeginSection()");
    const SectionFrame frame = stack.back();
    stack.pop_back();
    const float dpi = Dpi();
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    // Measured every frame: the content may change while the section is open
    const float full = ImGui::GetCursorScreenPos().y - frame.start;
    ImGui::GetStateStorage()->SetFloat(frame.heightKey, full);
    if (frame.animated)
    {
        ImGui::PopClipRect();
        ImGui::PopStyleVar();
        // The hidden part of the body must not make the window scroll
        window->DC.CursorMaxPos.y = frame.maxY;
        ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, frame.start + frame.shown));
    }
    ImGui::PopID();
    ImGui::Dummy(ImVec2(0, 4.f * dpi));
}

// ---------------------------------------------------------------------------------------------
// Rows. BeginRow(2); Action(...); Action(...); EndRow(); - the actions share the width equally.
// When the panel is narrow the row turns into a column.
struct RowState
{
    int columns = 0, index = 0;
    float width = 0.f, gap = 0.f;
};

inline RowState& Row()
{
    static RowState row;
    return row;
}

inline void BeginRow(int columns, float minCell = 92.f)
{
    RowState& row = Row();
    const float dpi = Dpi(), available = ImGui::GetContentRegionAvail().x;
    row.gap = 4.f * dpi;
    row.index = 0;
    while (columns > 1 && (available - row.gap * (columns - 1)) / columns < minCell * dpi)
        --columns;
    row.columns = columns < 1 ? 1 : columns;
    row.width = std::floor((available - row.gap * (row.columns - 1)) / row.columns);
}

inline void EndRow()
{
    Row().columns = 0;
    ImGui::Dummy(ImVec2(0, 1.f * Dpi()));
}

// Width of the next item of the row, the full width out of a row
inline float NextCell()
{
    RowState& row = Row();
    if (row.columns <= 0)
        return ImGui::GetContentRegionAvail().x;
    if (row.index % row.columns)
        ImGui::SameLine(0, row.gap);
    ++row.index;
    // The last cell takes the rest: no gap at the right edge from rounding
    return (row.index % row.columns) ? row.width : ImGui::GetContentRegionAvail().x;
}

// ---------------------------------------------------------------------------------------------
enum ActionKind
{
    Normal,
    Primary, // the main function of the section, filled with the accent
    Danger,  // destroys data, red when hovered
    Active   // a mode which is on now, e.g. painting
};

inline ImVec4 DangerColor() { return ImVec4(.90f, .30f, .28f, 1.f); }

// A function of the panel: icon and name. The full name and the hint are in the tooltip.
inline bool Action(const char* label, const char* icon = nullptr, const char* tip = nullptr, int kind = Normal, bool enabled = true)
{
    const float dpi = Dpi(), height = 28.f * dpi, font = ImGui::GetFontSize();
    const float width = NextCell();
    if (!enabled)
        ImGui::BeginDisabled();
    const bool pressed = ImGui::InvisibleButton(label, ImVec2(width > 1.f ? width : 1.f, height));
    const bool hovered = ImGui::IsItemHovered();
    ImGuiStorage* storage = ImGui::GetStateStorage();
    const ImGuiID id = ImGui::GetItemID();
    const float over = AnimateState(storage, id ^ 0x51AD9C33u, hovered);
    const float down = AnimateState(storage, id ^ 0x2C6B15F7u, ImGui::IsItemActive(), 26.f);
    const float on = AnimateState(storage, id ^ 0x19C7E2D5u, kind == Active, 12.f);
    const ImGuiID pulseKey = id ^ 0x6A09E667u;
    float pulse = storage->GetFloat(pulseKey, 0.f);
    if (pressed)
        pulse = 1.f;
    if (pulse > 0.f)
        storage->SetFloat(pulseKey, pulse = Step(pulse, 0.f, 6.f));
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec4 accent = kind == Danger ? DangerColor() : style.Colors[ImGuiCol_CheckMark];
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float sink = down * dpi;
    const ImVec2 a(ImGui::GetItemRectMin().x + sink, ImGui::GetItemRectMin().y + sink), b(ImGui::GetItemRectMax().x - sink, ImGui::GetItemRectMax().y - sink);
    const float rounding = style.FrameRounding;
    ImVec4 ink = Mix(Mix(style.Colors[ImGuiCol_Text], style.Colors[ImGuiCol_TextDisabled], .15f), style.Colors[ImGuiCol_Text], over);
    ImVec4 glyph = Mix(Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], .5f), accent, Max(over, on));
    if (kind == Primary)
    {
        ImVec4 fill = Mix(Mix(accent, ImVec4(1, 1, 1, 1), over * .12f), ImVec4(0, 0, 0, 1), down * .15f);
        fill.w = 1.f;
        draw->AddRectFilled(a, b, ImGui::GetColorU32(fill), rounding);
        ink = glyph = Contrast(accent);
    }
    else
    {
        draw->AddRectFilled(a, b, ImGui::GetColorU32(Mix(Alpha(style.Colors[ImGuiCol_Button], .55f), style.Colors[ImGuiCol_ButtonHovered], over)), rounding);
        if (on > 0.f)
            draw->AddRectFilled(a, b, ImGui::GetColorU32(Alpha(accent, .22f * on)), rounding);
        const float edge = .10f + .45f * Max(over, on);
        draw->AddRect(ImVec2(a.x + .5f, a.y + .5f), ImVec2(b.x - .5f, b.y - .5f), ImGui::GetColorU32(Mix(Alpha(style.Colors[ImGuiCol_Text], edge), Alpha(accent, edge), Max(over, on))), rounding);
        if (kind == Danger)
            ink = Mix(ink, accent, over);
    }
    if (pulse > 0.f)
    {
        const float grow = (1.f - pulse) * 4.f * dpi;
        draw->AddRect(ImVec2(a.x - grow, a.y - grow), ImVec2(b.x + grow, b.y + grow), ImGui::GetColorU32(Alpha(accent, pulse * .5f)), rounding + grow, 0, 1.5f);
    }
    if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible)
        draw->AddRect(a, b, ImGui::GetColorU32(ImGuiCol_NavHighlight), rounding, 0, 1.5f);
    const char* end = ImGui::FindRenderedTextEnd(label);
    const bool iconOnly = end == label;
    float x = a.x + 8.f * dpi;
    const char* path = IconPath(icon ? icon : "Action");
    const float size = 15.f * dpi * (1.f + .06f * over);
    if (path)
    {
        // Without a name the icon is in the middle
        const float left = iconOnly ? std::floor((a.x + b.x - size) * .5f) : x;
        DrawPath(path, ImVec2(left, (a.y + b.y - size) * .5f), size, ImGui::GetColorU32(glyph), draw);
        x += 15.f * dpi + 7.f * dpi;
    }
    if (kind == Active)
    {
        // A breathing dot says that the mode is on
        const float breath = style.MotionSpeed > 0.f ? .6f + .4f * std::sin(float(ImGui::GetTime()) * 4.f) : 1.f;
        draw->AddCircleFilled(ImVec2(b.x - 9.f * dpi, (a.y + b.y) * .5f), 3.f * dpi, ImGui::GetColorU32(Alpha(accent, on * breath)), 12);
    }
    const ImVec2 text = ImGui::CalcTextSize(label, end);
    const float right = b.x - (kind == Active ? 18.f : 6.f) * dpi;
    const bool cut = !iconOnly && x + text.x > right;
    if (!iconOnly)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ink);
        ImGui::RenderTextEllipsis(draw, ImVec2(x, std::floor((a.y + b.y - font) * .5f)), ImVec2(right, b.y), right, right, label, end, &text);
        ImGui::PopStyleColor();
    }
    if (hovered && (tip || cut))
    {
        ImGui::BeginTooltip();
        if (cut)
            ImGui::TextUnformatted(label, end);
        if (tip)
        {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 22.f);
            ImGui::TextColored(style.Colors[cut ? ImGuiCol_TextDisabled : ImGuiCol_Text], "%s", tip);
            ImGui::PopTextWrapPos();
        }
        ImGui::EndTooltip();
    }
    if (!enabled)
        ImGui::EndDisabled();
    return pressed && enabled;
}

// An empty cell of a row, keeps the place of an action
inline void Blank()
{
    const float width = NextCell();
    ImGui::Dummy(ImVec2(width, 28.f * Dpi()));
}

// ---------------------------------------------------------------------------------------------
// A switch: the name on the left, the switch on the right. The whole row is clickable.
inline bool Toggle(const char* label, bool* value, const char* tip = nullptr)
{
    const float dpi = Dpi(), height = 24.f * dpi, font = ImGui::GetFontSize();
    const float width = NextCell();
    const bool pressed = ImGui::InvisibleButton(label, ImVec2(width > 1.f ? width : 1.f, height));
    if (pressed)
        *value = !*value;
    const bool hovered = ImGui::IsItemHovered();
    ImGuiStorage* storage = ImGui::GetStateStorage();
    const ImGuiID id = ImGui::GetItemID();
    const float over = AnimateState(storage, id ^ 0x51AD9C33u, hovered);
    const float on = AnimateState(storage, id ^ 0x19C7E2D5u, *value, 16.f);
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    if (over > 0.f)
        draw->AddRectFilled(a, b, ImGui::GetColorU32(Alpha(style.Colors[ImGuiCol_FrameBgHovered], over * .8f)), style.FrameRounding);
    const float trackW = 26.f * dpi, trackH = 14.f * dpi;
    const ImVec2 t0(b.x - trackW - 4.f * dpi, (a.y + b.y - trackH) * .5f), t1(t0.x + trackW, t0.y + trackH);
    draw->AddRectFilled(t0, t1, ImGui::GetColorU32(Mix(style.Colors[ImGuiCol_FrameBg], accent, on)), trackH * .5f);
    const float knob = trackH * .5f - 2.f * dpi;
    const float kx = t0.x + trackH * .5f + (trackW - trackH) * on;
    draw->AddCircleFilled(ImVec2(kx, (t0.y + t1.y) * .5f), knob + over * .6f * dpi, ImGui::GetColorU32(Mix(style.Colors[ImGuiCol_Text], Contrast(accent), on)), 16);
    const char* end = ImGui::FindRenderedTextEnd(label);
    const float right = t0.x - 6.f * dpi;
    ImGui::PushStyleColor(ImGuiCol_Text, Mix(Mix(style.Colors[ImGuiCol_Text], style.Colors[ImGuiCol_TextDisabled], .2f), style.Colors[ImGuiCol_Text], Max(over, on)));
    ImGui::RenderTextEllipsis(draw, ImVec2(a.x + 6.f * dpi, std::floor((a.y + b.y - font) * .5f)), ImVec2(right, b.y), right, right, label, end, nullptr);
    ImGui::PopStyleColor();
    if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible)
        draw->AddRect(a, b, ImGui::GetColorU32(ImGuiCol_NavHighlight), style.FrameRounding);
    if (tip && hovered)
        ImGui::SetTooltip("%s", tip);
    return pressed;
}

// ---------------------------------------------------------------------------------------------
// One of a few modes, the highlight slides to the chosen one
inline bool Segmented(const char* id, const char* const* labels, int count, int* current, const char* const* tips = nullptr)
{
    const float dpi = Dpi(), height = 26.f * dpi, font = ImGui::GetFontSize();
    const float width = NextCell();
    ImGui::PushID(id);
    const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + width, a.y + height);
    const ImGuiStyle& style = ImGui::GetStyle();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImGuiStorage* storage = ImGui::GetStateStorage();
    draw->AddRectFilled(a, b, ImGui::GetColorU32(ImGuiCol_FrameBg), style.FrameRounding);
    const float cell = width / count, inset = 2.f * dpi;
    const ImGuiID slideKey = ImGui::GetID("##slide");
    const float slide = Animate(storage, slideKey, float(*current), 20.f);
    const ImVec2 h0(a.x + cell * slide + inset, a.y + inset), h1(a.x + cell * (slide + 1.f) - inset, b.y - inset);
    draw->AddRectFilled(h0, h1, ImGui::GetColorU32(style.Colors[ImGuiCol_ButtonHovered]), Max(0.f, style.FrameRounding - inset));
    draw->AddRect(h0, h1, ImGui::GetColorU32(Alpha(style.Colors[ImGuiCol_CheckMark], .55f)), Max(0.f, style.FrameRounding - inset));
    bool changed = false;
    for (int i = 0; i < count; ++i)
    {
        ImGui::PushID(i);
        ImGui::SetCursorScreenPos(ImVec2(a.x + cell * i, a.y));
        if (ImGui::InvisibleButton("##segment", ImVec2(Max(1.f, cell), height)) && *current != i)
        {
            *current = i;
            changed = true;
        }
        const bool hovered = ImGui::IsItemHovered();
        const float over = AnimateState(storage, ImGui::GetID("##over"), hovered);
        if (hovered && tips && tips[i])
            ImGui::SetTooltip("%s", tips[i]);
        // Distance from the highlight decides how bright the name is
        float closeness = 1.f - std::fabs(slide - float(i));
        closeness = closeness < 0.f ? 0.f : closeness;
        const char* end = ImGui::FindRenderedTextEnd(labels[i]);
        const ImVec2 size = ImGui::CalcTextSize(labels[i], end);
        const float x0 = a.x + cell * i + 4.f * dpi, x1 = a.x + cell * (i + 1) - 4.f * dpi;
        const float x = size.x < x1 - x0 ? std::floor(a.x + cell * i + (cell - size.x) * .5f) : x0;
        ImGui::PushStyleColor(ImGuiCol_Text, Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], Max(closeness, over * .7f)));
        ImGui::RenderTextEllipsis(draw, ImVec2(x, std::floor(a.y + (height - font) * .5f)), ImVec2(x1, b.y), x1, x1, labels[i], end, &size);
        ImGui::PopStyleColor();
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(a);
    ImGui::Dummy(ImVec2(width, height));
    ImGui::PopID();
    return changed;
}

inline bool Segmented(const char* id, const char* first, const char* second, bool* firstOn, const char* firstTip = nullptr, const char* secondTip = nullptr)
{
    const char* labels[] = {first, second};
    const char* tips[] = {firstTip, secondTip};
    int current = *firstOn ? 0 : 1;
    const bool changed = Segmented(id, labels, 2, &current, tips);
    *firstOn = current == 0;
    return changed;
}

// ---------------------------------------------------------------------------------------------
// A name on the left and an item on the right of the same line. Call before an item with a "##" label.
inline void Field(const char* label, float part = .38f)
{
    const float dpi = Dpi(), available = ImGui::GetContentRegionAvail().x;
    const float labelWidth = std::floor(available * part);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float y = p.y + ImGui::GetStyle().FramePadding.y;
    const char* end = ImGui::FindRenderedTextEnd(label);
    const ImVec2 size = ImGui::CalcTextSize(label, end);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float right = p.x + labelWidth - 6.f * dpi;
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
    ImGui::RenderTextEllipsis(draw, ImVec2(p.x + 2.f * dpi, y), ImVec2(right, y + size.y), right, right, label, end, &size);
    ImGui::PopStyleColor();
    if (size.x > right - p.x && ImGui::IsMouseHoveringRect(p, ImVec2(right, p.y + ImGui::GetFrameHeight())))
        ImGui::SetTooltip("%.*s", int(end - label), label);
    ImGui::SetCursorScreenPos(ImVec2(p.x + labelWidth, p.y));
    ImGui::SetNextItemWidth(available - labelWidth);
}

// A small dim title inside a section
inline void Caption(const char* text)
{
    const float dpi = Dpi();
    ImGui::Dummy(ImVec2(0, 2.f * dpi));
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
}

// An explanation with the info sign
inline void Hint(const char* text)
{
    const float dpi = Dpi(), font = ImGui::GetFontSize();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    DrawPath(IconPath("Info"), ImVec2(p.x + 2.f * dpi, p.y + 1.f * dpi), font * .85f, ImGui::GetColorU32(ImGuiCol_TextDisabled));
    ImGui::SetCursorScreenPos(ImVec2(p.x + font + 4.f * dpi, p.y));
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

inline void Divider()
{
    const float dpi = Dpi();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x + 4.f * dpi, p.y + 3.f * dpi), ImVec2(p.x + width - 4.f * dpi, p.y + 3.f * dpi), ImGui::GetColorU32(ImGuiCol_Border, .6f));
    ImGui::Dummy(ImVec2(width, 6.f * dpi));
}
}
}
