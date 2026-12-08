#pragma once
#include "imgui.h"
#include <cmath>
#include <cstdlib>
#include <cstring>

// Small, embedded SVG path subset (absolute M/L/Z and O x y radius = circle, viewBox 0 0 24 24).
// Paths stay vector data all the way to ImDrawList; no DDS atlas or SVG runtime.
namespace ModernUI
{
inline const char* DisplayText(const char* source)
{
    const char* end = nullptr;
    if (ImGui::GetIO().LocalizeTextFn) ImGui::GetIO().LocalizeTextFn(source, end);
    return source;
}
inline ImVec4 Mix(const ImVec4& a, const ImVec4& b, float t)
{
    return ImVec4(a.x + (b.x-a.x)*t, a.y + (b.y-a.y)*t,
        a.z + (b.z-a.z)*t, a.w + (b.w-a.w)*t);
}

// Faces of the SDK font (Roboto). They are found by the names given when the atlas is built,
// so every module of the SDK finds the same fonts. nullptr when the face is missing.
inline ImFont* FindFont(const char* name)
{
    for (ImFont* font : ImGui::GetIO().Fonts->Fonts)
        if (font->ConfigData && !std::strcmp(font->ConfigData->Name, name))
            return font;
    return nullptr;
}
inline ImFont* BoldFont() { ImFont* font = FindFont("Roboto Bold"); return font ? font : ImGui::GetFont(); }
inline ImFont* ThinFont() { ImFont* font = FindFont("Roboto Thin"); return font ? font : ImGui::GetFont(); }
// Monospaced, for code
inline ImFont* MonoFont() { ImFont* font = FindFont("Consolas"); return font ? font : ImGui::GetFont(); }

inline const char* IconPath(const char* name)
{
    struct Icon { const char* name; const char* path; };
    static const Icon icons[] = {
        {"Undo", "M 9 4 L 4 9 L 9 14 M 4 9 L 14 9 L 18 11 L 20 15 L 19 19"},
        {"Redo", "M 15 4 L 20 9 L 15 14 M 20 9 L 10 9 L 6 11 L 4 15 L 5 19"},
        {"Select", "M 5 3 L 5 19 L 10 15 L 14 21 L 17 19 L 13 13 L 20 12 Z"},
        {"Add", "M 12 3 L 21 8 L 21 17 L 12 22 L 3 17 L 3 8 Z M 3 8 L 12 13 L 21 8 M 12 13 L 12 22 M 17 2 L 17 8 M 14 5 L 20 5"},
        {"Move", "M 12 2 L 12 22 M 2 12 L 22 12 M 8 6 L 12 2 L 16 6 M 8 18 L 12 22 L 16 18 M 6 8 L 2 12 L 6 16 M 18 8 L 22 12 L 18 16"},
        {"Rotate", "M 20 9 L 18 5 L 12 3 L 6 5 L 3 11 L 5 18 L 11 21 L 18 19 L 21 14 M 16 9 L 21 9 L 21 4"},
        {"Scale", "M 4 10 L 4 20 L 14 20 M 4 20 L 20 4 M 13 4 L 20 4 L 20 11"},
        {"Transform", "O 12 12 5 M 12 7 L 12 1 M 10 3 L 12 1 L 14 3 M 16 15 L 21 18 M 20 15 L 21 18 L 18 19 M 8 15 L 3 18 M 4 15 L 3 18 L 6 19 O 12 12 1"},
        {"Globe", "O 12 12 9 M 3 12 L 21 12 M 12 3 L 8 7 L 8 17 L 12 21 M 12 3 L 16 7 L 16 17 L 12 21"},
        {"PivotMedian", "O 12 12 3 M 12 2 L 12 6 M 12 18 L 12 22 M 2 12 L 6 12 M 18 12 L 22 12"},
        {"PivotActive", "M 3 3 L 10 3 L 10 10 L 3 10 Z M 12 12 L 21 12 L 21 21 L 12 21 Z O 16.5 16.5 1.5"},
        {"PivotIndividual", "M 3 3 L 10 3 L 10 10 L 3 10 Z M 14 14 L 21 14 L 21 21 L 14 21 Z O 6.5 6.5 1 O 17.5 17.5 1"},
        {"CsLocal", "M 12 3 L 21 8 L 21 17 L 12 22 L 3 17 L 3 8 Z M 3 8 L 12 13 L 21 8 M 12 13 L 12 22"},
        {"NuScale", "M 3 5 L 21 5 L 21 19 L 3 19 Z M 7 9 L 17 15 M 13 15 L 17 15 L 17 11"},
        {"GSnap", "M 4 4 L 20 4 L 20 20 L 4 20 Z M 4 12 L 20 12 M 12 4 L 12 20"},
        {"OSnap", "M 4 4 L 14 4 L 14 14 L 4 14 Z M 10 10 L 20 10 L 20 20 L 10 20 Z"},
        {"MoveToSnap", "M 3 5 L 3 19 L 17 19 M 7 15 L 20 2 M 14 2 L 20 2 L 20 8"},
        {"NSnap", "M 3 19 L 21 19 M 12 19 L 12 3 M 8 7 L 12 3 L 16 7"},
        {"VSnap", "M 3 20 L 12 4 L 21 20 Z M 9 4 L 15 4 M 12 1 L 12 7"},
        {"ASnap", "M 3 4 L 3 20 L 21 20 M 3 20 L 19 4 M 8 15 L 10 16 L 11 20"},
        {"MSnap", "M 4 3 L 4 14 L 6 19 L 12 21 L 18 19 L 20 14 L 20 3 L 15 3 L 15 14 L 12 16 L 9 14 L 9 3 Z M 4 8 L 9 8 M 15 8 L 20 8"},
        {"Zoom", "M 3 9 L 3 3 L 9 3 M 15 3 L 21 3 L 21 9 M 21 15 L 21 21 L 15 21 M 9 21 L 3 21 L 3 15"},
        {"ZoomSel", "M 8 8 L 16 8 L 16 16 L 8 16 Z M 3 7 L 3 3 L 7 3 M 17 3 L 21 3 L 21 7 M 21 17 L 21 21 L 17 21 M 7 21 L 3 21 L 3 17"},
        {"RunInGame", "M 7 3 L 21 12 L 7 21 Z"},
        {"Panel", "M 3 4 L 21 4 L 21 20 L 3 20 Z M 3 9 L 21 9 M 9 9 L 9 20"},
        {"Render", "M 3 4 L 21 4 L 21 17 L 3 17 Z M 8 21 L 16 21 M 12 17 L 12 21 M 10 8 L 16 11 L 10 14 Z"},
        {"Settings", "M 4 6 L 20 6 M 4 12 L 20 12 M 4 18 L 20 18 M 8 3 L 8 9 M 16 9 L 16 15 M 10 15 L 10 21"},
        {"Log", "M 4 3 L 20 3 L 20 21 L 4 21 Z M 8 8 L 16 8 M 8 12 L 16 12 M 8 16 L 13 16"},
        {"Scene", "M 9 3 L 15 3 L 15 9 L 9 9 Z M 12 9 L 12 13 M 5 13 L 19 13 M 5 13 L 5 16 M 19 13 L 19 16 M 2 16 L 8 16 L 8 22 L 2 22 Z M 16 16 L 22 16 L 22 22 L 16 22 Z"},
        {"Folder", "M 3 7 L 3 20 L 21 20 L 21 7 L 12 7 L 9 4 L 3 4 Z"},
        {"Save", "M 4 3 L 17 3 L 21 7 L 21 21 L 3 21 L 3 3 Z M 7 3 L 7 9 L 16 9 L 16 3 M 7 21 L 7 14 L 17 14 L 17 21"},
        {"Copy", "M 8 8 L 21 8 L 21 21 L 8 21 Z M 16 8 L 16 3 L 3 3 L 3 16 L 8 16"},
        {"Delete", "M 3 6 L 21 6 M 8 6 L 8 3 L 16 3 L 16 6 M 5 6 L 6 21 L 18 21 L 19 6 M 10 10 L 10 17 M 14 10 L 14 17"},
        {"Filter", "M 3 4 L 21 4 L 14 12 L 14 20 L 10 18 L 10 12 Z"},
        {"Plus", "M 4 12 L 20 12 M 12 4 L 12 20"},
        {"Minus", "M 4 12 L 20 12"},
        {"Check", "M 4 12 L 9 17 L 20 6"},
        {"Close", "M 5 5 L 19 19 M 19 5 L 5 19"},
        {"Action", "M 4 12 L 20 12 M 14 6 L 20 12 L 14 18"},
        {"Support", "M 12 21 L 3 12 L 2 7 L 5 3 L 9 3 L 12 6 L 15 3 L 19 3 L 22 7 L 21 12 Z"},
        {"GitHub", "M 5 7 L 4 2 L 9 4 L 15 4 L 20 2 L 19 7 L 22 11 L 21 15 L 17 18 L 15 18 L 15 22 M 9 22 L 9 18 L 6 17 L 3 14 L 2 10 L 5 7 M 3 18 L 6 21 L 9 21"},
        {"Search", "O 10 10 6 M 15 15 L 21 21"},
        {"Eye", "M 2 12 L 6 7 L 12 5 L 18 7 L 22 12 L 18 17 L 12 19 L 6 17 Z O 12 12 3"},
        {"EyeOff", "M 2 12 L 6 7 L 12 5 L 18 7 L 22 12 L 18 17 L 12 19 L 6 17 Z M 4 20 L 20 4"},
        {"Clock", "O 12 12 9 M 12 6 L 12 12 L 16 14"},
        {"Info", "O 12 12 9 M 12 11 L 12 17 M 12 7 L 12 8"},
        {"Warning", "M 12 3 L 22 20 L 2 20 Z M 12 9 L 12 14 M 12 16 L 12 17"},
        {"Error", "O 12 12 9 M 8 8 L 16 16 M 16 8 L 8 16"},
        {"Success", "O 12 12 9 M 7 12 L 11 16 L 17 8"},
        {"Camera", "M 3 7 L 7 7 L 9 4 L 15 4 L 17 7 L 21 7 L 21 20 L 3 20 Z O 12 13 4"},
        {"Grid", "M 3 3 L 21 3 L 21 21 L 3 21 Z M 3 9 L 21 9 M 3 15 L 21 15 M 9 3 L 9 21 M 15 3 L 15 21"},
        {"Layers", "M 12 3 L 21 8 L 12 13 L 3 8 Z M 3 12 L 12 17 L 21 12 M 3 16 L 12 21 L 21 16"},
        {"Palette", "M 12 3 L 18 5 L 21 11 L 19 15 L 14 15 L 13 18 L 14 21 L 9 20 L 4 16 L 3 10 L 6 5 Z O 8 10 1 O 12 7 1 O 16 9 1"},
        {"Keyboard", "M 2 6 L 22 6 L 22 18 L 2 18 Z M 6 10 L 7 10 M 10 10 L 11 10 M 14 10 L 15 10 M 17 10 L 18 10 M 7 14 L 17 14"},
        {"Home", "M 3 11 L 12 3 L 21 11 M 5 10 L 5 21 L 10 21 L 10 15 L 14 15 L 14 21 L 19 21 L 19 10"},
        {"Download", "M 12 3 L 12 15 M 7 10 L 12 15 L 17 10 M 4 20 L 20 20"},
        {"Refresh", "M 20 11 L 18 6 L 12 4 L 6 6 L 4 12 L 6 18 L 12 20 L 17 18 M 20 4 L 20 11 L 14 11"},
        {"Wire", "M 12 3 L 21 8 L 21 17 L 12 22 L 3 17 L 3 8 Z M 3 8 L 21 17 M 21 8 L 3 17 M 12 3 L 12 22"},
        {"Solid", "O 12 12 9 M 12 3 L 12 21 M 12 6 L 18 6 M 12 10 L 21 10 M 12 14 L 21 14 M 12 18 L 18 18"},
        {"Sun", "O 12 12 4 M 12 2 L 12 5 M 12 19 L 12 22 M 2 12 L 5 12 M 19 12 L 22 12 M 5 5 L 7 7 M 17 17 L 19 19 M 5 19 L 7 17 M 17 7 L 19 5"},
        {"Window", "M 3 4 L 21 4 L 21 20 L 3 20 Z M 3 8 L 21 8"},
        {"Exit", "M 14 4 L 4 4 L 4 20 L 14 20 M 9 12 L 21 12 M 17 8 L 21 12 L 17 16"},
        {"Build", "M 14 6 L 18 2 L 22 6 L 18 10 Z M 15 9 L 5 19 L 2 22 M 5 19 L 8 22"},
        {"Script", "M 8 6 L 2 12 L 8 18 M 16 6 L 22 12 L 16 18 M 14 4 L 10 20"},
        {"Config", "M 4 6 L 20 6 M 4 12 L 20 12 M 4 18 L 20 18 M 9 4 L 9 8 M 15 10 L 15 14 M 7 16 L 7 20"},
        {"Image", "M 3 4 L 21 4 L 21 20 L 3 20 Z O 8 9 2 M 3 17 L 9 12 L 13 16 L 17 11 L 21 15"},
        {"Book", "M 12 5 L 8 3 L 2 3 L 2 20 L 8 20 L 12 22 L 16 20 L 22 20 L 22 3 L 16 3 Z M 12 5 L 12 22"},
        {"Star", "M 12 2 L 15 9 L 22 9 L 16 14 L 19 21 L 12 17 L 5 21 L 8 14 L 2 9 L 9 9 Z"},
        {"Pin", "M 9 3 L 15 3 L 15 10 L 18 14 L 6 14 L 9 10 Z M 12 14 L 12 22"},
        {"Motion", "M 3 8 L 13 8 M 5 12 L 17 12 M 3 16 L 11 16 O 19 8 2 O 17 16 2"},
        {"Sound", "M 3 9 L 7 9 L 12 4 L 12 20 L 7 15 L 3 15 Z M 16 9 L 17 12 L 16 15 M 19 6 L 21 12 L 19 18"},
        {"Chat", "M 3 4 L 21 4 L 21 16 L 11 16 L 6 21 L 6 16 L 3 16 Z"},
        // Functions of the tool panels
        {"Stop", "M 6 6 L 18 6 L 18 18 L 6 18 Z"},
        {"Link", "M 10 14 L 14 10 M 8 11 L 5 14 L 5 17 L 7 19 L 10 19 L 13 16 M 16 13 L 19 10 L 19 7 L 17 5 L 14 5 L 11 8"},
        {"Unlink", "M 8 11 L 5 14 L 5 17 L 7 19 L 10 19 L 13 16 M 16 13 L 19 10 L 19 7 L 17 5 L 14 5 L 11 8 M 3 3 L 7 7 M 17 17 L 21 21"},
        {"Brush", "M 20 3 L 11 12 L 13 14 L 21 4 Z M 11 12 L 7 13 L 5 16 L 4 20 L 8 19 L 11 17 L 13 14"},
        {"Wand", "M 4 20 L 15 9 M 13 7 L 17 11 M 18 2 L 18 5 M 16.5 3.5 L 19.5 3.5 M 21 7 L 21 10 M 19.5 8.5 L 22.5 8.5"},
        {"Swap", "M 4 8 L 18 8 M 14 4 L 18 8 L 14 12 M 20 16 L 6 16 M 10 12 L 6 16 L 10 20"},
        {"ArrowUp", "M 12 20 L 12 4 M 6 10 L 12 4 L 18 10"},
        {"ArrowDown", "M 12 4 L 12 20 M 6 14 L 12 20 L 18 14"},
        {"ArrowLeft", "M 20 12 L 4 12 M 10 6 L 4 12 L 10 18"},
        {"ArrowRight", "M 4 12 L 20 12 M 14 6 L 20 12 L 14 18"},
        {"Target", "O 12 12 8 O 12 12 3 M 12 1 L 12 5 M 12 19 L 12 23 M 1 12 L 5 12 M 19 12 L 23 12"},
        {"Ungroup", "M 3 3 L 10 3 L 10 10 L 3 10 Z M 14 14 L 21 14 L 21 21 L 14 21 Z M 14 3 L 21 3 L 21 10 M 3 14 L 3 21 L 10 21"},
        {"Percent", "O 7 7 2.5 O 17 17 2.5 M 19 5 L 5 19"},
        {"Bounds", "M 3 8 L 3 3 L 8 3 M 16 3 L 21 3 L 21 8 M 21 16 L 21 21 L 16 21 M 8 21 L 3 21 L 3 16 M 8 8 L 16 8 L 16 16 L 8 16 Z"},
        {"Eraser", "M 3 15 L 12 6 L 18 12 L 11 19 L 7 19 Z M 8 10 L 14 16 M 11 19 L 21 19"},
        {"Paste", "M 9 3 L 15 3 L 15 6 L 9 6 Z M 9 4.5 L 5 4.5 L 5 21 L 19 21 L 19 4.5 L 15 4.5 M 9 12 L 15 12 M 9 16 L 13 16"},
        {"List", "M 8 6 L 21 6 M 8 12 L 21 12 M 8 18 L 21 18 O 4 6 1 O 4 12 1 O 4 18 1"},
        // Object classes
        {"cls_object", "M 12 3 L 21 8 L 21 17 L 12 22 L 3 17 L 3 8 Z M 3 8 L 12 13 L 21 8 M 12 13 L 12 22"},
        {"cls_light", "O 12 9 6 M 9 14 L 9 18 L 15 18 L 15 14 M 10 21 L 14 21"},
        {"cls_sound_src", "M 3 9 L 7 9 L 12 4 L 12 20 L 7 15 L 3 15 Z M 16 9 L 17 12 L 16 15 M 19 6 L 21 12 L 19 18"},
        {"cls_sound_env", "M 2 12 L 5 12 L 7 6 L 10 18 L 13 4 L 16 20 L 18 12 L 22 12"},
        {"cls_glow", "M 12 2 L 14 10 L 22 12 L 14 14 L 12 22 L 10 14 L 2 12 L 10 10 Z"},
        {"cls_shape", "M 3 3 L 13 3 L 13 13 L 3 13 Z O 15 15 6"},
        {"cls_spawn", "O 12 7 4 M 4 21 L 6 15 L 10 13 L 14 13 L 18 15 L 20 21"},
        {"cls_way", "O 5 18 2 O 19 6 2 M 7 18 L 14 18 L 16 15 L 14 12 L 9 12 L 8 9 L 10 6 L 17 6"},
        {"cls_sector", "M 7 4 L 17 4 L 22 12 L 17 20 L 7 20 L 2 12 Z M 7 4 L 12 12 L 17 4 M 12 12 L 12 20"},
        {"cls_portal", "M 5 21 L 5 5 L 9 3 L 15 3 L 19 5 L 19 21 M 2 21 L 22 21 M 9 21 L 9 9 L 15 9 L 15 21"},
        {"cls_group", "M 3 3 L 11 3 L 11 11 L 3 11 Z M 13 13 L 21 13 L 21 21 L 13 21 Z M 13 3 L 21 3 L 21 11 L 13 11 Z M 3 13 L 11 13 L 11 21 L 3 21 Z"},
        {"cls_ps", "M 12 2 L 16 8 L 19 13 L 17 19 L 12 22 L 7 19 L 5 13 L 9 10 L 10 6 Z M 12 13 L 14 17 L 12 20 L 10 17 Z"},
        {"cls_details", "M 12 22 L 12 12 M 12 14 L 7 12 L 4 6 L 9 8 L 12 14 M 12 12 L 14 6 L 20 3 L 18 9 L 12 12 M 4 22 L 20 22"},
        {"cls_aimap", "O 5 6 2 O 19 5 2 O 12 13 2 O 6 20 2 O 19 19 2 M 7 7 L 10 12 M 17 6 L 14 12 M 11 15 L 7 18 M 14 14 L 17 18"},
        {"cls_wallmark", "M 4 4 L 15 4 L 20 9 L 20 20 L 4 20 Z M 15 4 L 15 9 L 20 9 M 8 13 L 16 13 M 8 16 L 13 16"},
        {"cls_fog", "M 6 14 L 3 12 L 4 8 L 8 7 L 11 4 L 16 5 L 18 8 L 21 10 L 20 14 Z M 4 18 L 16 18 M 8 21 L 20 21"},
        {"Wiki", "M 12 5 L 8 3 L 2 3 L 2 20 L 8 20 L 12 22 L 16 20 L 22 20 L 22 3 L 16 3 Z M 12 5 L 12 22"}
    };
    for (const Icon& icon : icons)
        if (std::strcmp(name, icon.name) == 0) return icon.path;
    return nullptr;
}

inline void DrawPath(const char* path, ImVec2 origin, float size, ImU32 color, ImDrawList* draw = nullptr)
{
    if (!draw) draw = ImGui::GetWindowDrawList();
    const ImDrawListFlags savedFlags = draw->Flags;
    draw->Flags |= ImDrawListFlags_AntiAliasedLines | ImDrawListFlags_AntiAliasedFill;
    const float scale = size / 24.f;
    const float stroke = 1.5f * (size > 18.f ? size / 18.f : 1.f);
    while (*path)
    {
        const char command = *path++;
        if (command == 'Z') { draw->PathStroke(color, ImDrawFlags_Closed, stroke); continue; }
        if (command == 'O')
        {
            draw->PathStroke(color, 0, stroke);
            char* next = nullptr;
            const float cx = std::strtof(path, &next); path = next;
            const float cy = std::strtof(path, &next); path = next;
            const float radius = std::strtof(path, &next); path = next;
            draw->AddCircle(ImVec2(origin.x + cx*scale, origin.y + cy*scale), radius*scale, color, 0, stroke);
            continue;
        }
        if (command != 'M' && command != 'L') continue;
        char* end = nullptr;
        float x = std::strtof(path, &end); path = end;
        float y = std::strtof(path, &end); path = end;
        ImVec2 point(origin.x + x*scale, origin.y + y*scale);
        // Stroke each connected contour together so joins share an anti-aliased fringe.
        if (command == 'M') draw->PathStroke(color, 0, stroke);
        draw->PathLineTo(point);
    }
    draw->PathStroke(color, 0, stroke);
    draw->Flags = savedFlags;
}

inline bool HasWord(const char* text, const char* word)
{
    for (; *text && !(text[0] == '#' && text[1] == '#'); ++text)
    {
        const char* a = text;
        const char* b = word;
        while (*a && *b && ((*a >= 'A' && *a <= 'Z') ? *a + ('a'-'A') : *a) == *b) { ++a; ++b; }
        if (!*b) return true;
    }
    return false;
}

inline const char* CaptionIcon(const char* label, bool window)
{
    if (!label || !*label || (label[0] == '#' && label[1] == '#')) return nullptr;
    if (!window && HasWord(label,"support")) return IconPath("Support");
    if (!window && HasWord(label,"github")) return IconPath("GitHub");
    if (!window && HasWord(label,"wiki")) return IconPath("Wiki");
    if (window)
    {
        if (HasWord(label,"leftbar") || HasWord(label,"tools")) return IconPath("Build");
        if (HasWord(label,"inspector")) return IconPath("Settings");
        if (HasWord(label,"level")) return IconPath("Globe");
        if (HasWord(label,"content browser")) return IconPath("Layers");
        if (HasWord(label,"customization") || HasWord(label,"appearance")) return IconPath("Palette");
        if (HasWord(label,"console") || HasWord(label,"add-on")) return IconPath("Script");
        if (HasWord(label,"render") || HasWord(label,"preview")) return IconPath("Render");
        if (HasWord(label,"propert") || HasWord(label,"pref") || HasWord(label,"style") || HasWord(label,"option")) return IconPath("Settings");
        if (HasWord(label,"log")) return IconPath("Log");
        if (HasWord(label,"scene") || HasWord(label,"object")) return IconPath("Scene");
        if (HasWord(label,"choose") || HasWord(label,"library") || HasWord(label,"browser")) return IconPath("Folder");
        return IconPath("Panel");
    }
    if (!std::strcmp(label,"+")) return IconPath("Plus");
    if (!std::strcmp(label,"-")) return IconPath("Minus");
    if (HasWord(label,"clear") || HasWord(label,"delete") || HasWord(label,"remove")) return IconPath("Delete");
    if (HasWord(label,"save")) return IconPath("Save");
    if (HasWord(label,"copy") || HasWord(label,"clone")) return IconPath("Copy");
    if (HasWord(label,"filter")) return IconPath("Filter");
    if (HasWord(label,"undo")) return IconPath("Undo");
    if (HasWord(label,"redo") || HasWord(label,"refresh") || HasWord(label,"flush")) return IconPath("Redo");
    if (HasWord(label,"close") || HasWord(label,"cancel") || HasWord(label,"hide")) return IconPath("Close");
    if (HasWord(label,"ok") || HasWord(label,"apply") || HasWord(label,"done")) return IconPath("Check");
    if (HasWord(label,"open") || HasWord(label,"load") || HasWord(label,"browse")) return IconPath("Folder");
    if (HasWord(label,"prop") || HasWord(label,"config") || HasWord(label,"setting") || HasWord(label,"...")) return IconPath("Settings");
    if (HasWord(label,"add") || HasWord(label,"create") || HasWord(label,"generate")) return IconPath("Plus");
    if (HasWord(label,"refresh") || HasWord(label,"reset")) return IconPath("Refresh");
    return nullptr;
}

// Icons of menu items, nullptr when there is nothing suitable
inline const char* MenuIcon(const char* label)
{
    struct Entry { const char* word; const char* icon; };
    static const Entry entries[] = {
        {"new level","Plus"}, {"compiled level","Download"}, {"recover sources","Refresh"}, {"frame selection","ZoomSel"}, {"frame all","Zoom"},
        {"play in","RunInGame"}, {"compatibility","Success"}, {"statistics","Info"}, {"texture usage","Search"}, {"debug markers","Close"},
        {"select all","Select"}, {"deselect","Close"}, {"invert selection","Swap"}, {"show all","Eye"}, {"inspector","Settings"},
        {"command palette","Keyboard"}, {"about","Info"}, {"resolution","Render"}, {"display mode","Solid"}, {"reset layout","Panel"},
        {"build level","Build"}, {"errors","Warning"}, {"rewrite all thm","Refresh"}, {"find new","Search"},
        {"open recent","Clock"}, {"open compiled","Download"}, {"open selection","Folder"}, {"open","Folder"},
        {"save","Save"}, {"quit","Exit"}, {"exit","Exit"}, {"clear","Close"}, {"undo","Undo"}, {"redo","Redo"},
        {"copy","Copy"}, {"paste","Log"}, {"cut","Minus"}, {"delete","Delete"}, {"remove","Delete"},
        {"preferences","Settings"}, {"validation","Settings"}, {"validate","Success"}, {"summary","Info"}, {"properties","Settings"},
        {"recover","Refresh"}, {"reload","Refresh"}, {"refresh","Refresh"}, {"synchronize","Refresh"}, {"sync","Refresh"}, {"restore","Refresh"},
        {"highlight texture","Search"}, {"check new","Search"}, {"ingame materials","Sun"}, {"ingame","RunInGame"},
        {"export","Download"}, {"import","Download"}, {"build","Build"}, {"make","Build"},
        {"objects","cls_object"}, {"library","cls_object"}, {"image","Image"}, {"texture","Image"}, {"minimap","Image"},
        {"sound","Sound"}, {"light","cls_light"}, {"render","Render"}, {"grid","Grid"}, {"fog","cls_fog"}, {"stats","Info"},
        {"safe rect","Window"}, {"real time","Motion"}, {"quality","Render"}, {"fill mode","Wire"}, {"shader mode","Solid"}, {"edged faces","Wire"},
        {"object list","Scene"}, {"customization","Palette"}, {"appearance","Palette"}, {"content browser","Layers"}, {"log","Log"}, {"command","Keyboard"},
        {"add-on","Script"}, {"python","Script"}, {"run .xpy","RunInGame"}, {"panels","Panel"},
        {"front","CsLocal"}, {"unhide","Eye"}, {"hide","EyeOff"}, {"edit","Build"}, {"visiblity","Eye"},
        {"workspace","Panel"}, {"layout","Panel"}
    };
    if (!label) return nullptr;
    for (const Entry& entry : entries)
        if (HasWord(label,entry.word)) return IconPath(entry.icon);
    return nullptr;
}

// Value on the way to its target. The speed is in 1/seconds, frame rate does not matter.
inline float Step(float value, float target, float speed)
{
    const float motion = ImGui::GetStyle().MotionSpeed;
    if (motion <= 0.f) return target;
    const float dt = ImGui::GetIO().DeltaTime;
    value += (target-value) * (1.f-std::exp(-speed*motion*(dt < .1f ? dt : .1f)));
    return std::fabs(target-value) < .004f ? target : value;
}

inline float Animate(ImGuiStorage* storage, ImGuiID id, float target, float speed = 18.f)
{
    const ImGuiID key = id ^ 0xA715AD31u;
    const float value = storage->GetFloat(key, target);
    const float next = Step(value,target,speed);
    storage->SetFloat(key,next);
    return next;
}

// Phase 0..1 of an on/off state. Nothing is stored while it rests, long lists stay cheap.
inline float AnimateState(ImGuiStorage* storage, ImGuiID id, bool on, float speed = 18.f)
{
    const float value = storage->GetFloat(id, 0.f);
    if (!on && value == 0.f) return 0.f;
    if (on && value == 1.f) return 1.f;
    const float next = Step(value,on ? 1.f : 0.f,speed);
    storage->SetFloat(id,next);
    return next;
}

inline float EaseOut(float t) { t = 1.f-t; return 1.f-t*t*t; }

// Overshoots a little: for things which pop up
inline float EaseBack(float t) { const float c = 1.4f; t -= 1.f; return 1.f+(c+1.f)*t*t*t+c*t*t; }

// Black or white, whatever is readable over the color
inline ImVec4 Contrast(const ImVec4& color)
{
    const float light = color.x*.299f+color.y*.587f+color.z*.114f;
    return light > .6f ? ImVec4(.06f,.06f,.07f,1.f) : ImVec4(1.f,1.f,1.f,1.f);
}

inline ImVec4 Alpha(ImVec4 color, float alpha) { color.w *= alpha; return color; }

inline void Shadow(ImDrawList* draw, ImVec2 min, ImVec2 max, float rounding, float size, float strength = 1.f)
{
    const int rings = int(size);
    if (rings <= 0) return;
    // The shadow is shifted down: it has to continue under the window
    draw->AddRectFilled(ImVec2(min.x,min.y+size*.2f),ImVec2(max.x,max.y+size*.2f),ImGui::GetColorU32(ImVec4(0,0,0,.24f*strength)),rounding);
    for (int i = 0; i < rings; ++i)
    {
        const float t = 1.f-float(i)/rings;
        const float alpha = .16f*t*t*strength, offset = float(i)+.5f;
        draw->AddRect(ImVec2(min.x-offset,min.y-offset+size*.2f),ImVec2(max.x+offset,max.y+offset+size*.2f),
            ImGui::GetColorU32(ImVec4(0,0,0,alpha)),rounding+offset,0,1.6f);
    }
}

// Light following the cursor, clipped to a rectangle
inline void Glow(ImDrawList* draw, ImVec2 min, ImVec2 max, ImVec2 center, float radius, ImVec4 color, float rounding = 0.f)
{
    draw->PushClipRect(min,max,true);
    const int first = draw->VtxBuffer.Size;
    const int rings = 14;
    const float alpha = color.w/rings;
    for (int i = 0; i < rings; ++i)
    {
        color.w = alpha*(1.f+.5f*i/rings);
        draw->AddCircleFilled(center,radius*(1.f-float(i)/rings),ImGui::GetColorU32(color),40);
    }
    // The clip rectangle has square corners: points beyond a rounded corner are pressed onto its arc.
    // The rounded rectangle is convex, so the triangles stay inside it.
    if (rounding > 0.f)
    {
        const float r = rounding < (max.x-min.x)*.5f ? (rounding < (max.y-min.y)*.5f ? rounding : (max.y-min.y)*.5f) : (max.x-min.x)*.5f;
        const ImVec2 a(min.x+r,min.y+r), b(max.x-r,max.y-r);
        for (int i = first; i < draw->VtxBuffer.Size; ++i)
        {
            ImVec2& p = draw->VtxBuffer[i].pos;
            const ImVec2 q(p.x < a.x ? a.x : p.x > b.x ? b.x : p.x, p.y < a.y ? a.y : p.y > b.y ? b.y : p.y);
            const float dx = p.x-q.x, dy = p.y-q.y, d = sqrtf(dx*dx+dy*dy);
            if (d > r)
                p = ImVec2(q.x+dx*r/d, q.y+dy*r/d);
        }
    }
    draw->PopClipRect();
}

inline void Chevron(ImDrawList* draw, ImVec2 center, float size, float flip, ImU32 color)
{
    const float y = size*.5f*(1.f-2.f*flip);
    draw->PathLineTo(ImVec2(center.x-size,center.y-y));
    draw->PathLineTo(ImVec2(center.x,center.y+y));
    draw->PathLineTo(ImVec2(center.x+size,center.y-y));
    draw->PathStroke(color,0,1.5f);
}

// Ghost surfaces are invisible until they are hovered
inline void ButtonSurface(ImDrawList* draw, ImVec2 min, ImVec2 max, float fade, float held, bool ghost = false)
{
    const ImGuiStyle& style = ImGui::GetStyle();
    ImVec4 rest = style.Colors[ImGuiCol_Button];
    if (ghost) rest = Alpha(style.Colors[ImGuiCol_ButtonHovered],0.f);
    const ImVec4 bg = Mix(Mix(rest,style.Colors[ImGuiCol_ButtonHovered],fade),style.Colors[ImGuiCol_ButtonActive],held);
    // A pressed button sinks in
    const float sink = held*1.f;
    min.x += sink; min.y += sink; max.x -= sink; max.y -= sink;
    if (bg.w > 0.f) draw->AddRectFilled(min,max,ImGui::GetColorU32(bg),style.FrameRounding);
    if (!ghost) draw->AddRect(ImVec2(min.x+.5f,min.y+.5f),ImVec2(max.x-.5f,max.y-.5f),
        ImGui::GetColorU32(ImGuiCol_Border,.55f*(1.f-fade)),style.FrameRounding);
    const float edge = fade*.5f+held*.35f;
    if (edge > 0.f) draw->AddRect(ImVec2(min.x+.5f,min.y+.5f),ImVec2(max.x-.5f,max.y-.5f),
        ImGui::GetColorU32(Alpha(style.Colors[ImGuiCol_CheckMark],edge)),style.FrameRounding);
}

inline void Disclosure(ImDrawList* draw, ImVec2 pos, ImU32 color, float open, float scale)
{
    const float size = ImGui::GetFontSize()*scale;
    const ImVec2 center(pos.x+size*.5f,pos.y+size*.5f);
    const float angle = open*1.5707963f, c = std::cos(angle), s = std::sin(angle);
    const ImVec2 points[] = { ImVec2(-.18f,-.28f), ImVec2(.24f,0), ImVec2(-.18f,.28f) };
    ImVec2 p[3];
    for (int i=0;i<3;++i) p[i] = ImVec2(center.x+(points[i].x*c-points[i].y*s)*size,
        center.y+(points[i].x*s+points[i].y*c)*size);
    draw->AddTriangleFilled(p[0],p[1],p[2],color);
}

inline bool ToolButton(const char* id, bool selected = false, const char* label = nullptr, const ImVec4* tint = nullptr, bool flat = false)
{
    const float dpi = ImGui::GetIO().FontGlobalScale;
    const float buttonSize = 28.f*dpi;
    ImGui::PushID(id);
    // A real Button retains ImGui keyboard/gamepad activation and focus semantics.
    const bool pressed = ImGui::Button("##tool", ImVec2(buttonSize,buttonSize));
    // A click leaves navigation focus on the button; it must not keep mouse hover lit.
    const bool hovered = ImGui::IsItemHovered() &&
        ImGui::IsMouseHoveringRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    ImGuiStorage* storage = ImGui::GetStateStorage();
    const float fade = AnimateState(storage, ImGui::GetID("hover"), hovered, 16.f);
    const float on = AnimateState(storage, ImGui::GetID("selected"), selected, 14.f);
    const float down = AnimateState(storage, ImGui::GetID("held"), ImGui::IsItemActive(), 26.f);
    // A short pulse confirms the click
    const ImGuiID pulseId = ImGui::GetID("pulse");
    float pulse = storage->GetFloat(pulseId, 0.f);
    if (pressed) pulse = 1.f;
    if (pulse > 0.f) storage->SetFloat(pulseId, pulse = Step(pulse,0.f,7.f));
    const ImVec2 p = ImGui::GetItemRectMin();
    const ImVec2 end = ImGui::GetItemRectMax();
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec4 accent = tint ? *tint : style.Colors[ImGuiCol_CheckMark];
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float rounding = style.FrameRounding < 7.f*dpi ? style.FrameRounding : 7.f*dpi;
    if (fade > 0.f)
        draw->AddRectFilled(p,end,ImGui::GetColorU32(Alpha(style.Colors[ImGuiCol_ButtonHovered],fade)),rounding);
    if (on > 0.f && !flat)
    {
        draw->AddRectFilled(p,end,ImGui::GetColorU32(Alpha(accent,.20f*on)),rounding);
        draw->AddRect(ImVec2(p.x+.5f,p.y+.5f),ImVec2(end.x-.5f,end.y-.5f),ImGui::GetColorU32(Alpha(accent,.55f*on)),rounding);
    }
    if (pulse > 0.f)
    {
        const float grow = (1.f-pulse)*5.f*dpi;
        draw->AddRect(ImVec2(p.x-grow,p.y-grow),ImVec2(end.x+grow,end.y+grow),ImGui::GetColorU32(Alpha(accent,pulse*.6f)),rounding+grow,0,1.5f);
    }
    const ImVec4 ink = Mix(Mix(Mix(style.Colors[ImGuiCol_Text],style.Colors[ImGuiCol_TextDisabled],.25f),style.Colors[ImGuiCol_Text],fade),accent,on);
    const float scale = 1.f+.08f*fade-.14f*down;
    if (const char* path = IconPath(id))
    {
        const float size = 18.f*dpi*scale;
        DrawPath(path, ImVec2((p.x+end.x-size)*.5f,(p.y+end.y-size)*.5f), size, ImGui::GetColorU32(ink));
    }
    else
    {
        const char* text = DisplayText(label ? label : id);
        const ImVec2 textSize = ImGui::CalcTextSize(text);
        const ImVec4 letter = tint ? Mix(Alpha(*tint,.75f),*tint,fade > on ? fade : on) : ink;
        draw->AddText(ImVec2(p.x+(buttonSize-textSize.x)*.5f, p.y+(buttonSize-textSize.y)*.5f), ImGui::GetColorU32(letter), text);
    }
    // Redraw the navigation focus ring after the custom background.
    if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible)
        draw->AddRect(p,end,ImGui::GetColorU32(ImGuiCol_NavHighlight),rounding);
    ImGui::PopID();
    return pressed;
}

