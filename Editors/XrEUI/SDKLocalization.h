#pragma once
#include "imgui.h"

#if defined(XR_IMGUI_STANDALONE)
#define SDK_LOCALIZATION_API
#elif defined(XR_SDK_RUNTIME_BUILD)
#define SDK_LOCALIZATION_API __declspec(dllexport)
#else
#define SDK_LOCALIZATION_API __declspec(dllimport)
#endif

namespace SDKLocalization
{
    // UTF-8 display text only. Original widget labels still supply ImGui IDs.
    SDK_LOCALIZATION_API const char* Text(const char* english);
    SDK_LOCALIZATION_API void TranslateRange(const char*& begin, const char*& end);
    SDK_LOCALIZATION_API void Initialize(ImGuiIO& io);
    SDK_LOCALIZATION_API const ImWchar* GlyphRanges();
    SDK_LOCALIZATION_API void AddFontFallbacks(ImFont* font, float size, const ImWchar* ranges,
        const ImWchar* required = nullptr);
    SDK_LOCALIZATION_API void DrawSettings();
}
