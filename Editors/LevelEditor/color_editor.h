#pragma once
#include <d3d9.h>
#include <fstream>
#include <sstream>
#include <shlobj.h>
#pragma comment(lib, "shell32.lib")
#include <string>
#include <cmath>
#include <windows.h>
#include <stdio.h>
#include "../XrEUI/imgui.h"
#include "../XrEUI/XrUIManager.h"
#include "../XrEUI/SDKMessageBox.h"
#include "../XrEUI/DiscordSettingsUI.h"
#include "../XrEUI/ModernUI.h"
#include "../XrEUI/SDKSettingsUI.h"

namespace Colors {

// ============================================================
//  State
// ============================================================
static bool  s_showGui       = false;
static int   s_activeTheme   = 14;   // Current theme index (-1 = custom)

// ============================================================
//  Palette (User-editable)
// ============================================================
static float s_windowBg[4]     = { 0.035f, 0.035f, 0.040f, 1.00f };
static float s_childBg[4]      = { 0.045f, 0.045f, 0.050f, 1.00f };
static float s_popupBg[4]      = { 0.065f, 0.065f, 0.070f, 1.00f };
static float s_accent[4]       = { 0.82f, 0.16f, 0.20f, 1.00f };
static float s_text[4]         = { 0.90f, 0.90f, 0.92f, 1.00f };
static float s_textDisabled[4] = { 0.48f, 0.48f, 0.51f, 1.00f };
static float s_border[4]       = { 0.16f, 0.16f, 0.18f, 1.00f };
static float s_scrollbar[4]    = { 0.035f, 0.035f, 0.040f, 1.00f };

// ============================================================
//  Shape / Spacing
// ============================================================
static float s_rounding    = 10.0f;
static float s_framePad    = 2.0f;
static float s_itemSpacing = 2.0f;
static float s_windowPad   = 10.0f;
static float s_borderSize  = 1.0f;
static float s_alpha       = 1.00f;
static float s_dpiScale    = 1.f;
static bool s_showMediaPlayer = true;
static bool s_glowEnabled = false;
static float s_glowColor[4] = { .82f, .16f, .20f, 1.f };
static float s_glowWidth = 0.f;
static float s_glowStrength = 0.f;
static bool s_backgroundBlur = false;
static float s_backgroundOpacity = 1.f;

// Behavior of the interface, it does not depend on the theme (ui.cfg)
static bool  s_animations   = true;
static float s_motionSpeed  = 1.f;
static bool  s_smoothScroll = true;
static bool  s_shadows      = true;
static bool  s_compact      = false;
static bool  s_glass        = false; // experimental liquid glass of floating windows and popups
static float s_glassStrength = .7f;

// ============================================================
//  Config
// ============================================================
static std::string s_savedSettings;
static inline std::wstring SettingsFile(const wchar_t* name)
{
    wchar_t documents[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL | CSIDL_FLAG_CREATE, nullptr, SHGFP_TYPE_CURRENT, documents))) return {};
    const std::wstring directory = std::wstring(documents) + L"\\X-Ray SDK";
    if (!CreateDirectoryW(directory.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return {};
    return directory + L"\\" + name;
}
static inline std::wstring SettingsPath() { return SettingsFile(L"theme.cfg"); }
inline void AutoSaveSettings();

// ============================================================
//  Built-in themes
// ============================================================
struct Theme {
    const char* name;
    const char* icon;       // Clean text badge identifier for font safety
    float bg[4];
    float accent[4];
    float text[4];
    float rounding;
};

static const Theme s_themes[] = {
    { "Dark Blue Pro",  "[Blue]",
      { 0.09f, 0.10f, 0.15f, 0.97f }, { 0.28f, 0.56f, 1.00f, 1.00f }, { 0.95f, 0.96f, 0.98f, 1.00f }, 6.0f },
    { "Midnight Slate", "[Mid]",
      { 0.06f, 0.07f, 0.10f, 0.98f }, { 0.32f, 0.62f, 0.92f, 1.00f }, { 0.90f, 0.92f, 0.96f, 1.00f }, 7.0f },
    { "Nord Dark",      "[Nord]",
      { 0.16f, 0.18f, 0.23f, 0.97f }, { 0.53f, 0.75f, 0.82f, 1.00f }, { 0.93f, 0.95f, 0.97f, 1.00f }, 6.0f },
    { "Deep Purple",    "[Purp]",
      { 0.10f, 0.07f, 0.16f, 0.97f }, { 0.62f, 0.35f, 0.95f, 1.00f }, { 0.96f, 0.93f, 1.00f, 1.00f }, 6.0f },
    { "Cyber Neon",     "[Neon]",
      { 0.08f, 0.05f, 0.13f, 0.98f }, { 0.00f, 0.85f, 0.95f, 1.00f }, { 0.96f, 0.92f, 1.00f, 1.00f }, 5.0f },
    { "Teal Dark",      "[Teal]",
      { 0.05f, 0.11f, 0.12f, 0.97f }, { 0.10f, 0.78f, 0.72f, 1.00f }, { 0.88f, 0.97f, 0.96f, 1.00f }, 6.0f },
    { "Emerald Night",  "[Emrd]",
      { 0.05f, 0.11f, 0.07f, 0.97f }, { 0.18f, 0.82f, 0.44f, 1.00f }, { 0.88f, 0.98f, 0.90f, 1.00f }, 6.0f },
    { "Warm Charcoal",  "[Warm]",
      { 0.13f, 0.11f, 0.09f, 0.97f }, { 0.92f, 0.55f, 0.18f, 1.00f }, { 0.98f, 0.94f, 0.88f, 1.00f }, 5.0f },
    { "Crimson Night",  "[Crim]",
      { 0.11f, 0.06f, 0.07f, 0.97f }, { 0.88f, 0.22f, 0.26f, 1.00f }, { 0.98f, 0.89f, 0.90f, 1.00f }, 6.0f },
    { "Rose Gold",      "[Rose]",
      { 0.12f, 0.08f, 0.10f, 0.97f }, { 0.95f, 0.48f, 0.58f, 1.00f }, { 0.99f, 0.91f, 0.93f, 1.00f }, 7.0f },
    { "Slate Gray",     "[Slate]",
      { 0.14f, 0.15f, 0.17f, 0.97f }, { 0.52f, 0.58f, 0.68f, 1.00f }, { 0.95f, 0.96f, 0.98f, 1.00f }, 5.0f },
    { "Classic Light",  "[Light]",
      { 0.93f, 0.94f, 0.96f, 1.00f }, { 0.18f, 0.46f, 0.88f, 1.00f }, { 0.08f, 0.09f, 0.13f, 1.00f }, 5.0f },
    { "Sand Storm",     "[Sand]",
      { 0.17f, 0.15f, 0.11f, 0.97f }, { 0.85f, 0.70f, 0.32f, 1.00f }, { 0.98f, 0.95f, 0.84f, 1.00f }, 5.0f },
    { "Zarya",  "[Zarya]",
      { 0.04f, 0.04f, 0.05f, 0.98f }, { 0.85f, 0.88f, 0.95f, 1.00f }, { 0.95f, 0.96f, 0.98f, 1.00f }, 4.0f },
    { "Lunar", "[Lunar]",
      { 0.035f, 0.035f, 0.040f, 1.00f }, { 0.82f, 0.16f, 0.20f, 1.00f }, { 0.90f, 0.90f, 0.92f, 1.00f }, 10.0f },
    { "Zone Amber", "[Zone]",
      { 0.066f, 0.064f, 0.058f, 1.00f }, { 0.96f, 0.64f, 0.16f, 1.00f }, { 0.94f, 0.92f, 0.87f, 1.00f }, 8.0f },
    { "Graphite", "[Grph]",
      { 0.098f, 0.102f, 0.110f, 1.00f }, { 0.36f, 0.60f, 0.98f, 1.00f }, { 0.92f, 0.93f, 0.95f, 1.00f }, 8.0f },
    { "Anomaly", "[Anom]",
      { 0.045f, 0.060f, 0.058f, 1.00f }, { 0.55f, 0.94f, 0.36f, 1.00f }, { 0.90f, 0.95f, 0.91f, 1.00f }, 8.0f },
    { "Ultraviolet", "[UV]",
      { 0.062f, 0.055f, 0.092f, 1.00f }, { 0.68f, 0.47f, 1.00f, 1.00f }, { 0.93f, 0.92f, 0.98f, 1.00f }, 10.0f },
    { "Paper", "[Papr]",
      { 0.968f, 0.962f, 0.948f, 1.00f }, { 0.80f, 0.24f, 0.20f, 1.00f }, { 0.13f, 0.12f, 0.11f, 1.00f }, 8.0f },
};
static const int s_themeCount = (int)(sizeof(s_themes) / sizeof(s_themes[0]));

// ============================================================
//  Helpers
// ============================================================
static inline ImVec4 ToImVec4(const float c[4])  { return { c[0], c[1], c[2], c[3] }; }

static inline float  ClampF(float val, float minV, float maxV)
{
    return val < minV ? minV : (val > maxV ? maxV : val);
}

static inline ImVec4 Brighten(const ImVec4& c, float f)
{
    return { ClampF(c.x * f, 0.f, 1.f), ClampF(c.y * f, 0.f, 1.f), ClampF(c.z * f, 0.f, 1.f), c.w };
}

static inline ImVec4 Darken(const ImVec4& c, float f)
{
    return { ClampF(c.x * f, 0.f, 1.f), ClampF(c.y * f, 0.f, 1.f), ClampF(c.z * f, 0.f, 1.f), c.w };
}

static inline ImVec4 WithAlpha(const ImVec4& c, float a)
{
    return { c.x, c.y, c.z, ClampF(a, 0.f, 1.f) };
}

static inline ImVec4 Mix(const ImVec4& a, const ImVec4& b, float t)
{
    float tc = ClampF(t, 0.f, 1.f);
    return { a.x + (b.x - a.x) * tc, a.y + (b.y - a.y) * tc, a.z + (b.z - a.z) * tc, a.w + (b.w - a.w) * tc };
}

// ============================================================
//  Apply all settings to ImGuiStyle
// ============================================================
inline void UpdateImGuiStyle()
{
    XrUIManager::SetUIScale(s_dpiScale);
    XrUIManager::SetMediaPlayerVisible(s_showMediaPlayer);
    XrUIManager::SetWindowEffects(s_glowColor, s_glowWidth, s_glowStrength,
        s_glowEnabled, s_backgroundBlur, s_backgroundOpacity);
    ImGuiStyle& st = ImGui::GetStyle();

    const float r           = s_rounding;
    st.WindowRounding       = r;
    st.ChildRounding        = ClampF(r - 2.0f, 0.0f, 12.0f);
    st.FrameRounding        = ClampF(r - 3.0f, 0.0f, 10.0f);
    st.PopupRounding        = r;
    st.ScrollbarRounding    = 10.0f;
    st.GrabRounding         = ClampF(r - 3.0f, 0.0f, 10.0f);
    st.TabRounding          = ClampF(r - 2.0f, 0.0f, 10.0f);

    st.WindowBorderSize     = s_borderSize;
    st.FrameBorderSize      = 0.0f;
    st.PopupBorderSize      = s_borderSize;
    st.ChildBorderSize      = s_borderSize;
    st.TabBorderSize        = 0.0f;

    const float padY = ClampF(s_framePad,1.f,6.f), spacingY = ClampF(s_itemSpacing,1.f,6.f);
    st.FramePadding         = s_compact ? ImVec2(6.f, padY) : ImVec2(8.f, padY + 1.5f);
    st.ItemSpacing          = s_compact ? ImVec2(5.f, spacingY) : ImVec2(6.f, spacingY + 2.f);
    st.ItemInnerSpacing     = { 5.f, 3.f };
    st.CellPadding          = { 4.f, 2.f };
    st.WindowPadding        = { s_windowPad, s_windowPad };
    st.ScrollbarSize        = 13.0f;
    st.GrabMinSize          = 11.0f;
    st.IndentSpacing        = 18.0f;
    st.WindowTitleAlign     = { 0.0f, 0.5f };
    st.Alpha                = 1.f;
    st.AntiAliasedLines     = true;
    st.AntiAliasedLinesUseTex = true;
    st.AntiAliasedFill      = true;
    st.CurveTessellationTol = 0.8f;

    const float dpi = XrUIManager::GetUIScale();
    st.MotionSpeed = s_animations ? s_motionSpeed : 0.f;
    st.SmoothScroll = s_smoothScroll;
    st.ShadowSize = s_shadows ? 18.f*dpi : 0.f;
    st.LiquidGlass = s_glass ? ClampF(s_glassStrength, .1f, 1.f) : 0.f;
    st.CellPadding.x *= dpi; st.CellPadding.y *= dpi;
    st.WindowRounding *= dpi;
    st.ChildRounding *= dpi;
    st.FrameRounding *= dpi;
    st.PopupRounding *= dpi;
    st.ScrollbarRounding *= dpi;
    st.GrabRounding *= dpi;
    st.TabRounding *= dpi;
    st.WindowBorderSize *= dpi;
    st.FrameBorderSize *= dpi;
    st.PopupBorderSize *= dpi;
    st.ChildBorderSize *= dpi;
    st.TabBorderSize *= dpi;
    st.ScrollbarSize *= dpi;
    st.GrabMinSize *= dpi;
    st.IndentSpacing *= dpi;
    st.FramePadding.x *= dpi; st.FramePadding.y *= dpi;
    st.ItemSpacing.x *= dpi; st.ItemSpacing.y *= dpi;
    st.ItemInnerSpacing.x *= dpi; st.ItemInnerSpacing.y *= dpi;
    st.WindowPadding.x *= dpi; st.WindowPadding.y *= dpi;

    const ImVec4 accent     = ToImVec4(s_accent);
    const ImVec4 accentHov  = Brighten(accent, 1.18f);
    const ImVec4 accentAct  = Darken(accent, 0.78f);
    const ImVec4 bg         = ToImVec4(s_windowBg);
    const ImVec4 childBg    = ToImVec4(s_childBg);
    ImVec4 popupBg          = ToImVec4(s_popupBg);
    popupBg.w = ClampF(popupBg.w, 0.97f, 1.f); // text under a menu must not mix with it
    const ImVec4 txt        = ToImVec4(s_text);
    const ImVec4 txtDis     = ToImVec4(s_textDisabled);
    const ImVec4 border     = ToImVec4(s_border);
    const ImVec4 scrollbar  = ToImVec4(s_scrollbar);

    // Every surface is a step from the background towards the text: it stays visible on black, gray and light themes
    const auto surface = [&](float t) { ImVec4 c = Mix(bg, txt, t); c.w = 1.f; return c; };
    const auto tinted = [&](float t, float a) { ImVec4 c = Mix(Mix(bg, txt, t), accent, a); c.w = 1.f; return c; };
    ImVec4 opaque = bg; opaque.w = 1.f;

    ImVec4 colors[ImGuiCol_COUNT];
    for (int i = 0; i < ImGuiCol_COUNT; ++i) colors[i] = st.Colors[i];
    colors[ImGuiCol_Text]                  = txt;
    colors[ImGuiCol_TextDisabled]          = txtDis;
    colors[ImGuiCol_WindowBg]              = opaque;
    colors[ImGuiCol_ChildBg]               = childBg;
    colors[ImGuiCol_PopupBg]               = popupBg;
    colors[ImGuiCol_Border]                = border;
    colors[ImGuiCol_BorderShadow]          = { 0.f, 0.f, 0.f, 0.f };
    colors[ImGuiCol_FrameBg]               = surface(0.075f);
    colors[ImGuiCol_FrameBgHovered]        = surface(0.115f);
    colors[ImGuiCol_FrameBgActive]         = tinted(0.09f, 0.14f);
    colors[ImGuiCol_TitleBg]               = Darken(opaque, 0.80f);
    colors[ImGuiCol_TitleBgActive]         = Mix(Darken(opaque, 0.80f), accent, 0.045f);
    colors[ImGuiCol_TitleBgCollapsed]      = Darken(opaque, 0.70f);
    colors[ImGuiCol_MenuBarBg]             = Darken(opaque, 0.85f);
    colors[ImGuiCol_ScrollbarBg]           = scrollbar;
    colors[ImGuiCol_ScrollbarGrab]         = surface(0.26f);
    colors[ImGuiCol_ScrollbarGrabHovered]  = accent;
    colors[ImGuiCol_ScrollbarGrabActive]   = accentAct;
    colors[ImGuiCol_CheckMark]             = accent;
    colors[ImGuiCol_SliderGrab]            = accent;
    colors[ImGuiCol_SliderGrabActive]      = accentHov;
    colors[ImGuiCol_Button]                = surface(0.075f);
    colors[ImGuiCol_ButtonHovered]         = surface(0.145f);
    colors[ImGuiCol_ButtonActive]          = tinted(0.10f, 0.30f);
    colors[ImGuiCol_Header]                = tinted(0.06f, 0.16f);
    colors[ImGuiCol_HeaderHovered]         = surface(0.125f);
    colors[ImGuiCol_HeaderActive]          = tinted(0.10f, 0.30f);
    colors[ImGuiCol_Separator]             = WithAlpha(border, 0.70f);
    colors[ImGuiCol_SeparatorHovered]      = accent;
    colors[ImGuiCol_SeparatorActive]       = accentAct;
    colors[ImGuiCol_ResizeGrip]            = WithAlpha(accent, 0.20f);
    colors[ImGuiCol_ResizeGripHovered]     = WithAlpha(accent, 0.70f);
    colors[ImGuiCol_ResizeGripActive]      = accent;
    colors[ImGuiCol_Tab]                   = surface(0.035f);
    colors[ImGuiCol_TabHovered]            = surface(0.125f);
    colors[ImGuiCol_TabActive]             = tinted(0.06f, 0.14f);
    colors[ImGuiCol_TabUnfocused]          = surface(0.03f);
    colors[ImGuiCol_TabUnfocusedActive]    = surface(0.075f);
    colors[ImGuiCol_DockingPreview]        = WithAlpha(accent, 0.55f);
    colors[ImGuiCol_DockingEmptyBg]        = Darken(opaque, 0.60f);
    colors[ImGuiCol_PlotLines]             = accent;
    colors[ImGuiCol_PlotLinesHovered]      = accentHov;
    colors[ImGuiCol_PlotHistogram]         = accent;
    colors[ImGuiCol_PlotHistogramHovered]  = accentHov;
    colors[ImGuiCol_TableHeaderBg]         = surface(0.06f);
    colors[ImGuiCol_TableBorderStrong]     = WithAlpha(border, 0.85f);
    colors[ImGuiCol_TableBorderLight]      = WithAlpha(border, 0.45f);
    colors[ImGuiCol_TableRowBg]            = { 0.f, 0.f, 0.f, 0.f };
    colors[ImGuiCol_TableRowBgAlt]         = WithAlpha(txt, 0.025f);
    colors[ImGuiCol_TextSelectedBg]        = WithAlpha(accent, 0.38f);
    colors[ImGuiCol_DragDropTarget]        = accentHov;
    colors[ImGuiCol_NavHighlight]          = accent;
    colors[ImGuiCol_NavWindowingHighlight] = WithAlpha(accent, 0.75f);
    colors[ImGuiCol_NavWindowingDimBg]     = { 0.f, 0.f, 0.f, 0.40f };
    colors[ImGuiCol_ModalWindowDimBg]      = { 0.f, 0.f, 0.f, 0.55f };
    XrUIManager::SetThemeColors(colors);
    AutoSaveSettings();
}

// ============================================================
//  Apply a built-in theme
// ============================================================
static inline void ApplyTheme(int idx)
{
    if (idx < 0 || idx >= s_themeCount) return;
    const Theme& t = s_themes[idx];
    s_activeTheme = idx;
    for (int i = 0; i < 4; i++) {
        s_windowBg[i] = t.bg[i];
        s_accent[i]   = t.accent[i];
        s_text[i]     = t.text[i];
    }
    for (int i = 0; i < 3; i++) {
        s_childBg[i]   = ClampF(t.bg[i] + 0.04f, 0.0f, 1.0f);
        s_popupBg[i]   = ClampF(t.bg[i] + 0.02f, 0.0f, 1.0f);
        s_border[i]    = ClampF(t.bg[i] + 0.18f, 0.0f, 1.0f);
        s_scrollbar[i] = t.bg[i] * 0.65f;
    }
    if (t.bg[0] > 0.5f)
        for (int i = 0; i < 3; i++)
        {
            s_childBg[i] = ClampF(t.bg[i] - 0.015f, 0.0f, 1.0f);
            s_border[i] = t.bg[i] * 0.82f;
            s_scrollbar[i] = t.bg[i] * 0.96f;
        }
    s_childBg[3]   = 0.60f;
    s_popupBg[3]   = 0.96f;
    s_border[3]    = 0.65f;
    s_scrollbar[3] = 1.00f;

    for (int i = 0; i < 3; i++)
        s_textDisabled[i] = t.bg[i] + (t.text[i] - t.bg[i]) * (t.bg[0] > 0.5f ? 0.60f : 0.50f);
    s_textDisabled[3] = 1.00f;

    if (idx == 14)
    {
        for (int i = 0; i < 3; ++i)
        {
            s_childBg[i] = t.bg[i] + 0.01f;
            s_popupBg[i] = t.bg[i] + 0.03f;
            s_border[i] = i == 2 ? 0.18f : 0.16f;
        }
        s_childBg[3] = s_popupBg[3] = s_border[3] = 1.f;
        s_framePad = 2.f; s_itemSpacing = 2.f; s_windowPad = 10.f;
        s_borderSize = 1.f; s_alpha = 1.f;
    }
    s_rounding     = t.rounding;
    for (int i = 0; i < 4; ++i) s_glowColor[i] = t.accent[i];
    UpdateImGuiStyle();
}

// ============================================================
//  Save / Load
// ============================================================
inline std::string SerializeSettings()
{
    std::ostringstream f;
    f << "v6\n";
    auto w4 = [&](const float c[4]) { f << c[0] << " " << c[1] << " " << c[2] << " " << c[3] << "\n"; };
    w4(s_windowBg); w4(s_childBg); w4(s_popupBg);
    w4(s_accent); w4(s_text); w4(s_textDisabled); w4(s_border); w4(s_scrollbar);
    f << s_rounding << "\n" << s_framePad << "\n" << s_itemSpacing << "\n"
      << s_windowPad << "\n" << s_borderSize << "\n" << s_alpha << "\n";
    f << s_activeTheme << "\n";
    w4(s_glowColor);
    f << s_glowEnabled << " " << s_glowWidth << " " << s_glowStrength << "\n"
      << s_backgroundBlur << " " << s_backgroundOpacity << "\n";
    f << s_dpiScale << "\n";
    f << s_showMediaPlayer << "\n";
    return f.str();
}
inline void SaveSettings()
{
    const std::wstring path = SettingsPath();
    if (path.empty()) return;
    const std::string settings = SerializeSettings();
    const std::wstring temporary = path + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    std::ofstream f(temporary.c_str(), std::ios::binary | std::ios::trunc);
    if (!f) return;
    f.write(settings.data(), settings.size());
    f.close();
    if (f && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        s_savedSettings = settings;
    else DeleteFileW(temporary.c_str());
}
inline std::string SerializeBehavior()
{
    std::ostringstream f;
    f << "ui2\n" << s_animations << " " << s_motionSpeed << " " << s_smoothScroll << " " << s_shadows << " " << s_compact
      << " " << s_glass << " " << s_glassStrength << "\n";
    return f.str();
}
static std::string s_savedBehavior;
inline void LoadBehavior()
{
    std::ifstream f(SettingsFile(L"ui.cfg").c_str());
    std::string tag; bool animations, smooth, shadows, compact; float speed;
    // ui1 has no glass, ui2 adds it at the end
    if (f >> tag >> animations >> speed >> smooth >> shadows >> compact && (tag == "ui1" || tag == "ui2") && std::isfinite(speed))
    {
        s_animations = animations; s_motionSpeed = ClampF(speed, 0.4f, 2.5f);
        s_smoothScroll = smooth; s_shadows = shadows; s_compact = compact;
        bool glass; float strength;
        if (tag == "ui2" && f >> glass >> strength && std::isfinite(strength))
        {
            s_glass = glass;
            s_glassStrength = ClampF(strength, .1f, 1.f);
        }
    }
    s_savedBehavior = SerializeBehavior();
}

// ---- themes of the user: Documents / X-Ray SDK / themes / *.cfg
struct UserTheme
{
    std::wstring file;
    std::string name;
    float bg[4], accent[4], text[4];
};
static std::vector<UserTheme> s_userThemes;
static char s_userThemeName[64] = {};

inline bool ReadThemeValues(std::istream& f, std::vector<float>& values)
{
    std::string tag; f >> tag;
    if (tag.size() < 2 || tag[0] != 'v') return false;
    values.resize(38);
    for (float& value : values)
        if (!(f >> value) || !std::isfinite(value)) return false;
    return true;
}
inline void RefreshUserThemes()
{
    s_userThemes.clear();
    const std::wstring directory = SettingsFile(L"themes");
    WIN32_FIND_DATAW data;
    HANDLE search = FindFirstFileW((directory + L"\\*.cfg").c_str(), &data);
    if (search == INVALID_HANDLE_VALUE) return;
    do
    {
        UserTheme theme;
        theme.file = directory + L"\\" + data.cFileName;
        std::ifstream f(theme.file.c_str());
        std::vector<float> values;
        if (!f || !ReadThemeValues(f, values)) continue;
        for (int i = 0; i < 4; ++i) { theme.bg[i] = values[i]; theme.accent[i] = values[12 + i]; theme.text[i] = values[16 + i]; }
        const std::wstring name(data.cFileName, wcslen(data.cFileName) - 4);
        char utf8[256] = {};
        WideCharToMultiByte(CP_UTF8, 0, name.c_str(), -1, utf8, sizeof(utf8) - 1, nullptr, nullptr);
        theme.name = utf8;
        s_userThemes.push_back(theme);
    } while (FindNextFileW(search, &data));
    FindClose(search);
}
inline bool SaveUserTheme(const char* name)
{
    const std::wstring directory = SettingsFile(L"themes");
    if (!CreateDirectoryW(directory.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
    wchar_t wide[128] = {};
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wide, 127);
    for (wchar_t* c = wide; *c; ++c) if (*c < 32 || wcschr(L"\\/:*?\"<>|", *c)) *c = L'_';
    std::ofstream f((directory + L"\\" + wide + L".cfg").c_str(), std::ios::binary | std::ios::trunc);
    f << SerializeSettings();
    f.close();
    RefreshUserThemes();
    return !f.fail();
}
inline void ApplyUserTheme(const UserTheme& theme)
{
    std::ifstream f(theme.file.c_str());
    std::vector<float> values;
    if (!f || !ReadThemeValues(f, values)) return;
    float* targets[] = { s_windowBg, s_childBg, s_popupBg, s_accent, s_text, s_textDisabled, s_border, s_scrollbar };
    for (int t = 0; t < 8; ++t)
        for (int i = 0; i < 4; ++i) targets[t][i] = values[t * 4 + i];
    s_rounding = ClampF(values[32], 0.f, 14.f);
    s_framePad = ClampF(values[33], 1.f, 6.f);
    s_itemSpacing = ClampF(values[34], 1.f, 6.f);
    s_windowPad = ClampF(values[35], 4.f, 24.f);
    s_borderSize = ClampF(values[36], 0.f, 2.f);
    s_activeTheme = -1;
    UpdateImGuiStyle();
}

inline void AutoSaveSettings()
{
    const std::string behavior = SerializeBehavior();
    if (!s_savedBehavior.empty() && behavior != s_savedBehavior)
    {
        std::ofstream f(SettingsFile(L"ui.cfg").c_str(), std::ios::binary | std::ios::trunc);
        f << behavior;
        s_savedBehavior = behavior;
    }
    if (SerializeSettings() != s_savedSettings) SaveSettings();
}
inline void ResetDefaults();
inline void LoadSettings()
{
    LoadBehavior();
    const std::wstring path = SettingsPath();
    std::ifstream f(path.c_str());
    // A distributed SDK must never import the packager's personal palette.
    // Only this Windows user's Documents file can override Lunar.
    if (!f.is_open()) { ResetDefaults(); return; }
    const auto useDefaults = [&]() { f.close(); ResetDefaults(); };
    std::string tag; f >> tag;
    if (tag != "v3" && tag != "v4" && tag != "v5" && tag != "v6") { useDefaults(); return; }
    // Validate the complete file before changing the live palette.
    std::ostringstream contents; contents << f.rdbuf();
    std::istringstream check(contents.str());
    const int fieldCount = tag == "v3" ? 39 : tag == "v4" ? 48 : tag == "v5" ? 49 : 50;
    for (int i = 0; i < fieldCount; ++i)
    {
        double value = 0;
        if (!(check >> value) || !std::isfinite(value)) { useDefaults(); return; }
        if (i == 38 && (value < -1 || value >= s_themeCount || value != std::floor(value))) { useDefaults(); return; }
        if ((i == 43 || i == 46 || i == 49) && value != 0 && value != 1) { useDefaults(); return; }
    }
    f.clear(); f.seekg(0); f >> tag;
    auto r4 = [&](float c[4]) { f >> c[0] >> c[1] >> c[2] >> c[3]; };
    r4(s_windowBg); r4(s_childBg); r4(s_popupBg);
    r4(s_accent); r4(s_text); r4(s_textDisabled); r4(s_border); r4(s_scrollbar);
    f >> s_rounding >> s_framePad >> s_itemSpacing >> s_windowPad >> s_borderSize >> s_alpha;
    f >> s_activeTheme;
    if (tag == "v4" || tag == "v5" || tag == "v6")
    {
        r4(s_glowColor);
        f >> s_glowEnabled >> s_glowWidth >> s_glowStrength >> s_backgroundBlur >> s_backgroundOpacity;
    }
    else for (int i = 0; i < 4; ++i) s_glowColor[i] = s_accent[i];
    s_dpiScale = 1.f;
    if (tag == "v5" || tag == "v6") f >> s_dpiScale;
    s_showMediaPlayer = true;
    if (tag == "v6") f >> s_showMediaPlayer;
    if (!std::isfinite(s_dpiScale)) s_dpiScale = 1.f;
    s_dpiScale = ClampF(s_dpiScale,.75f,2.f);
    s_glowEnabled = false;
    s_backgroundBlur = false;
    s_backgroundOpacity = s_alpha = 1.f;
    s_framePad = ClampF(s_framePad,1.f,6.f);
    s_itemSpacing = ClampF(s_itemSpacing,1.f,6.f);
    s_glowWidth = ClampF(s_glowWidth, 0.f, 48.f);
    s_glowStrength = ClampF(s_glowStrength, 0.f, 1.f);
    s_backgroundOpacity = ClampF(s_backgroundOpacity, .2f, 1.f);
    f.close();
    UpdateImGuiStyle();
}

inline void ResetDefaults()
{
    s_showMediaPlayer = true;
    s_dpiScale = 1.f;
    s_glowEnabled = false; s_glowWidth = 0.f; s_glowStrength = 0.f;
    s_backgroundBlur = false; s_backgroundOpacity = 1.f;
    ApplyTheme(14);
}

// ============================================================
//  Public API
// ============================================================
inline void Enable()  { s_showGui = true;  }
inline void Disable() { s_showGui = false; }
inline bool IsOpen()  { return s_showGui;  }

// ============================================================
//  Helper: Thin separator with spacing
// ============================================================
static inline void ThinSeparator()
{
    ImGui::Spacing();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, { 0, 0 });
    ImGui::Separator();
    ImGui::PopStyleVar();
    ImGui::Spacing();
}

// ============================================================
//  Helper: Section label
// ============================================================
static inline void SectionLabel(const char* txt)
{
    ImVec4 tc = ToImVec4(s_accent);
    ImGui::PushStyleColor(ImGuiCol_Text, Brighten(tc, 1.10f));
    ImGui::TextUnformatted(txt);
    ImGui::PopStyleColor();
    ImGui::Separator();
    ImGui::Spacing();
}

// ============================================================
//  Render
// ============================================================

// A miniature of the workspace painted with the colors of the theme
static inline bool ThemeCard(const char* id, const char* name, const float bg[4], const float accent[4], const float text[4], float rounding, bool active, float width)
{
    const float dpi = XrUIManager::GetUIScale(), height = 92.f * dpi;
    ImGui::PushID(id);
    const bool pressed = ImGui::InvisibleButton("card", ImVec2(width, height));
    const bool hovered = ImGui::IsItemHovered();
    ImGuiStorage* storage = ImGui::GetStateStorage();
    const float over = ModernUI::AnimateState(storage, ImGui::GetID("over"), hovered, 14.f);
    const float on = ModernUI::AnimateState(storage, ImGui::GetID("on"), active, 12.f);
    const float lift = (over - ModernUI::AnimateState(storage, ImGui::GetID("down"), ImGui::IsItemActive(), 24.f)) * 2.f * dpi;
    ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    min.y -= lift; max.y -= lift;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float r = 8.f * dpi, inner = ClampF(rounding, 0.f, 8.f) * .5f * dpi;
    const ImVec4 cBg(bg[0], bg[1], bg[2], 1.f), cAccent(accent[0], accent[1], accent[2], 1.f), cText(text[0], text[1], text[2], 1.f);
    const auto color = [](const ImVec4& c) { return ImGui::GetColorU32(c); };
    if (over > 0.f) ModernUI::Shadow(draw, min, max, r, 10.f * dpi, over);
    draw->AddRectFilled(min, max, color(cBg), r);
    // Caption, a panel, controls
    draw->AddRectFilled(min, ImVec2(max.x, min.y + 15.f * dpi), color(Darken(cBg, .75f)), r, ImDrawFlags_RoundCornersTop);
    draw->AddCircleFilled(ImVec2(min.x + 10.f * dpi, min.y + 7.5f * dpi), 2.5f * dpi, color(cAccent));
    const float side = width * .3f;
    draw->AddRectFilled(ImVec2(min.x + 7.f * dpi, min.y + 21.f * dpi), ImVec2(min.x + side, max.y - 27.f * dpi), color(Mix(cBg, cText, .07f)), inner);
    for (int i = 0; i < 3; ++i)
        draw->AddRectFilled(ImVec2(min.x + 12.f * dpi, min.y + (27.f + i * 8.f) * dpi), ImVec2(min.x + side - (6.f + i * 5.f) * dpi, min.y + (30.f + i * 8.f) * dpi),
            color(i == 1 ? cAccent : Mix(cBg, cText, .4f)), 1.f);
    draw->AddRectFilled(ImVec2(min.x + side + 7.f * dpi, min.y + 21.f * dpi), ImVec2(max.x - 7.f * dpi, min.y + 45.f * dpi), color(Mix(cBg, cText, .12f)), inner);
    draw->AddRectFilled(ImVec2(min.x + side + 7.f * dpi, min.y + 51.f * dpi), ImVec2(min.x + side + 7.f * dpi + (width - side - 14.f * dpi) * (.45f + .25f * over), min.y + 60.f * dpi), color(cAccent), inner);
    draw->AddText(ImVec2(min.x + 9.f * dpi, max.y - 8.f * dpi - ImGui::GetFontSize()), color(cText), name);
    const ImVec4 outline = Mix(ToImVec4(s_border), cAccent, over > on ? over : on);
    draw->AddRect(min, max, color(outline), r, 0, 1.f + on);
    if (on > 0.f)
    {
        const ImVec2 c(max.x - 14.f * dpi, max.y - 8.f * dpi - ImGui::GetFontSize() * .5f);
        draw->AddCircleFilled(c, 8.f * dpi * on, color(cAccent), 20);
        ModernUI::DrawPath(ModernUI::IconPath("Check"), ImVec2(c.x - 6.f * dpi, c.y - 6.f * dpi), 12.f * dpi, color(ModernUI::Alpha(ModernUI::Contrast(cAccent), on)));
    }
    ImGui::PopID();
    return pressed;
}

// Cards in as many columns as the space allows
struct CardGrid
{
    float width, gap; int columns, index = 0;
    explicit CardGrid(float available)
    {
        const float dpi = XrUIManager::GetUIScale();
        gap = 10.f * dpi;
        columns = int((available + gap) / (150.f * dpi + gap));
        if (columns < 1) columns = 1;
        width = floorf((available - gap * (columns - 1)) / columns);
    }
    void Next()
    {
        if (index % columns) ImGui::SameLine(0, gap);
        else if (index) ImGui::Dummy(ImVec2(0, gap * .4f));
        ++index;
    }
};

inline void Render()
{
    if (GetAsyncKeyState(VK_INSERT) & 1)
        s_showGui = !s_showGui;
    if (!s_showGui) return;

    const float dpi = XrUIManager::GetUIScale();
    ImGui::SetNextWindowSize(ImVec2(780.f * dpi, 620.f * dpi), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(560.f * dpi, 380.f * dpi), ImVec2(1400.f * dpi, 1400.f * dpi));
    if (!ImGui::Begin("Appearance", &s_showGui, ImGuiWindowFlags_NoDocking)) { ImGui::End(); return; }

    // Pages on the left, the accent marker slides between them
    struct Page { const char* name; const char* icon; const char* text; };
    static const Page pages[] = {
        {"Themes", "Palette", "Pick a ready look or keep your own."},
        {"Colors", "Sun", "Fine-tune every color of the interface."},
        {"Layout", "Panel", "Size, density and shape of panels and controls."},
        {"Motion", "Motion", "Animations, shadows and glass."},
        {"Sound", "Sound", "What message boxes sound like."},
        {"Discord", "Chat", "What your Discord profile shows while you work."},
        {"Config", "Settings", "Where the settings live, and a fresh start."}};
    static int page = 0;
    static float marker = -1.f, appear = 1.f;
    const ImGuiStyle& style = ImGui::GetStyle();
    const float menuWidth = 160.f * dpi, row = 36.f * dpi;
    ImGui::BeginChild("Pages", ImVec2(menuWidth, 0), false, ImGuiWindowFlags_NoScrollbar);
    {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        marker = marker < 0.f ? page * row : ModernUI::Step(marker, page * row, 18.f);
        const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
        draw->AddRectFilled(ImVec2(origin.x, origin.y + marker), ImVec2(origin.x + menuWidth - 6.f * dpi, origin.y + marker + row - 4.f * dpi),
            ImGui::GetColorU32(ModernUI::Alpha(accent, .14f)), 9.f * dpi);
        draw->AddRectFilled(ImVec2(origin.x, origin.y + marker + 9.f * dpi), ImVec2(origin.x + 3.f * dpi, origin.y + marker + row - 13.f * dpi),
            ImGui::GetColorU32(accent), 1.5f * dpi);
        for (int i = 0; i < IM_ARRAYSIZE(pages); ++i)
        {
            ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + i * row));
            if (ImGui::InvisibleButton(pages[i].name, ImVec2(menuWidth - 6.f * dpi, row - 4.f * dpi)) && page != i) { page = i; appear = 0.f; }
            const bool hovered = ImGui::IsItemHovered();
            const float over = ModernUI::AnimateState(ImGui::GetStateStorage(), ImGui::GetID(pages[i].name) ^ 0x51AD9C33u, hovered || page == i);
            if (hovered && page != i)
                draw->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_ButtonHovered], .6f)), 9.f * dpi);
            const ImU32 ink = ImGui::GetColorU32(ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], over));
            const float font = ImGui::GetFontSize(), y = origin.y + i * row + (row - 4.f * dpi - font) * .5f;
            ModernUI::DrawPath(ModernUI::IconPath(pages[i].icon), ImVec2(origin.x + 14.f * dpi, y), font, page == i ? ImGui::GetColorU32(accent) : ink);
            draw->AddText(page == i ? ModernUI::BoldFont() : ImGui::GetFont(), font, ImVec2(origin.x + 24.f * dpi + font, y), ink, ModernUI::DisplayText(pages[i].name));
        }
    }
    ImGui::EndChild();
    // A thin line between the menu and the page
    {
        const ImVec2 p = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x + 6.f * dpi, ImGui::GetItemRectMin().y), ImVec2(p.x + 6.f * dpi, p.y),
            ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_Text], .07f)));
    }
    ImGui::SameLine(0, 14.f * dpi);
    appear = ModernUI::Step(appear, 1.f, 12.f);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, style.Alpha * appear);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (1.f - appear) * 14.f * dpi);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.f * dpi, 2.f * dpi));
    ImGui::BeginChild("Page", ImVec2(0, 0), false, ImGuiWindowFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    // Controls of the page are a little roomier than the compact panels of the editor
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2((std::max)(style.FramePadding.x, 8.f * dpi), (std::max)(style.FramePadding.y, 5.f * dpi)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2((std::max)(style.ItemSpacing.x, 8.f * dpi), (std::max)(style.ItemSpacing.y, 6.f * dpi)));
    SettingsUI::PageHeader(pages[page].name, pages[page].text);
    bool changed = false;
    switch (page)
    {
    case 0:
    {
        SettingsUI::BeginCard("builtin", "Built-in themes", "Palette", "A click applies the theme to every editor of the SDK");
        {
            CardGrid grid(SettingsUI::InnerWidth());
            for (int i = 0; i < s_themeCount; ++i)
            {
                grid.Next();
                char id[16]; _snprintf(id, sizeof(id), "t%d", i);
                if (ThemeCard(id, s_themes[i].name, s_themes[i].bg, s_themes[i].accent, s_themes[i].text, s_themes[i].rounding, i == s_activeTheme, grid.width))
                    ApplyTheme(i);
            }
        }
        SettingsUI::EndCard();

        SettingsUI::BeginCard("mine", "My themes", "Star", "Save the current colors under a name");
        static bool loaded = false;
        if (!loaded) { loaded = true; RefreshUserThemes(); }
        {
            const float button = 120.f * dpi;
            ImGui::SetNextItemWidth(SettingsUI::InnerWidth() - button - style.ItemSpacing.x);
            const bool enter = ImGui::InputTextWithHint("##name", "Name of the current theme", s_userThemeName, sizeof(s_userThemeName), ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::SameLine();
            ImGui::BeginDisabled(!s_userThemeName[0]);
            if ((SettingsUI::PrimaryButton("Save theme", ImVec2(button, 0)) || enter) && s_userThemeName[0])
            {
                if (SaveUserTheme(s_userThemeName)) XrUIManager::Toast(EUIToast::Success, "Theme saved", s_userThemeName, "theme");
                else XrUIManager::Toast(EUIToast::Error, "Cannot save the theme", s_userThemeName, "theme");
                s_userThemeName[0] = 0;
            }
            ImGui::EndDisabled();
        }
        ImGui::Dummy(ImVec2(0, 4.f * dpi));
        if (s_userThemes.empty()) SettingsUI::Note("No saved themes yet. Change the colors and save them here.");
        else
        {
            CardGrid mine(SettingsUI::InnerWidth());
            int remove = -1;
            for (int i = 0; i < int(s_userThemes.size()); ++i)
            {
                mine.Next();
                const UserTheme theme = s_userThemes[i];
                ImGui::PushID(i);
                const bool current = !memcmp(theme.bg, s_windowBg, sizeof(theme.bg)) && !memcmp(theme.accent, s_accent, sizeof(theme.accent)) && !memcmp(theme.text, s_text, sizeof(theme.text));
                if (ThemeCard("mine", theme.name.c_str(), theme.bg, theme.accent, theme.text, 8.f, current, mine.width)) ApplyUserTheme(theme);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Right click for actions");
                if (ImGui::BeginPopupContextItem("actions"))
                {
                    if (ImGui::MenuItem("Delete theme")) remove = i;
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
            if (remove >= 0)
            {
                DeleteFileW(s_userThemes[remove].file.c_str());
                RefreshUserThemes();
            }
        }
        SettingsUI::EndCard();
        break;
    }
    case 1:
    {
        const auto color = [&](const char* label, const char* tip, float c[4])
        {
            SettingsUI::Row(label, tip, 200.f * dpi);
            if (SettingsUI::ColorField(label, c))
            {
                changed = true;
                s_activeTheme = -1;
            }
            SettingsUI::RowEnd();
        };
        SettingsUI::BeginCard("accent", "Accent", "Palette");
        color("Accent", "Selection, sliders, marks and highlights", s_accent);
        SettingsUI::EndCard();
        SettingsUI::BeginCard("surfaces", "Surfaces", "Layers");
        color("Background", "Panels and windows, other surfaces are made of it", s_windowBg);
        color("Inner panels", "Lists and nested areas", s_childBg);
        color("Popups", "Menus and tooltips", s_popupBg);
        color("Borders", "Outlines and separators", s_border);
        color("Scrollbar track", "Shown under the cursor", s_scrollbar);
        SettingsUI::EndCard();
        SettingsUI::BeginCard("text", "Text", "Log");
        color("Text", "Main text", s_text);
        color("Secondary text", "Hints and inactive items", s_textDisabled);
        SettingsUI::EndCard();
        break;
    }
    case 2:
    {
        SettingsUI::BeginCard("scale", "Scale and density", "Zoom");
        SettingsUI::Row("UI scale", "Size of text and controls in every editor");
        {
            float percent = s_dpiScale * 100.f;
            const float reset = 58.f * dpi;
            ImGui::SetNextItemWidth(ImGui::CalcItemWidth() - reset - style.ItemSpacing.x);
            if (ImGui::SliderFloat("##scale", &percent, 75.f, 200.f, "%.0f%%")) { s_dpiScale = percent / 100.f; changed = true; }
            ImGui::SameLine();
            ImGui::BeginDisabled(s_dpiScale == 1.f);
            if (ImGui::Button("100%", ImVec2(reset, 0))) { s_dpiScale = 1.f; changed = true; }
            ImGui::EndDisabled();
        }
        SettingsUI::RowEnd();
        SettingsUI::Row("Density", "Compact fits more rows into panels");
        {
            static const char* const density[] = { "Comfortable", "Compact" };
            int value = s_compact ? 1 : 0;
            if (SettingsUI::Segmented("density", &value, density, 2)) { s_compact = value == 1; changed = true; }
        }
        SettingsUI::RowEnd();
        SettingsUI::EndCard();

        SettingsUI::BeginCard("shape", "Shape", "Panel");
        struct Shape { const char* label; float round, border; };
        static const Shape shapes[] = { {"Flat",0.f,1.f}, {"Soft",5.f,1.f}, {"Rounded",8.f,1.f}, {"Capsule",12.f,0.f}, {"Borderless",6.f,0.f} };
        static const char* const shapeNames[] = { "Flat", "Soft", "Rounded", "Capsule", "Borderless" };
        SettingsUI::Row("Preset", "A starting point for the values below", 360.f * dpi);
        {
            int preset = -1;
            for (int i = 0; i < IM_ARRAYSIZE(shapes); ++i)
                if (fabsf(s_rounding - shapes[i].round) < .01f && fabsf(s_borderSize - shapes[i].border) < .01f) preset = i;
            if (SettingsUI::Segmented("preset", &preset, shapeNames, IM_ARRAYSIZE(shapes)))
            {
                s_rounding = shapes[preset].round; s_borderSize = shapes[preset].border; changed = true;
            }
        }
        SettingsUI::RowEnd();
        const auto slider = [&](const char* label, const char* hint, float* value, float min, float max, const char* format)
        {
            SettingsUI::Row(label, hint);
            ImGui::PushID(label);
            const bool moved = ImGui::SliderFloat("##value", value, min, max, format);
            ImGui::PopID();
            SettingsUI::RowEnd();
            return moved;
        };
        if (slider("Rounding", "Corners of panels and controls", &s_rounding, 0.f, 14.f, "%.0f px")) { changed = true; s_activeTheme = -1; }
        if (slider("Control height", "Inner space of buttons and fields", &s_framePad, 1.f, 6.f, "%.0f px")) changed = true;
        if (slider("Row spacing", "Space between rows of a panel", &s_itemSpacing, 1.f, 6.f, "%.0f px")) changed = true;
        if (slider("Panel padding", "Space between the edge of a panel and its content", &s_windowPad, 4.f, 24.f, "%.0f px")) changed = true;
        if (slider("Border", "Thickness of outlines", &s_borderSize, 0.f, 2.f, "%.1f px")) changed = true;
        SettingsUI::EndCard();

        SettingsUI::BeginCard("caption", "Title bar", "Window");
        SettingsUI::Row("Media player", "Music controls next to the menus", SettingsUI::SwitchWidth());
        if (SettingsUI::Switch("##media", &s_showMediaPlayer)) changed = true;
        SettingsUI::RowEnd();
        SettingsUI::EndCard();
        break;
    }
    case 3:
    {
        SettingsUI::BeginCard("animations", "Animations", "Motion");
        SettingsUI::Row("Animate the interface", "Panels, lists and buttons move smoothly", SettingsUI::SwitchWidth());
        if (SettingsUI::Switch("##animate", &s_animations)) changed = true;
        SettingsUI::RowEnd();
        ImGui::BeginDisabled(!s_animations);
        SettingsUI::Row("Speed", "How fast the animations play");
        if (ImGui::SliderFloat("##speed", &s_motionSpeed, .4f, 2.5f, "x%.1f")) changed = true;
        SettingsUI::RowEnd();
        SettingsUI::Row("Smooth scrolling", "Lists glide to the new position", SettingsUI::SwitchWidth());
        if (SettingsUI::Switch("##scroll", &s_smoothScroll)) changed = true;
        SettingsUI::RowEnd();
        ImGui::EndDisabled();
        SettingsUI::EndCard();

        SettingsUI::BeginCard("depth", "Depth", "Layers");
        SettingsUI::Row("Shadows", "Under windows and menus", SettingsUI::SwitchWidth());
        if (SettingsUI::Switch("##shadows", &s_shadows)) changed = true;
        SettingsUI::RowEnd();
        SettingsUI::Row("Liquid Glass", "Experimental: floating windows, menus and tooltips show what is behind them, blurred", SettingsUI::SwitchWidth());
        if (SettingsUI::Switch("##glass", &s_glass)) changed = true;
        SettingsUI::RowEnd();
        ImGui::BeginDisabled(!s_glass);
        SettingsUI::Row("Glass strength", "How much of the background shows through");
        if (ImGui::SliderFloat("##glass_strength", &s_glassStrength, .1f, 1.f, "%.2f")) changed = true;
        SettingsUI::RowEnd();
        ImGui::EndDisabled();
        SettingsUI::EndCard();

        // Everything on this page can be tried at once
        SettingsUI::BeginCard("preview", "Preview", "Eye", "Try the settings above on real controls");
        static bool sample = true; static float value = .4f; static int choice = 1;
        SettingsUI::Row("Switch", nullptr, SettingsUI::SwitchWidth());
        SettingsUI::Switch("##sample", &sample);
        SettingsUI::RowEnd();
        SettingsUI::Row("Slider");
        ImGui::SliderFloat("##sample_slider", &value, 0.f, 1.f);
        SettingsUI::RowEnd();
        SettingsUI::Row("List");
        ImGui::Combo("##sample_list", &choice, "Cordon\0Agroprom\0Pripyat\0Chernobyl NPP\0");
        SettingsUI::RowEnd();
        SettingsUI::Row("Notification", nullptr, 180.f * dpi);
        if (ImGui::Button("Show a notification", ImVec2(SettingsUI::Rest(), 0))) XrUIManager::Toast(EUIToast::Success, "Notification", "It looks like this.", "sample");
        SettingsUI::RowEnd();
        SettingsUI::EndCard();
        break;
    }
    case 4:
        if (SDKDialogs::DrawSoundSettings() && EPrefs) EPrefs->Save();
        break;
    case 5:
        FarkashedDiscord::DrawSettings();
        break;
    default:
    {
        SettingsUI::BeginCard("file", "Settings file", "Save", "Documents / X-Ray SDK / theme.cfg");
        SettingsUI::Row("Automatic saving", "Changes are saved at once and shared by all editors of the SDK", 230.f * dpi);
        if (ImGui::Button("Save now", ImVec2(110.f * dpi, 0))) { SaveSettings(); XrUIManager::Toast(EUIToast::Success, "Settings saved", "", "theme"); }
        ImGui::SameLine();
        if (ImGui::Button("Reload", ImVec2(110.f * dpi, 0))) LoadSettings();
        SettingsUI::RowEnd();
        SettingsUI::EndCard();

        SettingsUI::BeginCard("reset", "Reset", "Refresh");
        SettingsUI::Row("Reset to defaults", "Theme, layout and motion return to how they were after installation", 160.f * dpi);
        if (ImGui::Button("Reset", ImVec2(SettingsUI::Rest(), 0)))
        {
            s_animations = s_smoothScroll = s_shadows = true;
            s_motionSpeed = 1.f; s_compact = false;
            s_glass = false; s_glassStrength = .7f;
            ResetDefaults();
        }
        SettingsUI::RowEnd();
        SettingsUI::EndCard();
        break;
    }
    }
    ImGui::PopStyleVar(2);
    ImGui::EndChild();
    ImGui::PopStyleVar();
    if (changed) UpdateImGuiStyle();
    ImGui::End();
}

} // namespace Colors