// Small icon button without a frame
inline bool IconButton(const char* id, const char* icon, float size, const char* tip = nullptr, bool active = false)
{
    const bool pressed = ImGui::InvisibleButton(id,ImVec2(size,size));
    const bool hovered = ImGui::IsItemHovered();
    ImGuiStorage* storage = ImGui::GetStateStorage();
    const ImGuiID key = ImGui::GetID(id);
    const float fade = AnimateState(storage,key ^ 0x51AD9C33u,hovered);
    const float on = AnimateState(storage,key ^ 0x19C7E2D5u,active);
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec2 p = ImGui::GetItemRectMin(), end = ImGui::GetItemRectMax();
    if (fade > 0.f) ImGui::GetWindowDrawList()->AddRectFilled(p,end,ImGui::GetColorU32(Alpha(style.Colors[ImGuiCol_ButtonHovered],fade)),size*.25f);
    const ImVec4 ink = Mix(Mix(style.Colors[ImGuiCol_TextDisabled],style.Colors[ImGuiCol_Text],fade),style.Colors[ImGuiCol_CheckMark],on);
    const float inner = size*.66f;
    if (const char* path = IconPath(icon))
        DrawPath(path,ImVec2((p.x+end.x-inner)*.5f,(p.y+end.y-inner)*.5f),inner,ImGui::GetColorU32(ink));
    if (tip && hovered) ImGui::SetTooltip("%s",tip);
    return pressed;
}

