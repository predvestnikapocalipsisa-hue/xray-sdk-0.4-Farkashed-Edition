#include "SDKMessageBox.h"
#include "Platform.h"
#include "Updates.h"
#include "EditorHost.h"
#include "DiscordPresence.h"
#include "../LauncherAssets/ResourceIds.h"
#include "RecentFiles.h"
#include "ResourceInstaller.h"
#include "../SDKRuntime/InGame/RuntimeSetup.h"
#include "../SDKRuntime/InGame/ExternalEngine.h"
#include "imgui.h"
#include "../Editors/XrEUI/ModernUI.h"
#include "../Editors/XrEUI/SDKLocalization.h"
#include "../Editors/XrEUI/SDKBackdrop.h"
#include <fstream>
#include <shlobj.h>
#include "imgui_impl_dx9.h"
#include "imgui_impl_win32.h"
#include <array>
#include <cfloat>
#include <cmath>
#include <cwctype>
#include <functional>
#include <cstdio>
#include <unordered_map>
#include <utility>

namespace
{
    struct Editor
    {
        const wchar_t* id;
        const wchar_t* executable;
        unsigned icon;
        const char* label;
        const char* description;
    };

    const std::array<Editor, 4> Editors = {{
        { L"actor", L"ActorEditor.dll", IDR_LAUNCHER_ACTOR, "ACTOR EDITOR", "Models and animations" },
        { L"level", L"LevelEditor.dll", IDR_LAUNCHER_LEVEL, "LEVEL EDITOR", "Levels and scenes" },
        { L"particle", L"ParticleEditor.dll", IDR_LAUNCHER_PARTICLE, "PARTICLE EDITOR", "Effects and libraries" },
        { L"shader", L"ShaderEditor.dll", IDR_LAUNCHER_SHADER, "SHADER EDITOR", "Shaders and materials" }
    }};

    const size_t LevelEditorIndex = 1;

