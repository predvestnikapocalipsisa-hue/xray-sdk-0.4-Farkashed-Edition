#pragma once
#include "SDKMessageBox.h"
#include <string>
#include <vector>
#include <cwchar>

// The file dialog of the SDK. It replaces the Windows dialogs everywhere:
// - SDKFiles::Show / Pick: a separate modal window, it may be called from anywhere, even inside an editor frame;
// - SDKFiles::Browser: the same browser drawn into an ImGui window of the caller, frame by frame.
// Paths are UTF-16; Narrow() gives the code page of the engine.
namespace SDKFiles
{
    enum : unsigned
    {
        Save = 1u,              // a name to write to; an existing file is confirmed first
        Folder = 2u,            // a folder instead of files
        Multiple = 4u,          // several files at once
        NoOverwritePrompt = 8u, // Save without the confirmation
    };

    // patterns: "*.dds;*.tga"; nullptr or "*.*": all files
    struct Filter { const wchar_t* name; const wchar_t* patterns; };
    // A shortcut in the side bar; icon: a name of ModernUI::IconPath, nullptr for a folder
    struct Place { const wchar_t* name; const wchar_t* path; const char* icon; };

    struct Options
    {
        HWND owner = nullptr;
        const wchar_t* title = nullptr;    // "Open" / "Save as" / "Select folder" when empty
        unsigned flags = 0;
        const wchar_t* folder = nullptr;   // where the dialog starts
        const wchar_t* fileName = nullptr; // a name, or a full path which also gives the folder
        const Filter* filters = nullptr;
        int filterCount = 0;
        int filterIndex = 0;
        const Place* places = nullptr;
        int placeCount = 0;
    };

    class SDK_DIALOG_API Browser
    {
    public:
        enum Result { Pending, Accepted, Cancelled };
        explicit Browser(const Options& options);
        ~Browser();
        Browser(const Browser&) = delete;
        Browser& operator=(const Browser&) = delete;
        // Fills the free space of the current window. Escape cancels.
        Result Draw();
        int Count() const;
        const wchar_t* Path(int index) const;
        const char* Title() const; // UTF-8
        const char* Icon() const;  // for the caption
        bool Saving() const;
    private:
        struct Impl;
        Impl* impl;
    };

    // Returns the number of chosen paths, 0 when cancelled. The paths are written one after another,
    // each ends with '\0', the list ends with one more '\0'.
    SDK_DIALOG_API int Show(const Options& options, wchar_t* result, size_t capacity);

    inline std::vector<std::wstring> Pick(const Options& options)
    {
        std::vector<wchar_t> buffer(1u << 17);
        std::vector<std::wstring> paths;
        const int count = Show(options, buffer.data(), buffer.size());
        for (const wchar_t* p = buffer.data(); count > 0 && *p; p += std::wcslen(p) + 1)
            paths.emplace_back(p);
        return paths;
    }

    // A path in the ANSI code page of the engine; empty when some character has no equivalent there
    inline std::string Narrow(const std::wstring& path)
    {
        if (path.empty()) return {};
        const bool utf8 = GetACP() == CP_UTF8;
        BOOL substituted = FALSE;
        const DWORD flags = utf8 ? 0 : WC_NO_BEST_FIT_CHARS;
        const int size = WideCharToMultiByte(CP_ACP, flags, path.c_str(), -1, nullptr, 0, nullptr, utf8 ? nullptr : &substituted);
        if (size <= 1 || substituted) return {};
        std::string result(size, '\0');
        WideCharToMultiByte(CP_ACP, flags, path.c_str(), -1, &result[0], size, nullptr, utf8 ? nullptr : &substituted);
        if (substituted) return {};
        result.pop_back();
        return result;
    }

    inline std::wstring Widen(const char* text, UINT codePage = CP_ACP)
    {
        if (!text || !*text) return {};
        const int size = MultiByteToWideChar(codePage, 0, text, -1, nullptr, 0);
        if (size <= 1) return {};
        std::wstring result(size, L'\0');
        MultiByteToWideChar(codePage, 0, text, -1, &result[0], size);
        result.pop_back();
        return result;
    }

    // One file, in the code page of the engine; false when cancelled
    inline bool PickOne(const Options& options, std::string& path)
    {
        const std::vector<std::wstring> paths = Pick(options);
        if (paths.empty()) return false;
        path = Narrow(paths.front());
        return !path.empty();
    }
}