// Text field with a magnifier and a clear button
inline bool SearchField(const char* id, const char* hint, char* buffer, size_t size, float width)
{
    const float dpi = ImGui::GetIO().FontGlobalScale, font = ImGui::GetFontSize();
    const ImVec2 padding = ImGui::GetStyle().FramePadding;
    // The text starts after the icon
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,ImVec2(padding.x+font+4.f*dpi,padding.y+2.f*dpi));
    ImGui::SetNextItemWidth(width);
    const bool changed = ImGui::InputTextWithHint(id,hint,buffer,size);
    const bool active = ImGui::IsItemActive();
    ImGui::PopStyleVar();
    const ImVec2 p = ImGui::GetItemRectMin(), end = ImGui::GetItemRectMax();
    const float icon = font*.9f;
    const float focus = AnimateState(ImGui::GetStateStorage(),ImGui::GetID(id) ^ 0x1234F00Du,active);
    DrawPath(IconPath("Search"),ImVec2(p.x+padding.x+1.f*dpi,(p.y+end.y-icon)*.5f),icon,
        ImGui::GetColorU32(Mix(ImGui::GetStyle().Colors[ImGuiCol_TextDisabled],ImGui::GetStyle().Colors[ImGuiCol_CheckMark],focus)));
    bool cleared = false;
    if (buffer[0])
    {
        const float box = font*.8f;
        const ImVec2 min(end.x-box-6.f*dpi,(p.y+end.y-box)*.5f);
        const bool over = ImGui::IsMouseHoveringRect(min,ImVec2(min.x+box,min.y+box));
        DrawPath(IconPath("Close"),min,box,ImGui::GetColorU32(over ? ImGuiCol_Text : ImGuiCol_TextDisabled));
        if (over && ImGui::IsMouseClicked(0)) { buffer[0] = 0; cleared = true; }
    }
    return changed || cleared;
}