    std::string Utf8(const std::wstring& value)
    {
        if (value.empty())
            return {};
        const int length = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), int(value.size()), nullptr, 0, nullptr, nullptr);
        std::string result(length, '\0');
        WideCharToMultiByte(CP_UTF8, 0, value.c_str(), int(value.size()), &result[0], length, nullptr, nullptr);
        return result;
    }

    std::wstring FileName(const std::wstring& path)
    {
        return path.substr(path.find_last_of(L"\\/") + 1);
    }

    std::wstring EditorForFile(const std::wstring& path)
    {
        std::wstring name = FileName(path);
        std::transform(name.begin(), name.end(), name.begin(), [](wchar_t c) { return wchar_t(towlower(c)); });
        const auto dot = name.find_last_of(L'.');
        const std::wstring extension = dot == std::wstring::npos ? L"" : name.substr(dot);
        if (extension == L".level")
            return L"level";
        if (extension == L".object")
            return L"actor";
        // These .xr files belong to other SDK subsystems, not to the particle loader.
        if (extension == L".xr" && name != L"shaders.xr" && name != L"shaders_xrlc.xr" &&
            name != L"gamemtl.xr" && name != L"lanims.xr" && name != L"senvironment.xr")
            return L"particle";
        return {};
    }

    const Editor* FindEditor(const std::wstring& id)
    {
        for (const auto& editor : Editors)
            if (id == editor.id)
                return &editor;
        return nullptr;
    }

    void ImportLegacyHistory(const std::wstring& directory)
    {
        // Import the existing default SDK preference files once per installation.
        unsigned hash = 2166136261u;
        for (wchar_t c : directory)
            hash = (hash ^ unsigned(towlower(c))) * 16777619u;
        const std::wstring key = L"ImportedLegacy_" + std::to_wstring(hash);
        if (FarkashedLauncher::Setting(key.c_str()) == L"1")
            return;
        bool found = false;
        for (const wchar_t* editor : { L"level", L"actor" })
        {
            for (const auto& parent : { directory + L"\\editor", directory })
            {
                const std::wstring ini = parent + L"\\" + editor + L".ini";
                WIN32_FILE_ATTRIBUTE_DATA attributes;
                if (!GetFileAttributesExW(ini.c_str(), GetFileExInfoStandard, &attributes))
                    continue;
                found = true;
                const ULONGLONG modified = (ULONGLONG(attributes.ftLastWriteTime.dwHighDateTime) << 32) |
                    attributes.ftLastWriteTime.dwLowDateTime;
                for (int index = 24; index >= 0; --index)
                {
                    const std::wstring recentKey = L"recent_files_" + std::to_wstring(index);
                    std::wstring path = FarkashedLauncher::ReadValue(ini, L"editor_prefs", recentKey.c_str());
                    if (path.empty())
                        continue;
                    if (path.front() != L'\\' && path.front() != L'/' && (path.size() < 2 || path[1] != L':'))
                        path = directory + L"\\" + path;
                    FarkashedLauncher::Remember(path, editor, directory,
                        modified > ULONGLONG(index) ? modified - index : 1);
                }
            }
        }
        if (found)
            FarkashedLauncher::SetSetting(key.c_str(), L"1");
    }

    struct ButtonAnimation
    {
        float hover = 0.f;
        float pressed = 0.f;
    };

    class LauncherUI
    {
        LauncherPlatform& platform;
        std::wstring sdkDirectoryKey;
        std::wstring sdkDirectory;
        SDKExternalEngine::Profile externalEngine;
        char externalArguments[4096]{};
        std::array<std::unique_ptr<Texture>, 4> icons, smallIcons;
        std::unique_ptr<Texture> logo;
        std::vector<FarkashedLauncher::RecentFile> recentFiles;
        std::vector<bool> missingFiles;
        std::array<bool, 4> available = {};
        std::unordered_map<ImGuiID, ButtonAnimation> animations;
        struct Palette { ImVec4 background, accent, text; };
        Palette palette = {}, wantedPalette = {};
        FILETIME paletteTime = {};
        bool paletteReady = false;
        // Liquid glass of the SDK: Documents / X-Ray SDK / ui.cfg
        FILETIME glassTime = {};
        float glass = 0.f;
        SDKBackdrop::Embers embers;
        ImVec2 light = ImVec2(-1.f, -1.f);
        double startTime = -1.;
        float page = 0.f;
        bool settingsPage = false;
        int launching = -1;
        double launchTime = 0.;
        char search[96]{};
        std::function<void()> pendingAction;
        std::string error;
        std::string status;
        SDKUpdates::Panel updates;
        SDKResources::Download resourceDownload;
        std::wstring resourceTarget;
        bool forceResourceDemo = false;
        bool resourceDescriptionPreview = false;
        bool resourceCheckPending = false;
        std::string resourceCheckMessage;
        bool updateMode = false;
        bool showError = false;
        bool useBlur = true;
        bool minimizeOnLaunch = false;
        bool debugMode = false;
        bool reduceMotion = false;
        bool historyDirty = true;
        bool assetWarning = false;
        float opacity = 0.f;
        float resourceTransition = 0.f;
        float darkening = 0.76f;
        double nextRefresh = 0.;
        double statusExpires = 0.;

        ImVec2 Position(float x, float y) const { return ImVec2(x * platform.dpiScale, y * platform.dpiScale); }

        ImU32 Color(float r, float g, float b, float a = 1.f) const
        {
            return ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b, a * opacity));
        }

        ImU32 Tint(const ImVec4& color, float alpha = 1.f) const
        {
            return ImGui::ColorConvertFloat4ToU32(ImVec4(color.x, color.y, color.z, alpha * opacity));
        }

        // Colors of the SDK theme: Documents / X-Ray SDK / theme.cfg
        void ReadPalette()
        {
            Palette result = { ImVec4(.035f, .035f, .04f, 1.f), ImVec4(.82f, .16f, .20f, 1.f), ImVec4(.92f, .92f, .94f, 1.f) };
            wchar_t documents[MAX_PATH] = {};
            if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, documents)))
            {
                const std::wstring file = std::wstring(documents) + L"\\X-Ray SDK\\theme.cfg";
                WIN32_FILE_ATTRIBUTE_DATA data = {};
                if (GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &data))
                {
                    if (paletteReady && CompareFileTime(&data.ftLastWriteTime, &paletteTime) == 0)
                        return;
                    paletteTime = data.ftLastWriteTime;
                    std::ifstream stream(file.c_str());
                    std::string tag;
                    float values[20] = {};
                    bool valid = bool(stream >> tag) && !tag.empty() && tag[0] == 'v';
                    for (float& value : values)
                        valid = valid && bool(stream >> value) && std::isfinite(value);
                    if (valid)
                    {
                        result.background = ImVec4(values[0], values[1], values[2], 1.f);
                        result.accent = ImVec4(values[12], values[13], values[14], 1.f);
                        result.text = ImVec4(values[16], values[17], values[18], 1.f);
                    }
                }
            }
            wantedPalette = result;
            if (!paletteReady)
                palette = result;
            paletteReady = true;
        }

        // The editors write ui2: animations, speed, smooth scroll, shadows, compact, glass, strength
        void ReadGlass()
        {
            wchar_t documents[MAX_PATH] = {};
            if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, documents)))
                return;
            const std::wstring file = std::wstring(documents) + L"\\X-Ray SDK\\ui.cfg";
            WIN32_FILE_ATTRIBUTE_DATA data = {};
            if (!GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &data))
            {
                glass = 0.f;
                return;
            }
            if (CompareFileTime(&data.ftLastWriteTime, &glassTime) == 0)
                return;
            glassTime = data.ftLastWriteTime;
            std::ifstream stream(file.c_str());
            std::string tag;
            bool animations = true, smooth = true, shadows = true, compact = false, enabled = false;
            float speed = 1.f, strength = 0.f;
            glass = 0.f;
            if (stream >> tag >> animations >> speed >> smooth >> shadows >> compact && tag == "ui2" && stream >> enabled >> strength &&
                enabled && std::isfinite(strength))
                glass = (std::min)(1.f, (std::max)(.1f, strength));
        }

        void UpdatePalette()
        {
            const float t = Approach(0.f, 1.f, 5.f);
            palette.background = ModernUI::Mix(palette.background, wantedPalette.background, t);
            palette.accent = ModernUI::Mix(palette.accent, wantedPalette.accent, t);
            palette.text = ModernUI::Mix(palette.text, wantedPalette.text, t);
            ImGuiStyle& style = ImGui::GetStyle();
            const ImVec4 bg = palette.background, accent = palette.accent, text = palette.text;
            const auto surface = [&](float amount) { return ModernUI::Mix(bg, text, amount); };
            style.MotionSpeed = reduceMotion ? 0.f : 1.f;
            style.LiquidGlass = glass;
            style.Colors[ImGuiCol_Text] = text;
            style.Colors[ImGuiCol_TextDisabled] = surface(.52f);
            style.Colors[ImGuiCol_WindowBg] = bg;
            style.Colors[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
            style.Colors[ImGuiCol_PopupBg] = surface(.05f);
            style.Colors[ImGuiCol_Border] = surface(.16f);
            style.Colors[ImGuiCol_FrameBg] = surface(.08f);
            style.Colors[ImGuiCol_FrameBgHovered] = surface(.12f);
            style.Colors[ImGuiCol_FrameBgActive] = ModernUI::Mix(surface(.09f), accent, .14f);
            style.Colors[ImGuiCol_Button] = surface(.08f);
            style.Colors[ImGuiCol_ButtonHovered] = surface(.15f);
            style.Colors[ImGuiCol_ButtonActive] = ModernUI::Mix(surface(.1f), accent, .35f);
            style.Colors[ImGuiCol_Header] = ModernUI::Mix(surface(.06f), accent, .16f);
            style.Colors[ImGuiCol_HeaderHovered] = surface(.13f);
            style.Colors[ImGuiCol_HeaderActive] = ModernUI::Mix(surface(.1f), accent, .3f);
            style.Colors[ImGuiCol_CheckMark] = accent;
            style.Colors[ImGuiCol_SliderGrab] = accent;
            style.Colors[ImGuiCol_SliderGrabActive] = ModernUI::Mix(accent, ImVec4(1, 1, 1, 1), .2f);
            style.Colors[ImGuiCol_NavHighlight] = accent;
            style.Colors[ImGuiCol_Separator] = surface(.12f);
            style.Colors[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
            style.Colors[ImGuiCol_ScrollbarGrab] = surface(.25f);
            style.Colors[ImGuiCol_ScrollbarGrabHovered] = accent;
            style.Colors[ImGuiCol_ScrollbarGrabActive] = accent;
            style.Colors[ImGuiCol_TextSelectedBg] = ModernUI::Alpha(accent, .4f);
            style.Colors[ImGuiCol_TitleBg] = style.Colors[ImGuiCol_TitleBgActive] = surface(.05f);
            style.Colors[ImGuiCol_PlotHistogram] = accent;
            style.Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, .6f);
        }

        // 0..1, elements of the window come one after another
        float Appear(float delay) const
        {
            if (reduceMotion)
                return 1.f;
            const float t = (float(ImGui::GetTime() - startTime) - delay) / .5f;
            return ModernUI::EaseOut((std::max)(0.f, (std::min)(1.f, t)));
        }

        // Sparks rising over the window and a light under the cursor
        void DrawBackdrop(ImDrawList* draw)
        {
            const ImVec2 size = ImGui::GetIO().DisplaySize;
            const float dt = (std::min)(ImGui::GetIO().DeltaTime, .05f), dpi = platform.dpiScale;
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            const bool inside = mouse.x >= 0.f && mouse.y >= 0.f && mouse.x < size.x && mouse.y < size.y;
            if (light.x < 0.f)
                light = ImVec2(size.x * .3f, size.y * .3f);
            const ImVec2 wanted = inside && !platform.moving ? mouse : ImVec2(size.x * .3f, size.y * .3f);
            light = ImVec2(Approach(light.x, wanted.x, 4.f), Approach(light.y, wanted.y, 4.f));
            ModernUI::Glow(draw, ImVec2(0, 0), size, light, 300.f * dpi, ImVec4(palette.accent.x, palette.accent.y, palette.accent.z, .13f * opacity));
            draw->AddRectFilledMultiColor(ImVec2(0, size.y * .55f), size, Tint(palette.accent, 0.f), Tint(palette.accent, 0.f), Tint(palette.accent, .10f), Tint(palette.accent, .05f));
            if (!reduceMotion)
                embers.Draw(draw, ImVec2(0, 0), size, float(ImGui::GetTime()), dt, dpi, palette.accent, opacity);
        }

        float Approach(float value, float target, float speed) const
        {
            if (reduceMotion)
                return target;
            return value + (target - value) * (1.f - std::exp(-speed * (std::min)(ImGui::GetIO().DeltaTime, 0.05f)));
        }

        void Image(ImDrawList* draw, const Texture* texture, const ImVec2& topLeft,
            const ImVec2& bottomRight, float alpha = 1.f) const
        {
            if (texture)
                draw->AddImage(reinterpret_cast<ImTextureID>(texture->handle), topLeft, bottomRight,
                    ImVec2(0, 0), ImVec2(1, 1), Color(1, 1, 1, alpha));
        }

        void Text(ImDrawList* draw, float x, float y, const std::string& value,
            float alpha = 1.f, float size = 15.f, float maximumWidth = 1000.f, bool centered = false, bool bold = false) const
        {
            const float fontSize = size * platform.dpiScale;
            std::string text = SDKLocalization::Text(value.c_str());
            const float limit = maximumWidth * platform.dpiScale;
            // Large titles are Thin, headings are Bold
            ImFont* font = size >= 26.f ? ModernUI::ThinFont() : bold ? ModernUI::BoldFont() : ImGui::GetFont();
            if (font->CalcTextSizeA(fontSize, FLT_MAX, 0, text.c_str()).x > limit)
            {
                while (!text.empty() && font->CalcTextSizeA(fontSize, FLT_MAX, 0, (text + "...").c_str()).x > limit)
                {
                    size_t last = text.size() - 1;
                    while (last && (static_cast<unsigned char>(text[last]) & 0xc0) == 0x80)
                        --last;
                    text.resize(last);
                }
                text += "...";
            }
            if (centered)
                x = (ImGui::GetIO().DisplaySize.x - font->CalcTextSizeA(fontSize, FLT_MAX, 0, text.c_str()).x) /
                    (2.f * platform.dpiScale);
            draw->AddText(font, fontSize, Position(x, y), Tint(palette.text, alpha), text.c_str());
        }

        void CenteredText(ImDrawList* draw, float y, const std::string& value,
            float alpha = 1.f, float size = 15.f) const
        {
            Text(draw, 0.f, y, value, alpha, size, 480.f, true);
        }

        bool AnimatedButton(const char* id, float x, float y, float width, float height,
            const char* label, const Texture* icon = nullptr, bool enabled = true, bool compact = false)
        {
            ImGui::SetCursorPos(Position(x, y));
            ImGui::BeginDisabled(!enabled);
            const bool clicked = ImGui::InvisibleButton(id, Position(width, height));
            const bool hovered = !platform.moving && ImGui::IsItemHovered();
            const bool focused = ImGui::GetIO().NavVisible && ImGui::IsItemFocused();
            const bool pressed = ImGui::IsItemActive();
            auto& animation = animations[ImGui::GetID(id)];
            animation.hover = Approach(animation.hover, hovered && enabled ? 1.f : 0.f, 15.f);
            animation.pressed = Approach(animation.pressed, pressed && enabled ? 1.f : 0.f, 24.f);
            const float shift = animation.pressed * 1.5f;
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const float rounding = 8.f * platform.dpiScale;
            const float rest = compact ? 0.f : .07f;
            draw->AddRectFilled(Position(x, y), Position(x + width, y + height),
                Tint(ModernUI::Mix(palette.text, palette.accent, animation.hover * .6f), (rest + animation.hover * .12f + animation.pressed * .10f) * (enabled ? 1.f : .5f)), rounding);
            if (!compact)
                draw->AddRect(Position(x, y), Position(x + width, y + height),
                    Tint(ModernUI::Mix(palette.text, palette.accent, focused ? 1.f : animation.hover), .10f + (focused ? .5f : animation.hover * .45f)), rounding);
            const float alpha = enabled ? 0.82f + animation.hover * 0.18f : 0.32f;
            if (icon)
            {
                const float centerX = compact ? x + width * 0.5f : x + 20.5f;
                const float centerY = y + height * 0.5f;
                // ResizeImage already filters at the physical drawing size. Keep a
                // 1:1 texel/pixel mapping instead of filtering again at half pixels.
                const ImVec2 center = Position(centerX + shift, centerY + shift);
                const ImVec2 topLeft(std::round(center.x - float(icon->width) * 0.5f),
                    std::round(center.y - float(icon->height) * 0.5f));
                Image(draw, icon, topLeft,
                    ImVec2(topLeft.x + float(icon->width), topLeft.y + float(icon->height)), alpha);
            }
            if (label && *label)
            {
                ImFont* font = ImGui::GetFont();
                const float fontSize = 15.f * platform.dpiScale;
                const float scale = fontSize / font->FontSize;
                float top = FLT_MAX, bottom = -FLT_MAX;
                // Keep source-caption vertical metrics stable across languages.
                for (const unsigned char* c = reinterpret_cast<const unsigned char*>(label); *c; ++c)
                    if (const ImFontGlyph* glyph = font->FindGlyph(*c))
                        if (glyph->Visible)
                        {
                            top = (std::min)(top, glyph->Y0);
                            bottom = (std::max)(bottom, glyph->Y1);
                        }
                const float textWidth = font->CalcTextSizeA(fontSize, FLT_MAX, 0, SDKLocalization::Text(label)).x / platform.dpiScale;
                const float textX = icon ? x + 42.f : x + (width - textWidth) * 0.5f;
                const float textY = top <= bottom ?
                    y + height * 0.5f - (top + bottom) * scale / (2.f * platform.dpiScale) :
                    y + (height - 15.f) * 0.5f;
                Text(draw, textX + shift, textY + shift, label, alpha, 15.f,
                    width - (icon ? 48.f : 16.f));
            }
            ImGui::EndDisabled();
            return clicked && enabled;
        }

        void RefreshHistory()
        {
            recentFiles = FarkashedLauncher::ReadHistory();
            missingFiles.clear();
            for (const auto& entry : recentFiles)
                missingFiles.push_back(!FarkashedLauncher::FileExists(entry.path));
            for (size_t i = 0; i < Editors.size(); ++i)
                available[i] = FarkashedLauncher::FileExists(sdkDirectory + L"\\" + Editors[i].executable);
            nextRefresh = ImGui::GetTime() + 2.;
            historyDirty = false;
        }

        void Launch(const std::wstring& editorId, const std::wstring& file, const std::wstring& directory, const std::wstring& workspace = std::wstring())
        {
            if (ResourceScreen() || SDKResources::Missing(directory)) return;
            const Editor* editor = FindEditor(editorId);
            if (!editor)
                return;
            std::wstring launchError;
            if (!platform.StartEditor(directory + L"\\" + editor->executable, file, launchError, workspace))
            {
                error = Utf8(launchError);
                showError = true;
                return;
            }
            status = editorId == L"level" ? std::string("Starting X-RAY SDK...") : std::string("Starting ") + editor->label + "...";
            statusExpires = ImGui::GetTime() + 5.;
            if (minimizeOnLaunch)
                ShowWindow(platform.window, SW_MINIMIZE);
            // Editors add the file to history only after loading it successfully.
            historyDirty = true;
        }

        // A large button of an editor
        void EditorCard(size_t index, float x, float y, float width, float height, const char* label = nullptr, const char* description = nullptr)
        {
            const Editor& editor = Editors[index];
            if (!label) label = editor.label;
            if (!description) description = editor.description;
            const float dpi = platform.dpiScale, appear = Appear(.12f + .07f * float(index));
            const bool enabled = available[index] && !updates.Busy();
            ImGui::SetCursorPos(Position(x, y));
            ImGui::BeginDisabled(!enabled);
            const bool clicked = ImGui::InvisibleButton(editor.label, Position(width, height));
            const bool hovered = !platform.moving && ImGui::IsItemHovered();
            const bool focused = ImGui::GetIO().NavVisible && ImGui::IsItemFocused();
            auto& animation = animations[ImGui::GetID(editor.label)];
            animation.hover = Approach(animation.hover, (hovered || focused) && enabled ? 1.f : 0.f, 13.f);
            animation.pressed = Approach(animation.pressed, ImGui::IsItemActive() && enabled ? 1.f : 0.f, 24.f);
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !available[index])
                ImGui::SetTooltip("Missing: %s", Utf8(sdkDirectory + L"\\" + editor.executable).c_str());
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const float lift = animation.hover * 3.f - animation.pressed * 2.f + (1.f - appear) * -26.f;
            const ImVec2 min = Position(x, y - lift), max = Position(x + width, y + height - lift);
            const float rounding = 12.f * dpi, alpha = appear * (enabled ? 1.f : .45f);
            if (animation.hover > .01f)
                ModernUI::Shadow(draw, min, max, rounding, 14.f * dpi, animation.hover * opacity);
            ModernUI::GlassPanel(draw, min, max, Tint(ModernUI::Mix(palette.background, palette.text, .055f), alpha * .88f), rounding, alpha * opacity);
            if (animation.hover > .01f)
            {
                const SDKBackdrop::Shape card = { min, max, rounding };
                SDKBackdrop::Glow(draw, ImGui::GetIO().MousePos, 150.f * dpi, palette.accent, .30f * animation.hover * opacity, &card);
            }
            draw->AddRect(min, max, Tint(ModernUI::Mix(palette.text, palette.accent, animation.hover), alpha * (.12f + .6f * animation.hover)), rounding, 0, 1.f + animation.hover * .5f);
            // Icon on a plate
            const float plate = 46.f * dpi, px = min.x + 16.f * dpi, py = min.y + (max.y - min.y - plate) * .5f;
            draw->AddRectFilled(ImVec2(px, py), ImVec2(px + plate, py + plate), Tint(palette.accent, alpha * (.16f + .22f * animation.hover)), 11.f * dpi);
            if (icons[index])
            {
                const float scale = 1.f + animation.hover * .10f - animation.pressed * .06f;
                const float w = float(icons[index]->width) * scale, h = float(icons[index]->height) * scale;
                const ImVec2 c(px + plate * .5f, py + plate * .5f);
                const ImVec2 p0(std::round(c.x - w * .5f), std::round(c.y - h * .5f));
                Image(draw, icons[index].get(), p0, ImVec2(p0.x + w, p0.y + h), alpha);
            }
            const float tx = x + 78.f, ty = y - lift + height * .5f;
            Text(draw, tx, ty - 21.f, label, alpha, 16.f, width - 104.f);
            Text(draw, tx, ty + 2.f, description, alpha * .55f, 13.f, width - 96.f);
            // The arrow slides in
            const float ax = max.x - (30.f - 6.f * animation.hover) * dpi, ay = min.y + 14.f * dpi, as = 14.f * dpi;
            if (animation.hover > .01f)
                ModernUI::DrawPath(ModernUI::IconPath("Action"), ImVec2(ax, ay), as, Tint(palette.accent, animation.hover * alpha), draw);
            // A running light while the editor starts
            if (launching == int(index))
            {
                const float t = float(ImGui::GetTime() - launchTime);
                if (t > 5.f)
                    launching = -1;
                const float run = std::fmod(t * .8f, 1.f) * 1.4f - .2f, left = min.x + rounding, length = max.x - min.x - rounding * 2.f;
                const float a = (std::max)(0.f, (std::min)(1.f, run - .2f)), b = (std::max)(0.f, (std::min)(1.f, run + .2f));
                draw->AddRectFilled(ImVec2(left, max.y - 3.f * dpi), ImVec2(left + length, max.y - 1.f * dpi), Tint(palette.accent, .2f), 1.f * dpi);
                draw->AddRectFilled(ImVec2(left + length * a, max.y - 3.f * dpi), ImVec2(left + length * b, max.y - 1.f * dpi), Tint(palette.accent), 1.f * dpi);
            }
            if (clicked && enabled)
            {
                launching = int(index);
                launchTime = ImGui::GetTime();
                const std::wstring id = editor.id;
                pendingAction = [this, id] { Launch(id, L"", sdkDirectory); };
            }
        }

        // The home: the SDK is one program, started as a whole or straight on one of its editors
        void LaunchPanel(float x, float y, float width)
        {
            const float dpi = platform.dpiScale;
            const bool sdk = available[LevelEditorIndex];
            const bool enabled = sdk && !updates.Busy();
            const int mainLaunch = int(Editors.size());
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const auto running = [&](int index, const ImVec2& min, const ImVec2& max, float rounding) {
                if (launching != index)
                    return;
                const float t = float(ImGui::GetTime() - launchTime);
                if (t > 5.f)
                    launching = -1;
                const float run = std::fmod(t * .8f, 1.f) * 1.4f - .2f, left = min.x + rounding, length = max.x - min.x - rounding * 2.f;
                const float a = (std::max)(0.f, (std::min)(1.f, run - .2f)), b = (std::max)(0.f, (std::min)(1.f, run + .2f));
                draw->AddRectFilled(ImVec2(left, max.y - 3.f * dpi), ImVec2(left + length, max.y - 1.f * dpi), Tint(palette.accent, .2f), 1.f * dpi);
                draw->AddRectFilled(ImVec2(left + length * a, max.y - 3.f * dpi), ImVec2(left + length * b, max.y - 1.f * dpi), Tint(palette.accent), 1.f * dpi);
            };
            const auto missing = [&]() {
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !sdk)
                    ImGui::SetTooltip("Missing: %s", Utf8(sdkDirectory + L"\\" + Editors[LevelEditorIndex].executable).c_str());
            };

            // ---- the main button
            {
                const float height = 64.f, appear = Appear(.12f);
                ImGui::SetCursorPos(Position(x, y));
                ImGui::BeginDisabled(!enabled);
                const bool clicked = ImGui::InvisibleButton("launch sdk", Position(width, height));
                const bool hovered = !platform.moving && ImGui::IsItemHovered();
                const bool focused = ImGui::GetIO().NavVisible && ImGui::IsItemFocused();
                auto& animation = animations[ImGui::GetID("launch sdk")];
                animation.hover = Approach(animation.hover, (hovered || focused) && enabled ? 1.f : 0.f, 13.f);
                animation.pressed = Approach(animation.pressed, ImGui::IsItemActive() && enabled ? 1.f : 0.f, 24.f);
                ImGui::EndDisabled();
                missing();
                const float lift = animation.hover * 2.f - animation.pressed * 2.f + (1.f - appear) * -20.f;
                const ImVec2 min = Position(x, y - lift), max = Position(x + width, y + height - lift);
                const float rounding = 13.f * dpi, alpha = appear * (enabled ? 1.f : .45f);
                if (animation.hover > .01f)
                    ModernUI::Shadow(draw, min, max, rounding, 16.f * dpi, animation.hover * opacity);
                ModernUI::GlassPanel(draw, min, max, Tint(ModernUI::Mix(palette.background, palette.accent, .42f + .16f * animation.hover - .08f * animation.pressed), alpha * .94f), rounding, alpha * opacity);
                // light from the top: thin rounded layers that follow the shape of the button
                for (int layer = 0; layer < 6; ++layer)
                {
                    const float inset = float(layer) * 3.f * dpi;
                    draw->AddRectFilled(ImVec2(min.x + 1.f, min.y + 1.f), ImVec2(max.x - 1.f, min.y + (max.y - min.y) * .55f - inset),
                        Tint(ImVec4(1, 1, 1, 1), .012f * alpha), rounding - 1.f, ImDrawFlags_RoundCornersTop);
                }
                if (animation.hover > .01f)
                {
                    const SDKBackdrop::Shape shape = { min, max, rounding };
                    SDKBackdrop::Glow(draw, ImGui::GetIO().MousePos, 170.f * dpi, ModernUI::Mix(palette.accent, ImVec4(1, 1, 1, 1), .3f), .28f * animation.hover * opacity, &shape);
                }
                draw->AddRect(min, max, Tint(ModernUI::Mix(palette.accent, palette.text, .35f + .3f * animation.hover), alpha * (.55f + .35f * animation.hover)), rounding, 0, 1.f + animation.hover * .5f);
                // icon on a plate
                const float plate = 40.f * dpi, px = min.x + 13.f * dpi, py = min.y + (max.y - min.y - plate) * .5f;
                draw->AddRectFilled(ImVec2(px, py), ImVec2(px + plate, py + plate), Tint(ImVec4(0, 0, 0, 1), alpha * .28f), 10.f * dpi);
                if (const Texture* icon = icons[LevelEditorIndex].get())
                {
                    const float scale = 1.f + animation.hover * .08f - animation.pressed * .06f;
                    const float w = float(icon->width) * scale, h = float(icon->height) * scale;
                    const ImVec2 p0(std::round(px + (plate - w) * .5f), std::round(py + (plate - h) * .5f));
                    Image(draw, icon, p0, ImVec2(p0.x + w, p0.y + h), alpha);
                }
                const float ty = y - lift / dpi + height * .5f;
                Text(draw, x + 66.f, ty - 19.f, "LAUNCH X-RAY SDK", alpha, 16.f, width - 150.f, false, true);
                Text(draw, x + 66.f, ty + 2.f, "Level, Actor, Shader, Particle, Script, Config and Dialog editors in one window", alpha * .7f, 12.5f, width - 150.f);
                // the arrow slides with the hover
                const float as = 18.f * dpi, ax = max.x - (34.f - 7.f * animation.hover) * dpi, ay = min.y + (max.y - min.y - as) * .5f;
                ModernUI::DrawPath(ModernUI::IconPath("ArrowRight"), ImVec2(ax, ay), as, Tint(palette.text, alpha * (.55f + .45f * animation.hover)), draw);
                running(mainLaunch, min, max, rounding);
                if (clicked && enabled)
                {
                    launching = mainLaunch;
                    launchTime = ImGui::GetTime();
                    pendingAction = [this] { Launch(L"level", L"", sdkDirectory); };
                }
            }

            // ---- straight to an editor
            const float captionY = y + 82.f, appearCaption = Appear(.2f);
            Text(draw, x + 2.f, captionY, "OPEN DIRECTLY IN", appearCaption * .45f, 11.f, 300.f, false, true);
            draw->AddLine(Position(x + 118.f, captionY + 7.f), Position(x + width, captionY + 7.f), Tint(palette.text, .08f * appearCaption), 1.f);
            struct Tile { const wchar_t* workspace; size_t icon; const char* label; const char* hint; const char* drawn; };
            static const Tile tiles[] = {
                { L"", 1, "Level", "Scenes" },
                { L"actor", 0, "Actor", "Models" },
                { L"shader", 3, "Shader", "Materials" },
                { L"particle", 2, "Particle", "Effects" },
                { L"script", 4, "Script", "Lua code", "Script" },
                { L"config", 4, "Config", "LTX files", "Config" },
                { L"dialog", 4, "Dialog", "Conversations", "Chat" } }; // 4: no picture, the icon is drawn
            const int tileCount = int(sizeof(tiles) / sizeof(tiles[0]));
            const float gap = 10.f, tileWidth = (width - gap * float(tileCount - 1)) / float(tileCount), tileHeight = 82.f, tileY = captionY + 20.f;
            ImFont* bold = ModernUI::BoldFont();
            ImFont* font = ImGui::GetFont();
            for (int i = 0; i < tileCount; ++i)
            {
                const Tile& tile = tiles[i];
                const float tx = x + float(i) * (tileWidth + gap), appear = Appear(.22f + .06f * float(i));
                ImGui::SetCursorPos(Position(tx, tileY));
                ImGui::PushID(i);
                ImGui::BeginDisabled(!enabled);
                const bool clicked = ImGui::InvisibleButton("tile", Position(tileWidth, tileHeight));
                const bool hovered = !platform.moving && ImGui::IsItemHovered();
                const bool focused = ImGui::GetIO().NavVisible && ImGui::IsItemFocused();
                auto& animation = animations[ImGui::GetID("tile")];
                animation.hover = Approach(animation.hover, (hovered || focused) && enabled ? 1.f : 0.f, 14.f);
                animation.pressed = Approach(animation.pressed, ImGui::IsItemActive() && enabled ? 1.f : 0.f, 24.f);
                ImGui::EndDisabled();
                missing();
                if (hovered && enabled)
                    ImGui::SetTooltip("Start the SDK on the %s tab", tile.label);
                ImGui::PopID();
                const float lift = animation.hover * 3.f - animation.pressed * 2.f + (1.f - appear) * -18.f;
                const ImVec2 min = Position(tx, tileY - lift), max = Position(tx + tileWidth, tileY + tileHeight - lift);
                const float rounding = 11.f * dpi, alpha = appear * (enabled ? 1.f : .45f);
                if (animation.hover > .01f)
                    ModernUI::Shadow(draw, min, max, rounding, 12.f * dpi, animation.hover * opacity);
                ModernUI::GlassPanel(draw, min, max, Tint(ModernUI::Mix(palette.background, palette.text, .05f + .03f * animation.hover), alpha * .86f), rounding, alpha * opacity);
                if (animation.hover > .01f)
                {
                    const SDKBackdrop::Shape shape = { min, max, rounding };
                    SDKBackdrop::Glow(draw, ImGui::GetIO().MousePos, 110.f * dpi, palette.accent, .30f * animation.hover * opacity, &shape);
                }
                draw->AddRect(min, max, Tint(ModernUI::Mix(palette.text, palette.accent, animation.hover), alpha * (.12f + .55f * animation.hover)), rounding, 0, 1.f + animation.hover * .5f);
                const float cx = (min.x + max.x) * .5f;
                // icon
                const float plate = 34.f * dpi, py = min.y + 10.f * dpi;
                draw->AddRectFilled(ImVec2(cx - plate * .5f, py), ImVec2(cx + plate * .5f, py + plate), Tint(palette.accent, alpha * (.14f + .2f * animation.hover)), 9.f * dpi);
                if (tile.icon >= smallIcons.size())
                {
                    const float s = 19.f * dpi * (1.f + animation.hover * .1f - animation.pressed * .06f);
                    ModernUI::DrawPath(ModernUI::IconPath(tile.drawn ? tile.drawn : "Script"), ImVec2(std::round(cx - s * .5f), std::round(py + (plate - s) * .5f)), s, Tint(palette.text, alpha), draw);
                }
                else if (const Texture* icon = smallIcons[tile.icon].get())
                {
                    const float scale = 1.f + animation.hover * .1f - animation.pressed * .06f;
                    const float w = float(icon->width) * scale, h = float(icon->height) * scale;
                    const ImVec2 p0(std::round(cx - w * .5f), std::round(py + (plate - h) * .5f));
                    Image(draw, icon, p0, ImVec2(p0.x + w, p0.y + h), alpha);
                }
                // label and hint, centered
                const float labelSize = 13.5f * dpi, hintSize = 11.f * dpi;
                const char* tileLabel = SDKLocalization::Text(tile.label);
                const char* tileHint = SDKLocalization::Text(tile.hint);
                const float lw = bold->CalcTextSizeA(labelSize, FLT_MAX, 0, tileLabel).x, hw = font->CalcTextSizeA(hintSize, FLT_MAX, 0, tileHint).x;
                draw->AddText(bold, labelSize, ImVec2(std::round(cx - lw * .5f), py + plate + 7.f * dpi), Tint(palette.text, alpha), tileLabel);
                draw->AddText(font, hintSize, ImVec2(std::round(cx - hw * .5f), py + plate + 7.f * dpi + labelSize + 1.f * dpi), Tint(palette.text, alpha * .5f), tileHint);
                running(100 + i, min, max, rounding);
                if (clicked && enabled)
                {
                    launching = 100 + i;
                    launchTime = ImGui::GetTime();
                    const std::wstring workspace = tile.workspace;
                    pendingAction = [this, workspace] { Launch(L"level", L"", sdkDirectory, workspace); };
                }
            }
        }

        static std::string Ago(ULONGLONG time)
        {
            FILETIME now;
            GetSystemTimeAsFileTime(&now);
            const ULONGLONG current = (ULONGLONG(now.dwHighDateTime) << 32) | now.dwLowDateTime;
            if (!time || time > current || current - time > 10000000ull * 86400 * 3650)
                return {};
            const ULONGLONG minutes = (current - time) / 600000000ull;
            char text[48];
            if (minutes < 1) return "just now";
            if (minutes < 60) std::snprintf(text, sizeof(text), "%d min ago", int(minutes));
            else if (minutes < 60 * 24) std::snprintf(text, sizeof(text), "%d h ago", int(minutes / 60));
            else if (minutes < 60 * 48) return "yesterday";
            else std::snprintf(text, sizeof(text), "%d days ago", int(minutes / (60 * 24)));
            return text;
        }

        void DrawRecentFiles(float x, float y, float width, float height)
        {
            ImDrawList* rootDraw = ImGui::GetWindowDrawList();
            const float dpi = platform.dpiScale, appear = Appear(.25f);
            const ImVec2 min = Position(x + (1.f - appear) * 30.f, y), max = Position(x + width + (1.f - appear) * 30.f, y + height);
            ModernUI::GlassPanel(rootDraw, min, max, Tint(ModernUI::Mix(palette.background, palette.text, .04f), .72f * appear), 14.f * dpi, appear * opacity);
            rootDraw->AddRect(min, max, Tint(palette.text, .10f * appear), 14.f * dpi);
            Text(rootDraw, x + 16.f, y + 14.f, "Recent", appear, 17.f, 1000.f, false, true);
            char count[16];
            std::snprintf(count, sizeof(count), "%d", int(recentFiles.size()));
            Text(rootDraw, x + 78.f, y + 17.f, count, appear * .45f, 13.f);
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, (std::max)(.01f, opacity * appear));
            ImGui::SetCursorPos(Position(x + 14.f, y + 44.f));
            ModernUI::SearchField("##recent search", "Search", search, sizeof(search), (width - 28.f) * dpi);
            ImGui::SetCursorPos(Position(x + 8.f, y + 80.f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 2.f * dpi));
            ImGui::BeginChild("RecentFiles", Position(width - 14.f, height - 90.f), false, ImGuiWindowFlags_NoBackground);
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const float rowWidth = width - 30.f, rowHeight = 50.f;
            int shown = 0;
            if (recentFiles.empty())
            {
                const ImVec2 p = ImGui::GetCursorScreenPos();
                const float icon = 40.f * dpi, middle = p.x + (width - 14.f) * .5f * dpi;
                ModernUI::DrawPath(ModernUI::IconPath("Folder"), ImVec2(middle - icon * .5f, p.y + 60.f * dpi), icon, Tint(palette.text, .25f * appear), draw);
                for (int line = 0; line < 2; ++line)
                {
                    const char* text = line ? "Open a file or drop it here" : "No recent projects yet";
                    draw->AddText(ImVec2(std::floor(middle - ImGui::CalcTextSize(text).x * .5f), p.y + (112.f + line * 20.f) * dpi), Tint(palette.text, (line ? .4f : .6f) * appear), text);
                }
            }
            const std::string query = search;
            for (size_t index = 0; index < recentFiles.size(); ++index)
            {
                const auto& entry = recentFiles[index];
                const std::string path = Utf8(entry.path);
                if (!query.empty())
                {
                    const auto same = [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); };
                    if (std::search(path.begin(), path.end(), query.begin(), query.end(), same) == path.end())
                        continue;
                }
                const float rowAppear = Appear(.3f + .05f * float((std::min)(shown, 10)));
                ++shown;
                const std::string id = Utf8(entry.path + L"|" + entry.sdkDirectory + L"|" + entry.editor);
                ImGui::PushID(id.c_str());
                const ImVec2 start = ImGui::GetCursorScreenPos();
                const bool clicked = ImGui::InvisibleButton("Recent", Position(rowWidth, rowHeight));
                const bool hovered = !platform.moving && ImGui::IsItemHovered();
                auto& animation = animations[ImGui::GetID("Recent")];
                animation.hover = Approach(animation.hover, hovered ? 1.f : 0.f, 15.f);
                animation.pressed = Approach(animation.pressed, ImGui::IsItemActive() ? 1.f : 0.f, 24.f);
                const ImVec2 end(start.x + rowWidth * dpi, start.y + rowHeight * dpi);
                const float shift = (animation.hover * 3.f + animation.pressed + (1.f - rowAppear) * 18.f) * dpi;
                if (animation.hover > .01f)
                    draw->AddRectFilled(start, end, Tint(ModernUI::Mix(palette.text, palette.accent, .5f), (animation.hover * .13f + animation.pressed * .08f) * rowAppear), 9.f * dpi);
                // Icon of the editor
                size_t editorIndex = 0;
                while (editorIndex + 1 < Editors.size() && entry.editor != Editors[editorIndex].id)
                    ++editorIndex;
                const float plate = 32.f * dpi, px = start.x + 9.f * dpi + shift, py = start.y + (rowHeight * dpi - plate) * .5f;
                draw->AddRectFilled(ImVec2(px, py), ImVec2(px + plate, py + plate), Tint(palette.accent, (.12f + .16f * animation.hover) * rowAppear), 8.f * dpi);
                if (const Texture* icon = smallIcons[editorIndex].get())
                {
                    const ImVec2 p0(std::round(px + (plate - float(icon->width)) * .5f), std::round(py + (plate - float(icon->height)) * .5f));
                    Image(draw, icon, p0, ImVec2(p0.x + float(icon->width), p0.y + float(icon->height)), rowAppear * .9f);
                }
                const float textX = px + plate + 10.f * dpi;
                const std::string ago = Ago(entry.opened);
                const float agoWidth = ago.empty() ? 0.f : ImGui::GetFont()->CalcTextSizeA(11.f * dpi, FLT_MAX, 0, ago.c_str()).x;
                const ImVec4 clip(start.x, start.y, end.x - agoWidth - 16.f * dpi, end.y), wide(start.x, start.y, end.x - 8.f * dpi, end.y);
                const std::string filename = Utf8(FileName(entry.path));
                draw->AddText(ImGui::GetFont(), 15.f * dpi, ImVec2(textX, start.y + 7.f * dpi),
                    missingFiles[index] ? Color(1.f, .55f, .4f, .9f * rowAppear) : Tint(palette.text, rowAppear), filename.c_str(), nullptr, 0.f, &clip);
                draw->AddText(ImGui::GetFont(), 11.5f * dpi, ImVec2(textX, start.y + 28.f * dpi),
                    Tint(palette.text, .45f * rowAppear), missingFiles[index] ? "File is missing" : path.c_str(), nullptr, 0.f, &wide);
                if (agoWidth > 0.f)
                    draw->AddText(ImGui::GetFont(), 11.f * dpi, ImVec2(end.x - agoWidth - 8.f * dpi, start.y + 10.f * dpi), Tint(palette.text, .4f * rowAppear), ago.c_str());
                if (hovered)
                {
                    ImGui::BeginTooltip();
                    ImGui::TextUnformatted(path.c_str());
                    ImGui::TextDisabled("Editor: %s", Utf8(entry.editor).c_str());
                    ImGui::TextDisabled("SDK: %s", Utf8(entry.sdkDirectory).c_str());
                    if (missingFiles[index])
                        ImGui::TextUnformatted("File is missing. Remove it from history or restore it.");
                    ImGui::EndTooltip();
                }
                if (clicked)
                {
                    const auto copy = entry;
                    launching = int(editorIndex);
                    launchTime = ImGui::GetTime();
                    pendingAction = [this, copy] { Launch(copy.editor, copy.path, copy.sdkDirectory); };
                }
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.f * dpi, 8.f * dpi));
                if (ImGui::BeginPopupContextItem("RecentActions"))
                {
                    if (ImGui::MenuItem("Show in Explorer", nullptr, false, !missingFiles[index]))
                    {
                        const auto pathCopy = entry.path;
                        pendingAction = [this, pathCopy] { platform.RevealFile(pathCopy); };
                    }
                    if (ImGui::MenuItem("Remove from recent files"))
                    {
                        const auto copy = entry;
                        pendingAction = [this, copy]
                        {
                            if (!FarkashedLauncher::Forget(copy))
                            {
                                error = "Could not update recent files. Try again.";
                                showError = true;
                            }
                            historyDirty = true;
                        };
                    }
                    ImGui::EndPopup();
                }
                ImGui::PopStyleVar();
                ImGui::PopID();
            }
            if (!recentFiles.empty() && !shown)
                ImGui::TextDisabled("  Nothing found");
            ImGui::EndChild();
            ImGui::PopStyleVar(3);
        }

        // A row of the settings page with an animated switch
        bool Switch(const char* label, const char* description, bool* value)
        {
            const float dpi = platform.dpiScale, width = ImGui::GetContentRegionAvail().x, height = 46.f * dpi;
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const bool clicked = ImGui::InvisibleButton(label, ImVec2(width, height));
            if (clicked)
                *value = !*value;
            auto& animation = animations[ImGui::GetID(label)];
            animation.hover = Approach(animation.hover, ImGui::IsItemHovered() ? 1.f : 0.f, 14.f);
            animation.pressed = Approach(animation.pressed, *value ? 1.f : 0.f, 14.f);
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const float shown = ImGui::GetStyle().Alpha;
            if (animation.hover > .01f)
                draw->AddRectFilled(p, ImVec2(p.x + width, p.y + height), Tint(palette.text, .05f * animation.hover * shown), 9.f * dpi);
            const ImVec4 textClip(p.x + 10.f * dpi, p.y, p.x + width - 62.f * dpi, p.y + height);
            draw->AddText(ImGui::GetFont(), 15.f * dpi, ImVec2(p.x + 10.f * dpi, p.y + 5.f * dpi), Tint(palette.text, shown), SDKLocalization::Text(label), nullptr, 0.f, &textClip);
            draw->AddText(ImGui::GetFont(), 12.f * dpi, ImVec2(p.x + 10.f * dpi, p.y + 25.f * dpi), Tint(palette.text, .5f * shown), SDKLocalization::Text(description), nullptr, 0.f, &textClip);
            const float w = 40.f * dpi, h = 22.f * dpi, x = p.x + width - w - 10.f * dpi, y = p.y + (height - h) * .5f, on = animation.pressed;
            draw->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), Tint(ModernUI::Mix(ModernUI::Mix(palette.background, palette.text, .2f), palette.accent, on), shown), h * .5f);
            const float knob = h * .5f - 3.f * dpi;
            // The knob stretches on the way
            const float stretch = (1.f - std::fabs(on * 2.f - 1.f)) * 5.f * dpi, kx = x + h * .5f + (w - h) * on;
            draw->AddRectFilled(ImVec2(kx - knob - stretch, y + h * .5f - knob), ImVec2(kx + knob + stretch, y + h * .5f + knob), Tint(ImVec4(1, 1, 1, 1), shown), knob);
            return clicked;
        }

        void SettingsHeader(const char* icon, const char* title)
        {
            const float dpi = platform.dpiScale, font = ImGui::GetFontSize();
            ImGui::Dummy(ImVec2(0, 4.f * dpi));
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float shown = ImGui::GetStyle().Alpha;
            ModernUI::DrawPath(ModernUI::IconPath(icon), ImVec2(p.x + 10.f * dpi, p.y), font, Tint(palette.accent, shown));
            ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + 18.f * dpi + font, p.y), Tint(palette.accent, shown), SDKLocalization::Text(title));
            ImGui::Dummy(ImVec2(0, font + 3.f * dpi));
        }

        void DrawSettings(float x, float y, float width, float height, float phase)
        {
            const float dpi = platform.dpiScale, shift = (1.f - phase) * 60.f;
            ImDrawList* root = ImGui::GetWindowDrawList();
            const ImVec2 min = Position(x + shift, y), max = Position(x + width + shift, y + height);
            ModernUI::GlassPanel(root, min, max, Tint(ModernUI::Mix(palette.background, palette.text, .045f), .88f * phase), 14.f * dpi, phase * opacity);
            root->AddRect(min, max, Tint(palette.text, .10f * phase), 14.f * dpi);
            ImGui::SetCursorPos(Position(x + shift + 14.f, y + 12.f));
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, (std::max)(.01f, opacity * phase));
            ImGui::BeginChild("Settings", Position(width - 22.f, height - 24.f), false, ImGuiWindowFlags_NoBackground);

            SettingsHeader("Folder", "SDK editor folder");
            ImGui::Indent(10.f * dpi);
            ImGui::PushTextWrapPos(0);
            ImGui::TextDisabled("%s", Utf8(sdkDirectory).c_str());
            ImGui::PopTextWrapPos();
            if (ImGui::Button("Choose folder..."))
                pendingAction = [this]
                    {
                        const std::wstring selected = platform.PickSDKDirectory();
                        if (selected.empty())
                            return;
                        bool containsEditor = false;
                        for (const auto& editor : Editors)
                            containsEditor = containsEditor || FarkashedLauncher::FileExists(selected + L"\\" + editor.executable);
                        if (!containsEditor || !FarkashedLauncher::FileExists(selected + L"\\Launcher.exe") ||
                            !FarkashedLauncher::FileExists(selected + L"\\SDKRuntime.dll"))
                        {
                            error = "Choose an SDK folder containing Launcher.exe, SDKRuntime.dll and editor modules.";
                            showError = true;
                            return;
                        }
                        if (!FarkashedLauncher::SetSetting(sdkDirectoryKey.c_str(), selected))
                        {
                            error = "Cannot save the selected SDK folder.";
                            showError = true;
                            return;
                        }
                        sdkDirectory = selected;
                        LoadExternalEngine();
                        ImportLegacyHistory(selected);
                        historyDirty = true;
                    };
            ImGui::Unindent(10.f * dpi);

            SettingsHeader("Motion", "Interface");
            ImGui::Indent(10.f * dpi);
            SDKLocalization::DrawSettings();
            ImGui::Unindent(10.f * dpi);
            ImGui::Dummy(ImVec2(0, 6.f * dpi));
            if (Switch("Background blur", "The desktop is seen through the window", &useBlur))
            {
                platform.SetBlur(useBlur);
                FarkashedLauncher::SetSetting(L"UseBlur", useBlur ? L"1" : L"0");
            }
            if (useBlur && !platform.nativeBlur)
                ImGui::TextDisabled("  Background blur is unavailable on this Windows setup.");
            ImGui::Indent(10.f * dpi);
            ImGui::SetNextItemWidth(240.f * dpi);
            ImGui::SliderFloat("Background shade", &darkening, 0.45f, 0.95f, "%.2f");
            if (ImGui::IsItemDeactivatedAfterEdit())
                FarkashedLauncher::SetSetting(L"BackgroundShade", std::to_wstring(int(darkening * 100.f)));
            ImGui::Unindent(10.f * dpi);
            if (Switch("Reduce animation", "No sparks and transitions", &reduceMotion))
                FarkashedLauncher::SetSetting(L"ReduceMotion", reduceMotion ? L"1" : L"0");
            ImGui::TextDisabled("  Colors follow the SDK theme: Level Editor, Windows, Appearance.");

            SettingsHeader("RunInGame", "Starting editors");
            if (Switch("Minimize after starting an editor", "The launcher goes to the taskbar", &minimizeOnLaunch))
                FarkashedLauncher::SetSetting(L"MinimizeOnLaunch", minimizeOnLaunch ? L"1" : L"0");
            if (Switch("DEBUG mode", "Logs SDK checks without dialogs and starts with an empty viewport", &debugMode))
                FarkashedLauncher::SetSetting(L"DebugMode", debugMode ? L"1" : L"0");

            SettingsHeader("cls_object", "InGame (OGSR)");
            ImGui::Indent(10.f * dpi);
            ImGui::PushTextWrapPos(0);
            ImGui::TextUnformatted("Choose the Shadow of Chernobyl 1.0006 game folder once. InGame starts with F5 in Level Editor.");
            ImGui::PopTextWrapPos();
            ImGui::TextDisabled("%s", SDKInGameSetup::Binaries(sdkDirectory + L"\\InGame") && SDKInGameSetup::Resources(sdkDirectory + L"\\InGame")
                ? "Runtime installed" : "Runtime will be installed during setup");
            if (ImGui::Button("Set up InGame / change game folder..."))
                pendingAction = [this]
                    {
                        std::wstring setupError;
                        if (SDKInGameSetup::Ensure(sdkDirectory, platform.window, setupError, true))
                            MessageBoxW(platform.window, L"InGame is ready. Open a scene in Level Editor and press F5.", L"InGame", MB_OK | MB_ICONINFORMATION);
                        else if (!setupError.empty())
                        {
                            error = Utf8(setupError);
                            showError = true;
                        }
                    };
            ImGui::Dummy(ImVec2(0, 3.f * dpi));
            DrawExternalEngineSettings();
            ImGui::Unindent(10.f * dpi);
            ImGui::Dummy(ImVec2(0, 10.f * dpi));
            ImGui::EndChild();
            ImGui::PopStyleVar();
        }

        bool ResourceScreen() const
        {
            return !updateMode && (forceResourceDemo || SDKResources::Missing(sdkDirectory) || resourceDownload.Running() || resourceCheckPending);
        }

        void ChooseResourceSDK()
        {
            const auto selected = platform.PickSDKDirectory(L"Select the SDK root or the folder containing Launcher.exe");
            if (selected.empty()) return;
            for (const auto& candidate : { selected, selected + L"\\bins", selected + L"\\bin" })
            {
                bool containsEditor = false;
                for (const auto& editor : Editors)
                    containsEditor = containsEditor || FarkashedLauncher::FileExists(candidate + L"\\" + editor.executable);
                if (!containsEditor || !FarkashedLauncher::FileExists(candidate + L"\\Launcher.exe") ||
                    !FarkashedLauncher::FileExists(candidate + L"\\SDKRuntime.dll")) continue;
                if (!FarkashedLauncher::SetSetting(sdkDirectoryKey.c_str(), candidate))
                {
                    resourceCheckMessage = "Cannot save the selected SDK folder.";
                    return;
                }
                sdkDirectory = candidate;
                forceResourceDemo = false;
                ImportLegacyHistory(candidate);
                historyDirty = true;
                return;
            }
            resourceCheckMessage = "Select an SDK with Launcher.exe, SDKRuntime.dll and editor modules.";
        }

        void DrawResourceDownload()
        {
            auto* draw = ImGui::GetWindowDrawList();
            const auto root = SDKResources::ResourceRoot(sdkDirectory);
            CenteredText(draw, 176.f, "Install to: " + Utf8(root), 0.5f, 11.f);
            CenteredText(draw, 158.f, "TEMP: " + Utf8(resourceDownload.TempDirectory()), 0.5f, 11.f);
            const bool started = resourceDownload.Started();
            resourceTransition = Approach(resourceTransition, started && !resourceDescriptionPreview ? 1.f : 0.f, 8.f);
            const float descriptionAlpha = (std::max)(0.f, 1.f - resourceTransition * 2.f);
            const float progressAlpha = (std::max)(0.f, resourceTransition * 2.f - 1.f);
            if (descriptionAlpha > 0.001f)
            {
                CenteredText(draw, 221.f, "Currently X-Ray SDK is missing resources.", descriptionAlpha, 17.f);
                CenteredText(draw, 245.f, "Do you want to download and install it?", 0.85f * descriptionAlpha, 17.f);
            }
            if (resourceDownload.TestMode())
                CenteredText(draw, 195.f, "TEST MODE - simulated download and installation", 0.55f, 12.f);

            if (started && progressAlpha > 0.001f)
            {
                CenteredText(draw, 251.f, resourceDownload.Status(), 0.8f * progressAlpha, 13.f);
                const float progress = resourceDownload.Installing() || resourceDownload.Complete() ?
                    resourceDownload.InstallProgress() : resourceDownload.Progress();
                draw->AddRectFilled(Position(210.f, 285.f), Position(690.f, 293.f),
                    Tint(palette.text, 0.12f * progressAlpha), 4.f * platform.dpiScale);
                if (progress > 0.f)
                    draw->AddRectFilled(Position(210.f, 285.f), Position(210.f + 480.f * progress, 293.f),
                        Tint(palette.accent, progressAlpha), 4.f * platform.dpiScale);
                char metrics[160] = {};
                std::snprintf(metrics, sizeof(metrics), "%.1f / %.1f MiB   |   %.1f MiB/s   |   %s %.1f%%",
                    double(resourceDownload.Downloaded()) / double(SDKResources::DemoDownload::MiB),
                    double(resourceDownload.Total()) / double(SDKResources::DemoDownload::MiB),
                    resourceDownload.Rate() / double(SDKResources::DemoDownload::MiB),
                    resourceDownload.Installing() || resourceDownload.Complete() ? "Install" :
                        resourceDownload.Verifying() ? "Verify" : "Download",
                    double(progress) * 100.);
                CenteredText(draw, 305.f, metrics, 0.7f * progressAlpha, 12.f);
            }
            const char* primary = resourceDownload.Stopping() ? "Pausing..." : resourceDownload.Complete() ?
                (resourceDownload.TestMode() ? "Restart test" : "Download") :
                resourceDownload.Running() ? "Pause" : resourceDownload.Started() ? "Resume" : "Download";
            if (AnimatedButton("ResourcePrimary", 312.f, 344.f, 132.f, 27.f, primary, nullptr,
                !resourceDownload.Stopping() && !resourceCheckPending))
                pendingAction = [this]
                {
                    resourceDescriptionPreview = false;
                    resourceCheckMessage.clear();
                    if (resourceDownload.Running()) resourceDownload.Pause();
                    else resourceDownload.Start();
                };
            if (AnimatedButton("ResourceCancel", 456.f, 344.f, 132.f, 27.f, "Cancel"))
            {
                resourceDownload.Pause();
                platform.closeRequested = true;
            }
            const auto& saveError = resourceDownload.Error();
            const std::string hint = !saveError.empty() ? saveError : !resourceCheckMessage.empty() ?
                resourceCheckMessage : "Progress is saved. You can close and resume later.";
            CenteredText(draw, 385.f, hint, saveError.empty() && resourceCheckMessage.empty() ? 0.45f : 1.f, 11.f);
            if (AnimatedButton("CheckResources", 244.f, 414.f, 200.f, 27.f,
                resourceCheckPending ? "Checking..." : "Check resources", nullptr, !resourceCheckPending))
                pendingAction = [this]
                {
                    if (SDKResources::Missing(sdkDirectory))
                    {
                        resourceCheckMessage = "Required resource folders are still missing.";
                        return;
                    }
                    // Wait for the worker to stop before letting editors use files
                    // that the user has just installed manually.
                    resourceCheckPending = true;
                    resourceCheckMessage = "Stopping the download before opening the launcher...";
                    resourceDownload.Pause();
                };
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("SDK resources: %s\nSDK binaries: %s\nsettings: %s\ngamedata: %s\ngame: %s\nInGame: %s",
                    Utf8(root).c_str(), Utf8(sdkDirectory).c_str(),
                    SDKResources::DirectoryExists(root + L"\\settings") ? "found" : "missing",
                    SDKResources::DirectoryExists(root + L"\\gamedata") ? "found" : "missing",
                    SDKResources::DirectoryExists(root + L"\\game") ? "found" : "missing",
                    SDKResources::DirectoryExists(sdkDirectory + L"\\InGame") ? "found" : "missing");
            if (AnimatedButton("ChooseResourceSDK", 456.f, 414.f, 200.f, 27.f,
                "Choose SDK folder...", nullptr, !resourceDownload.Running() && !resourceCheckPending))
                pendingAction = [this] { ChooseResourceSDK(); };
            const bool showBack = resourceDownload.TestMode() && started && !resourceDescriptionPreview;
            if (AnimatedButton("ChooseResourceTemp", showBack ? 244.f : 350.f, 449.f, 200.f, 27.f,
                "Choose TEMP folder...", nullptr, !resourceDownload.Running() && !resourceCheckPending))
                pendingAction = [this]
                {
                    const auto selected = platform.PickSDKDirectory(L"Select a TEMP folder for downloading the resource archive");
                    if (!selected.empty())
                        resourceCheckMessage = resourceDownload.SetTempDirectory(selected) ?
                            "TEMP folder saved. Cached data will move when you resume." : resourceDownload.TempError();
                };
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            {
                ULARGE_INTEGER free = {};
                if (GetDiskFreeSpaceExW(resourceDownload.TempDirectory().c_str(), &free, nullptr, nullptr))
                    ImGui::SetTooltip("TEMP: %s\nFree space: %.2f GiB\nPause the download before changing this folder.",
                        Utf8(resourceDownload.TempDirectory()).c_str(), double(free.QuadPart) / (1024. * 1024. * 1024.));
                else
                    ImGui::SetTooltip("TEMP: %s\nPause the download before changing this folder.",
                        Utf8(resourceDownload.TempDirectory()).c_str());
            }
            if (showBack &&
                AnimatedButton("ResourceDescription", 456.f, 449.f, 200.f, 27.f, "Back to description", nullptr, !resourceCheckPending))
                pendingAction = [this]
                {
                    resourceDownload.Pause();
                    resourceDescriptionPreview = true;
                };
        }

        void LoadExternalEngine()
        {
            externalEngine = SDKExternalEngine::Load(sdkDirectory);
            strncpy_s(externalArguments, Utf8(externalEngine.arguments).c_str(), _TRUNCATE);
        }

        void DrawExternalEngineSettings()
        {
            if (!ImGui::CollapsingHeader("InGame external engine")) return;
            ImGui::TextWrapped("%s", externalEngine.executable.empty() ? "No engine selected" :
                Utf8(externalEngine.executable).c_str());
            if (ImGui::Button("Choose engine EXE..."))
                pendingAction = [this]
                {
                    try
                    {
                        auto file = SDKInGameSetup::PickPath(platform.window, L"Select the game's engine executable", true);
                        if (file.empty()) return;
                        externalEngine.directory = SDKExternalEngine::DefaultDirectory(file);
                        externalEngine.executable = std::move(file);
                    }
                    catch (const SDKInGameSetup::Failure& failure)
                    {
                        error = Utf8(failure.message);
                        showError = true;
                    }
                };
            ImGui::TextWrapped("Game folder: %s", Utf8(externalEngine.directory).c_str());
            if (ImGui::Button("Choose InGame game folder..."))
                pendingAction = [this]
                {
                    auto folder = platform.PickSDKDirectory(L"Select the game folder containing gamedata or archives");
                    if (!folder.empty()) externalEngine.directory = std::move(folder);
                };
            ImGui::TextWrapped("SDK resources: %s", Utf8(externalEngine.resources).c_str());
            if (ImGui::Button("Choose SDK resources..."))
                pendingAction = [this]
                {
                    auto folder = platform.PickSDKDirectory(L"Select the SDK resource folder laid out like gamedata");
                    if (!folder.empty()) externalEngine.resources = std::move(folder);
                };
            ImGui::InputText("Launch arguments", externalArguments, sizeof(externalArguments));
            ImGui::Checkbox("Send current scene (SDK preview protocol)", &externalEngine.sceneBridge);
            if (ImGui::Button("Save external engine"))
            {
                const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, externalArguments, -1, nullptr, 0);
                if (size <= 0 || !SDKInGameSetup::File(externalEngine.executable) ||
                    !SDKExternalEngine::IsDirectory(externalEngine.directory) ||
                    !SDKExternalEngine::IsDirectory(externalEngine.resources))
                {
                    error = "Choose a valid executable, game folder and SDK resource folder.";
                    showError = true;
                }
                else
                {
                    externalEngine.arguments.resize(size);
                    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, externalArguments, -1, &externalEngine.arguments[0], size);
                    externalEngine.arguments.pop_back();
                    if (!SDKExternalEngine::Save(sdkDirectory, externalEngine))
                    {
                        error = "Cannot save the external InGame profile.";
                        showError = true;
                    }
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Use bundled OGSR"))
            {
                if (SDKExternalEngine::Save(sdkDirectory, {})) LoadExternalEngine();
                else
                {
                    error = "Cannot clear the external InGame profile.";
                    showError = true;
                }
            }
        }

    public:
        explicit LauncherUI(LauncherPlatform& platform) : platform(platform)
        {
            const auto launcherDirectory = FarkashedLauncher::ModuleDirectory();
            // A saved folder belongs to the Launcher.exe that selected it.
            uint64_t hash = 14695981039346656037ull;
            for (wchar_t c : launcherDirectory) hash = (hash ^ uint64_t(towlower(c))) * 1099511628211ull;
            sdkDirectoryKey = L"SDKDirectory_" + std::to_wstring(hash);
            sdkDirectory = FarkashedLauncher::Setting(sdkDirectoryKey.c_str());
            if (sdkDirectory.empty() || !FarkashedLauncher::FileExists(sdkDirectory + L"\\Launcher.exe") ||
                !FarkashedLauncher::FileExists(sdkDirectory + L"\\SDKRuntime.dll"))
                sdkDirectory = launcherDirectory;
            useBlur = FarkashedLauncher::Setting(L"UseBlur") != L"0";
            minimizeOnLaunch = FarkashedLauncher::Setting(L"MinimizeOnLaunch") == L"1";
            reduceMotion = FarkashedLauncher::Setting(L"ReduceMotion") == L"1";
            debugMode = FarkashedLauncher::Setting(L"DebugMode") == L"1";
            const std::wstring shade = FarkashedLauncher::Setting(L"BackgroundShade");
            if (!shade.empty())
                darkening = (std::max)(0.45f, (std::min)(0.95f, float(_wtoi(shade.c_str())) / 100.f));
            platform.SetBlur(useBlur);
            ImportLegacyHistory(sdkDirectory);
            int count = 0;
            auto args = CommandLineToArgvW(GetCommandLineW(), &count);
            if (args)
            {
                for (int i = 1; i < count; ++i)
                    if (wcscmp(args[i], L"--test-resource-download") == 0) forceResourceDemo = true;
                LocalFree(args);
            }
        }

        void LoadFonts()
        {
            ImGui_ImplDX9_InvalidateDeviceObjects();
            ImGuiIO& io = ImGui::GetIO();
            io.Fonts->Clear();
            SDKLocalization::Initialize(io);
            ImFontConfig configuration;
            configuration.OversampleH = 2;
            configuration.OversampleV = 2;
            const float size = 16.f * platform.dpiScale;
            ImFont* font = nullptr;
            const LauncherAssetData customFont = platform.Asset(IDR_LAUNCHER_FONT);
            if (customFont.data && customFont.size)
            {
                configuration.FontDataOwnedByAtlas = false;
                strcpy_s(configuration.Name, "Roboto Regular");
                font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(customFont.data),
                    int(customFont.size), size, &configuration, SDKLocalization::GlyphRanges());
                configuration.FontDataOwnedByAtlas = true;
                configuration.Name[0] = 0;
            }
            wchar_t windowsDirectory[MAX_PATH] = {};
            GetWindowsDirectoryW(windowsDirectory, MAX_PATH);
            const std::wstring fallback = std::wstring(windowsDirectory) + L"\\Fonts\\segoeui.ttf";
            if (FarkashedLauncher::FileExists(fallback))
            {
                configuration.MergeMode = font != nullptr;
                font = io.Fonts->AddFontFromFileTTF(Utf8(fallback).c_str(), size, &configuration, SDKLocalization::GlyphRanges());
            }
            if (io.Fonts->Fonts.empty())
            {
                configuration.MergeMode = false;
                configuration.SizePixels = size;
                io.Fonts->AddFontDefault(&configuration);
            }
            SDKLocalization::AddFontFallbacks(io.Fonts->Fonts[0], size, SDKLocalization::GlyphRanges());
            // Bold for headings, Thin for large titles (ModernUI::FindFont finds them by name)
            const auto addFace = [&](unsigned id, const char* name, float faceSize)
            {
                const LauncherAssetData face = platform.Asset(id);
                if (!face.data || !face.size)
                    return;
                ImFontConfig config;
                config.OversampleH = 2;
                config.OversampleV = 2;
                config.FontDataOwnedByAtlas = false;
                strcpy_s(config.Name, name);
                ImFont* added = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(face.data), int(face.size), faceSize, &config, SDKLocalization::GlyphRanges());
                SDKLocalization::AddFontFallbacks(added, faceSize, SDKLocalization::GlyphRanges());
            };
            addFace(IDR_FONT_BOLD, "Roboto Bold", size);
            addFace(IDR_FONT_THIN, "Roboto Thin", 34.f * platform.dpiScale);
            if (font)
                io.FontDefault = font;
            io.Fonts->Build();
            ImGui::StyleColorsDark();
            ImGuiStyle& style = ImGui::GetStyle();
            style.WindowRounding = 12.f;
            style.FrameRounding = 7.f;
            style.PopupRounding = 10.f;
            style.GrabRounding = 6.f;
            style.FramePadding = ImVec2(10.f, 6.f);
            style.ShadowSize = 18.f;
            style.WindowPadding = ImVec2(12.f, 12.f);
            style.ItemSpacing = ImVec2(8.f, 6.f);
            style.ScrollbarSize = 6.f;
            style.ScaleAllSizes(platform.dpiScale);
            // Decode/crop once per DPI change, then area-filter at the physical
            // drawing size. Icons are not resampled from 256 px by two GPU taps.
            logo = platform.LoadTexture(IDR_LAUNCHER_LOGO, unsigned(std::round(430.f * platform.dpiScale)),
                unsigned(std::round(221.f * platform.dpiScale)));
            for (size_t i = 0; i < Editors.size(); ++i)
            {
                icons[i] = platform.LoadTexture(Editors[i].icon, unsigned(std::round(28.f * platform.dpiScale)));
                smallIcons[i] = platform.LoadTexture(Editors[i].icon, unsigned(std::round(19.f * platform.dpiScale)));
            }
            assetWarning = !logo;
            for (const auto& icon : icons)
                assetWarning = assetWarning || !icon;

            platform.fontsDirty = false;
        }

        void InitializeUpdates()
        {
            if (updates.InitializeFromCommandLine())
            {
                updateMode = true;
                sdkDirectory = updates.Target();
                historyDirty = true;
            }
        }
        void OpenPath(const std::wstring& path)
        {
            if (updates.Busy() || ResourceScreen()) return;
            const std::wstring fullPath = FarkashedLauncher::FullPath(path);
            const std::wstring editor = EditorForFile(fullPath);
            if (editor.empty())
            {
                error = "Open a .level scene, .object model or particle .xr library.\n"
                    "Shader and material libraries are managed inside Shader Editor.";
                showError = true;
                return;
            }
            Launch(editor, fullPath, sdkDirectory);
        }

        void ExecutePending()
        {
            auto action = std::move(pendingAction);
            pendingAction = {};
            if (action)
                action();
        }

        void TickResources()
        {
            if (!resourceDownload.Running() && (resourceTarget != sdkDirectory || resourceDownload.TestMode() != forceResourceDemo))
            {
                resourceDownload.Initialize(sdkDirectory, forceResourceDemo);
                resourceTransition = 0.f;
                resourceDescriptionPreview = false;
                resourceCheckMessage.clear();
                resourceTarget = sdkDirectory;
            }
            if (platform.closeRequested || !ResourceScreen())
            {
                if (resourceDownload.Running()) resourceDownload.Pause();
            }
            resourceDownload.Poll();
            if (resourceCheckPending && !resourceDownload.Running())
            {
                resourceCheckPending = false;
                // Recheck after stopping: files may have changed while waiting.
                if (SDKResources::Missing(sdkDirectory))
                    resourceCheckMessage = "Required resource folders are still missing.";
                else
                {
                    forceResourceDemo = false;
                    resourceCheckMessage.clear();
                    historyDirty = true;
                    status = "Resources found.";
                    statusExpires = ImGui::GetTime() + 5.;
                }
            }
        }

        void Draw()
        {
            updates.Poll();
            if (updates.Busy()) platform.closeRequested = false;
            if (!status.empty() && ImGui::GetTime() >= statusExpires)
                status.clear();
            if (!platform.moving && (historyDirty || ImGui::GetTime() >= nextRefresh))
                RefreshHistory();
            if (startTime < 0.)
                startTime = ImGui::GetTime();
            opacity = Approach(opacity, platform.closeRequested ? 0.f : 1.f, platform.closeRequested ? 18.f : 9.f);
            if (platform.closeRequested && opacity < 0.015f)
                PostQuitMessage(0);
            ReadPalette();
            ReadGlass();
            UpdatePalette();
            const float dpi = platform.dpiScale;
            const ImVec2 display = ImGui::GetIO().DisplaySize;
            ImGui::SetNextWindowPos(ImVec2(0, 0));
            ImGui::SetNextWindowSize(display);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
            ImGui::Begin("##Launcher", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus);
            ImGui::PopStyleVar(2);
            ImDrawList* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(ImVec2(0, 0), display, Tint(palette.background, platform.nativeBlur ? darkening : 1.f));
            DrawBackdrop(draw);
            // Half a stroke inset keeps every pixel inside the HWND without a gap.
            const float thickness = (std::max)(1.f, 1.5f * dpi), halfStroke = thickness * .5f;
            draw->AddRect(ImVec2(halfStroke, halfStroke), ImVec2(display.x - halfStroke, display.y - halfStroke), Tint(palette.accent, .75f), 0.f, 0, thickness);

            // ---- caption
            const bool resourceScreen = ResourceScreen();
            const float captionY = 22.f;
            {
                const ImVec2 c = Position(26.f, captionY);
                const float angle = reduceMotion ? -1.5708f : -1.5708f + float(ImGui::GetTime()) * .25f;
                for (int i = 0; i < 3; ++i)
                {
                    const float from = angle + float(i) * 2.0943951f - .5235988f, to = from + 1.0471976f;
                    draw->PathArcTo(c, 9.f * dpi, from, to, 8);
                    draw->PathArcTo(c, 3.1f * dpi, to, from, 6);
                    draw->PathFillConvex(Tint(palette.accent));
                }
                draw->AddCircleFilled(c, 1.9f * dpi, Tint(palette.accent), 12);
                Text(draw, 44.f, captionY - 8.f, "X-RAY SDK", 1.f, 15.f, 1000.f, false, true);
                Text(draw, 128.f, captionY - 8.f, resourceScreen ? "Resources" : settingsPage ? "Settings" : "Farkashed Edition", .5f, 15.f);
            }
            const auto caption = [&](const char* id, float x, int kind)
            {
                ImGui::SetCursorPos(Position(x, 7.f));
                const bool clicked = ImGui::InvisibleButton(id, Position(32.f, 30.f));
                auto& animation = animations[ImGui::GetID(id)];
                animation.hover = Approach(animation.hover, ImGui::IsItemHovered() && !platform.moving ? 1.f : 0.f, 15.f);
                if (animation.hover > .01f)
                    draw->AddRectFilled(Position(x, 7.f), Position(x + 32.f, 37.f), kind ? Color(.86f, .2f, .22f, animation.hover) : Tint(palette.text, .12f * animation.hover), 8.f * dpi);
                const ImVec2 c = Position(x + 16.f, 22.f);
                const float s = 5.f * dpi;
                const ImU32 ink = kind ? Tint(ModernUI::Mix(palette.text, ImVec4(1, 1, 1, 1), animation.hover), .6f + .4f * animation.hover) : Tint(palette.text, .6f + .4f * animation.hover);
                if (kind)
                {
                    draw->AddLine(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), ink, 1.5f * dpi);
                    draw->AddLine(ImVec2(c.x + s, c.y - s), ImVec2(c.x - s, c.y + s), ink, 1.5f * dpi);
                }
                else
                    draw->AddLine(ImVec2(c.x - s, c.y), ImVec2(c.x + s, c.y), ink, 1.5f * dpi);
                return clicked;
            };
            if (caption("Minimize", 824.f, 0))
                pendingAction = [this] { ShowWindow(platform.window, SW_MINIMIZE); };
            if (caption("Close", 860.f, 1) && !updates.Busy())
                platform.closeRequested = true;

            if (resourceScreen)
                DrawResourceDownload();
            else
            {
                // The pages slide: the main one to the left, settings come from the right
                page = Approach(page, settingsPage ? 1.f : 0.f, 11.f);
                const float home = 1.f - page;
                if (home > .01f)
                {
                    const float shift = -page * 70.f, fade = opacity;
                    opacity *= home;
                    if (logo)
                    {
                        const float appear = Appear(0.f), breath = reduceMotion ? 0.f : std::sin(float(ImGui::GetTime()) * 1.3f) * 2.f;
                        const ImVec2 position = Position(54.f + shift, 44.f + breath + (1.f - appear) * 16.f);
                        const ImVec2 topLeft(std::round(position.x), position.y);
                        ModernUI::Glow(draw, Position(0.f, 44.f), Position(560.f, 300.f), ImVec2(topLeft.x + logo->width * .5f, topLeft.y + logo->height * .5f), 190.f * dpi,
                            ImVec4(palette.accent.x, palette.accent.y, palette.accent.z, .12f * opacity * appear));
                        Image(draw, logo.get(), topLeft, ImVec2(topLeft.x + float(logo->width), topLeft.y + float(logo->height)), appear);
                    }
                    else
                        Text(draw, 90.f + shift, 130.f, "FARKASHED EDITION", 1.f, 32.f);
                    // One SDK: the Level Editor hosts the Actor, Shader and Particle editors as tabs of its window
                    LaunchPanel(24.f + shift, 292.f, 512.f);
                    DrawRecentFiles(560.f + shift, 56.f, 316.f, 426.f);
                    opacity = fade;
                }
                if (page > .01f)
                {
                    const float fade = opacity;
                    DrawSettings(24.f, 56.f, 852.f, 426.f, page);
                    opacity = fade;
                }
                // ---- lower row
                const float row = 504.f, rowAppear = Appear(.4f), drop = (1.f - rowAppear) * 14.f;
                const float fade = opacity;
                opacity *= rowAppear;
                if (!updates.Busy())
                {
                    if (AnimatedButton("Settings", 24.f, row + drop, 130.f, 34.f, settingsPage ? "Back" : "Settings"))
                    {
                        settingsPage = !settingsPage;
                        if (settingsPage)
                            LoadExternalEngine();
                    }
                    if (AnimatedButton("Updates", 164.f, row + drop, 150.f, 34.f, "Check updates"))
                        pendingAction = [this] {
                            if (SDKUpdates::Open(sdkDirectory)) platform.closeRequested = true;
                            else { error = "Cannot open SDK updater."; showError = true; }
                        };
                    if (AnimatedButton("OpenFile", 726.f, row + drop, 150.f, 34.f, "Open file..."))
                        pendingAction = [this]
                        {
                            const std::wstring file = platform.PickFile();
                            if (!file.empty())
                                OpenPath(file);
                        };
                }
                const std::string hint = assetWarning ? "Some artwork is missing" : !status.empty() ? status : Utf8(sdkDirectory);
                Text(draw, 332.f, row + drop + 9.f, hint, status.empty() && !assetWarning ? .32f : .85f, 12.f, 380.f);
                opacity = fade;
                updates.Draw(dpi);
            }
            if (showError)
            {
                ImGui::OpenPopup("Cannot open file or editor");
                showError = false;
            }
            ImGui::SetNextWindowPos(Position(450.f, 280.f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
            ImGui::SetNextWindowSize(Position(450.f, 0.f), ImGuiCond_Appearing);
            if (ImGui::BeginPopupModal("Cannot open file or editor", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 414.f * platform.dpiScale);
                ImGui::TextUnformatted(error.c_str());
                ImGui::PopTextWrapPos();
                if (ImGui::Button("OK", Position(100.f, 0.f)))
                    ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Escape))
            {
                if (settingsPage) settingsPage = false;
                else if (!updates.Busy()) platform.closeRequested = true;
            }
            ImGui::End();
        }
    };
}