// ---------------------------------------------------------------------------------------------
// Liquid glass (experimental). Two kinds of glass:
// - over something (popups, floating windows, cards): the renderer copies what is already drawn behind the
//   surface at the moment the surface starts to draw, the copy is shrunk and blurred;
// - ambient (docked panels, caption, toolbars, status bar): nothing is behind them, so they take the light of the
//   scene. The whole previous frame is copied and blurred much more, every point of the screen takes the color
//   of the place of the ambient rectangle (the 3D view) which corresponds to it.
// The texture ids below are markers only, the renderer puts its copies in their place.
struct GlassBridge
{
    ImDrawCallback capture = nullptr; // set by the renderer which supports the glass
    ImVec2 ambientMin, ambientMax;    // the 3D view, empty while there is none
    bool ambientUsed = false;         // an ambient surface was drawn: the renderer copies this frame for the next one
};

inline GlassBridge& Glass()
{
    static GlassBridge bridge;
    return bridge;
}

inline ImTextureID GlassTexture()
{
    static int marker = 0;
    return (ImTextureID)&marker;
}

inline ImTextureID GlassAmbientTexture()
{
    static int marker = 0;
    return (ImTextureID)&marker;
}

inline bool IsGlassTexture(ImTextureID id) { return id == GlassTexture() || id == GlassAmbientTexture(); }