extern "C"
{
    __declspec(dllexport) DWORD NvOptimusEnablement = 1;
    __declspec(dllexport) DWORD AmdPowerXpressRequestHighPerformance = 1;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand)
{
    int editorExitCode = 0;
    if (RunSDKEditorHost(editorExitCode))
        return editorExitCode;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(com))
        return 1;
    LauncherPlatform platform;
    if (!platform.Initialize(instance))
    {
        SDKDialogs::ShowWide(nullptr, L"Could not initialize the launcher. Check DirectX 9 and LauncherAssets.dll beside Launcher.exe.",
            L"X-Ray SDK Launcher", MB_OK | MB_ICONERROR);
        platform.Shutdown();
        CoUninitialize();
        return 1;
    }
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::GetIO().IniFilename = nullptr;
    ImGui_ImplWin32_Init(platform.window);
    ImGui_ImplDX9_Init(platform.device);
    SDKDialogs::Initialize(platform.window);
    {
        LauncherUI ui(platform);
        ui.LoadFonts();
        ui.InitializeUpdates();
        ShowWindow(platform.window, showCommand);
        UpdateWindow(platform.window);
        FarkashedDiscord::Presence discord;
        discord.Initialize();
        bool drawing = false;
        const auto drawFrame = [&]() -> bool
        {
            if (drawing || IsIconic(platform.window) || !platform.PrepareFrame())
                return false;
            drawing = true;
            if (platform.fontsDirty)
                ui.LoadFonts();
            ImGui_ImplDX9_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();
            ui.Draw();
            ImGui::Render();
            const bool rendered = platform.Render();
            drawing = false;
            return rendered;
        };
        platform.redrawDuringMove = drawFrame;
        while (platform.PumpMessages())
        {
            ui.TickResources();
            discord.Tick("In Launcher", "");
            if (IsIconic(platform.window))
            {
                if (platform.closeRequested)
                    break;
                MsgWaitForMultipleObjects(0, nullptr, FALSE, 100, QS_ALLINPUT);
                continue;
            }
            auto dropped = std::move(platform.droppedFiles);
            platform.droppedFiles.clear();
            for (const auto& path : dropped)
                ui.OpenPath(path);
            const bool rendered = drawFrame();
            ui.ExecutePending();
            if (!rendered)
                Sleep(20);
        }
        platform.redrawDuringMove = {};

    } // Release artwork while the D3D device and ImGui context still exist.
    SDKDialogs::Shutdown();
    ImGui_ImplDX9_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    platform.Shutdown();
    CoUninitialize();
    return 0;
}