inline void GlassCapture(ImDrawList* draw)
{
    if (Glass().capture) draw->AddCallback(Glass().capture, nullptr);
}

inline void GlassSurface(ImDrawList* draw, ImVec2 min, ImVec2 max, float rounding, ImDrawFlags corners, ImU32 bgColor, float strength,
    ImVec2 viewPos, ImVec2 viewSize, bool ambient = false, float opacity = 1.f)
{
    opacity = opacity < 0.f ? 0.f : opacity > 1.f ? 1.f : opacity;
    strength = strength < 0.f ? 0.f : strength > 1.f ? 1.f : strength;
    const ImVec4 bg = ImGui::ColorConvertU32ToFloat4(bgColor);
    const float dpi = ImGui::GetIO().FontGlobalScale;
    GlassBridge& bridge = Glass();
    const bool backdrop = bridge.capture && viewSize.x > 0.f && viewSize.y > 0.f;
    if (backdrop)
    {
        ImVec2 a = min, b = max;
        if (ambient)
        {
            bridge.ambientUsed = true;
            // The screen is squeezed into the ambient rectangle: a panel on the left takes the left of the scene
            const ImVec2 am = bridge.ambientMin, aM = bridge.ambientMax;
            if (aM.x - am.x > 8.f && aM.y - am.y > 8.f)
            {
                const auto squeeze = [&](ImVec2 p)
                {
                    return ImVec2(am.x + (p.x - viewPos.x) / viewSize.x * (aM.x - am.x), am.y + (p.y - viewPos.y) / viewSize.y * (aM.y - am.y));
                };
                a = squeeze(min);
                b = squeeze(max);
            }
        }
        else
        {
            // A lens: the backdrop is magnified a little to the middle
            const float lens = 1.f - .03f * strength;
            const ImVec2 c((min.x+max.x)*.5f, (min.y+max.y)*.5f), h((max.x-min.x)*.5f*lens, (max.y-min.y)*.5f*lens);
            a = ImVec2(c.x-h.x, c.y-h.y);
            b = ImVec2(c.x+h.x, c.y+h.y);
        }
        const ImVec2 uv0((a.x-viewPos.x)/viewSize.x, (a.y-viewPos.y)/viewSize.y), uv1((b.x-viewPos.x)/viewSize.x, (b.y-viewPos.y)/viewSize.y);
        // Shifted copies blend into a softer blur; the weights 1, 1/2, 1/3... give an even average
        const float spread = (ambient ? 10.f + 14.f*strength : 2.f + 4.f*strength) * dpi;
        static const ImVec2 taps[] = { ImVec2(0,0), ImVec2(-1,-1), ImVec2(1,1), ImVec2(1,-1), ImVec2(-1,1) };
        const ImTextureID texture = ambient ? GlassAmbientTexture() : GlassTexture();
        for (int i = 0; i < 5; ++i)
        {
            const ImVec2 o(taps[i].x*spread/viewSize.x, taps[i].y*spread/viewSize.y);
            draw->AddImageRounded(texture, min, max, ImVec2(uv0.x+o.x,uv0.y+o.y), ImVec2(uv1.x+o.x,uv1.y+o.y),
                IM_COL32(255,255,255,int(255.f*opacity/(i+1))), rounding, corners);
        }
    }
    // The theme tints the glass: the stronger the glass, the thinner the tint. Ambient light is only a hint.
    ImVec4 tint = bg;
    tint.w = bg.w * (!backdrop ? 1.f - .25f*strength : ambient ? .90f - .35f*strength : .80f - .50f*strength);
    draw->AddRectFilled(min, max, ImGui::GetColorU32(tint), rounding, corners);
    const float height = max.y - min.y;
    // Large panels get only a thin rim: a frame around every docked panel would be noise
    const float light = ambient ? .45f : 1.f;
    // The alpha of the vertices written since `first` follows the height: `from` at `top`, `to` at `bottom`.
    // The light fades smoothly, there are no steps of stacked layers.
    const auto fade = [draw](int first, float top, float bottom, float from, float to)
    {
        for (int i = first; i < draw->VtxBuffer.Size; ++i)
        {
            ImDrawVert& v = draw->VtxBuffer[i];
            float t = (v.pos.y - top) / (bottom - top);
            t = t < 0.f ? 0.f : t > 1.f ? 1.f : t;
            t = t * t * (3.f - 2.f * t);
            const float k = from + (to - from) * t;
            const ImU32 a = ImU32(float((v.col >> IM_COL32_A_SHIFT) & 0xFF) * k);
            v.col = (v.col & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
        }
    };
    // Frosted light from above
    int first = draw->VtxBuffer.Size;
    draw->AddRectFilled(min, max, IM_COL32(255,255,255,int(30.f*strength*light*opacity)), rounding, corners);
    fade(first, min.y, min.y + (height < 220.f*dpi ? height : 220.f*dpi), 1.f, 0.f);
    // The rim: bright at the top and dark at the bottom, one flows into the other
    first = draw->VtxBuffer.Size;
    draw->AddRect(ImVec2(min.x+.5f,min.y+.5f), ImVec2(max.x-.5f,max.y-.5f), IM_COL32(255,255,255,int(110.f*strength*light*opacity)), rounding, corners, 1.2f*dpi);
    fade(first, min.y, max.y, 1.f, 0.f);
    first = draw->VtxBuffer.Size;
    draw->AddRect(ImVec2(min.x+.5f,min.y+.5f), ImVec2(max.x-.5f,max.y-.5f), IM_COL32(0,0,0,int(70.f*strength*light*opacity)), rounding, corners, 1.2f*dpi);
    fade(first, min.y, max.y, 0.f, 1.f);
    const float inset = 1.5f*dpi;
    draw->AddRect(ImVec2(min.x+inset,min.y+inset), ImVec2(max.x-inset,max.y-inset), IM_COL32(255,255,255,int(22.f*strength*light*opacity)),
        rounding > inset ? rounding-inset : 0.f, corners, 1.f);
    // A glint follows the cursor over the glass
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (mouse.x >= min.x && mouse.y >= min.y && mouse.x < max.x && mouse.y < max.y)
        Glow(draw, min, max, mouse, 110.f*dpi, ImVec4(1.f,1.f,1.f,.10f*strength*light*opacity), rounding);
}

// A surface drawn by hand (cards, panels of dialogs): glass over what is behind it while the glass is on,
// otherwise the usual fill
// The opacity fades the whole glass while the surface appears; the color keeps its own alpha for the tint.
inline void GlassPanel(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color, float rounding, float opacity = 1.f, ImDrawFlags corners = ImDrawFlags_RoundCornersAll)
{
    const float strength = ImGui::GetStyle().LiquidGlass;
    if (strength <= 0.f || opacity <= .004f)
    {
        draw->AddRectFilled(min, max, color, rounding, corners);
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetWindowViewport();
    GlassCapture(draw);
    GlassSurface(draw, min, max, rounding, corners, color, strength, viewport->Pos, viewport->Size, false, opacity);
}

inline void ToolDivider()
{
    const float dpi = ImGui::GetIO().FontGlobalScale;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x+3*dpi,p.y+6*dpi),ImVec2(p.x+3*dpi,p.y+22*dpi),
        ImGui::GetColorU32(ImGuiCol_Border));
    ImGui::Dummy(ImVec2(7*dpi,28*dpi));
    ImGui::SameLine();
}
}
