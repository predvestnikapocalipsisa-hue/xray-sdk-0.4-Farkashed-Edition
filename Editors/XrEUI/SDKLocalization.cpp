#ifdef XR_IMGUI_STANDALONE
#include <windows.h>
#else
#include "stdafx.h"
#endif
#include "SDKLocalization.h"
#include "../../Launcher/RecentFiles.h"
#include <shellapi.h>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <cstring>

namespace
{
    struct Language
    {
        std::wstring id, path;
        std::string name;
        std::map<std::string, std::string> strings;
    };

    std::string UTF8(const std::wstring& value)
    {
        const int n = WideCharToMultiByte(CP_UTF8, 0, value.data(), int(value.size()), nullptr, 0, nullptr, nullptr);
        std::string result(n, '\0');
        if (n) WideCharToMultiByte(CP_UTF8, 0, value.data(), int(value.size()), &result[0], n, nullptr, nullptr);
        return result;
    }

    std::string Trim(std::string value)
    {
        const auto begin = value.find_first_not_of(" \t\r");
        return begin == std::string::npos ? std::string() : value.substr(begin, value.find_last_not_of(" \t\r") - begin + 1);
    }

    bool Unescape(const std::string& input, std::string& result)
    {
        result.clear();
        for (size_t i = 0; i < input.size(); ++i)
        {
            char c = input[i];
            if (c == '\\')
            {
                if (++i == input.size()) return false;
                c = input[i];
                if (c == 'n') c = '\n';
                else if (c == 't') c = '\t';
                else if (c != '\\' && c != '=') return false;
            }
            result += c;
        }
        return true;
    }

    // The same ordered printf arguments are required, including widths and
    // length modifiers. Catalogs cannot introduce %n or reinterpret arguments.
    bool Format(const std::string& text, std::vector<std::string>& signature)
    {
        for (size_t i = 0; i < text.size(); ++i)
        {
            if (text[i] != '%') continue;
            if (i + 1 < text.size() && text[i + 1] == '%') { ++i; continue; }
            const size_t start = i++;
            while (i < text.size() && std::strchr("-+ #0'", text[i])) ++i;
            while (i < text.size() && ((text[i] >= '0' && text[i] <= '9') || text[i] == '*')) ++i;
            if (i < text.size() && text[i] == '.')
                while (++i < text.size() && ((text[i] >= '0' && text[i] <= '9') || text[i] == '*')) {}
            const size_t modifier = i;
            while (i < text.size() && std::strchr("hlLjztwI12346", text[i])) ++i;
            if (i >= text.size())
            {
                // A trailing percent in a static UI label is literal.
                signature.push_back("literal-percent");
                continue;
            }
            if (!std::strchr("diuoxXfFeEgGaAcCsSp", text[i])) return false;
            const std::string flags = text.substr(start, modifier - start);
            signature.push_back(std::string(std::count(flags.begin(), flags.end(), '*'), '*') + text.substr(modifier, i - modifier + 1));
        }
        return true;
    }

    bool Load(const std::wstring& path, Language& language)
    {
        std::ifstream file(path.c_str(), std::ios::binary | std::ios::ate);
        if (!file || file.tellg() <= 0 || file.tellg() > 4 * 1024 * 1024) return false;
        std::string contents(size_t(file.tellg()), '\0');
        file.seekg(0);
        file.read(&contents[0], std::streamsize(contents.size()));
        if (!file || contents.find('\0') != std::string::npos ||
            !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, contents.data(), int(contents.size()), nullptr, 0)) return false;
        if (contents.compare(0, 3, "\xef\xbb\xbf") == 0) contents.erase(0, 3);
        std::istringstream lines(contents);
        std::string line, section;
        while (std::getline(lines, line))
        {
            line = Trim(line);
            if (line.empty() || line[0] == ';' || line[0] == '#') continue;
            if (line[0] == '[') { section = line; continue; }
            size_t at = 0;
            for (; at < line.size(); ++at)
            {
                if (line[at] == '\\') { ++at; continue; }
                if (line[at] == '=') break;
            }
            if (at >= line.size()) return false;
            std::string key, value;
            if (!Unescape(Trim(line.substr(0, at)), key) || !Unescape(Trim(line.substr(at + 1)), value)) return false;
            if (section == "[language]" && key == "name") language.name = value;
            else if (section == "[strings]")
            {
                if (key.empty() || value.empty() || value.find("##") != std::string::npos) return false;
                std::vector<std::string> sourceFormat, targetFormat;
                if (!Format(key, sourceFormat) || !Format(value, targetFormat) || sourceFormat != targetFormat) return false;
                if (!language.strings.emplace(key, value).second) return false;
            }
        }
        language.path = path;
        return !language.name.empty() && language.name.size() < 256;
    }

    struct Localization
    {
        std::wstring directory, selected = L"en", active = L"en";
        std::vector<Language> languages;
        std::map<std::string, std::string> strings;
        std::map<std::string, std::string> displayCache;
        std::set<const char*> translatedPointers;
        std::string error;
        ImVector<ImWchar> glyphs, requiredGlyphs;
        ULONGLONG nextPoll = 0;

        void Refresh()
        {
            std::map<std::wstring, Language> available;
            error.clear();
            for (const auto& root : {FarkashedLauncher::ModuleDirectory() + L"\\localization", directory})
            {
                if (root.empty()) continue;
                WIN32_FIND_DATAW item{};
                HANDLE search = FindFirstFileW((root + L"\\*.ini").c_str(), &item);
                if (search == INVALID_HANDLE_VALUE) continue;
                do
                {
                    if (item.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                    std::wstring id = item.cFileName;
                    if (id == L"en.ini" || id.find(L".template.") != std::wstring::npos) continue;
                    Language language;
                    language.id = id;
                    if (Load(root + L"\\" + id, language)) available[id] = std::move(language);
                    else error += UTF8(id) + ": invalid language file. ";
                } while (FindNextFileW(search, &item));
                FindClose(search);
            }
            languages = {Language{L"en", {}, "English (default)", {}}};
            for (auto& pair : available) languages.push_back(std::move(pair.second));
            selected = FarkashedLauncher::Setting(L"InterfaceLanguage");
            if (selected.empty()) selected = L"en";
        }

        Localization()
        {
            const auto history = FarkashedLauncher::HistoryPath();
            if (!history.empty()) directory = history.substr(0, history.find_last_of(L"\\/")) + L"\\localization";
            Refresh();
            for (const auto& language : languages)
                if (language.id == selected) { active = selected; strings = language.strings; break; }
            if (active != selected) error += "Selected language is unavailable. English is active.";
            ImFontGlyphRangesBuilder ranges;
            ImFontAtlas baseAtlas;
            for (const auto& language : languages) ranges.AddText(language.name.c_str());
            for (const auto& pair : strings)
            {
                ranges.AddText(pair.second.c_str());
                translatedPointers.insert(pair.second.c_str());
            }
            ranges.BuildRanges(&requiredGlyphs);
            ranges.AddRanges(baseAtlas.GetGlyphRangesCyrillic());
            ranges.BuildRanges(&glyphs);
        }
    };

    Localization& State() { static Localization state; return state; }
}

const char* SDKLocalization::Text(const char* english)
{
    const char* end = nullptr;
    TranslateRange(english, end);
    return english;
}

void SDKLocalization::TranslateRange(const char*& begin, const char*& end)
{
    auto& state = State();
    if (!begin || state.strings.empty() || state.translatedPointers.count(begin)) return;
    const std::string source = end ? std::string(begin, end) : std::string(begin);
    auto found = state.strings.find(source);
    if (found != state.strings.end())
    {
        begin = found->second.c_str();
        end = begin + found->second.size();
        return;
    }
    // Spaces used as visual indentation are outside the dictionary key.
    const auto cached = state.displayCache.find(source);
    if (cached != state.displayCache.end())
    {
        begin = cached->second.c_str();
        end = begin + cached->second.size();
        return;
    }
    const std::string trimmed = Trim(source);
    if (trimmed != source && !trimmed.empty())
    {
        found = state.strings.find(trimmed);
        if (found != state.strings.end())
        {
            const auto at = source.find(trimmed);
            auto& display = state.displayCache[source];
            display = source.substr(0, at) + found->second + source.substr(at + trimmed.size());
            begin = display.c_str();
            end = begin + display.size();
            state.translatedPointers.insert(begin);
        }
    }
}

void SDKLocalization::Initialize(ImGuiIO& io)
{
    State();
    io.LocalizeTextFn = TranslateRange;
}

const ImWchar* SDKLocalization::GlyphRanges() { return State().glyphs.Data; }

void SDKLocalization::AddFontFallbacks(ImFont* font, float size, const ImWchar* ranges, const ImWchar* required)
{
    if (!required) required = State().requiredGlyphs.Data;
    auto* atlas = ImGui::GetIO().Fonts;
    atlas->Build();
    wchar_t windowsDirectory[MAX_PATH];
    const UINT length = GetWindowsDirectoryW(windowsDirectory, MAX_PATH);
    if (!length || length >= MAX_PATH || !font) return;
    for (const auto* name : {L"segoeui.ttf", L"malgun.ttf", L"meiryo.ttc", L"msyh.ttc"})
    {
        bool missing = false;
        for (int range = 0; required[range]; range += 2)
            for (unsigned code = required[range]; code <= required[range + 1]; ++code)
                if (code >= 32 && !font->FindGlyphNoFallback(static_cast<ImWchar>(code))) missing = true;
        if (!missing) break;
        const auto path = std::wstring(windowsDirectory) + L"\\Fonts\\" + name;
        if (!FarkashedLauncher::FileExists(path)) continue;
        ImFontConfig config;
        config.MergeMode = true;
        config.DstFont = font;
        config.OversampleH = 2;
        if (atlas->AddFontFromFileTTF(UTF8(path).c_str(), size, &config, ranges)) atlas->Build();
    }
}

void SDKLocalization::DrawSettings()
{
    auto& state = State();
    const ULONGLONG now = GetTickCount64();
    if (now >= state.nextPoll)
    {
        state.nextPoll = now + 1000;
        state.selected = FarkashedLauncher::Setting(L"InterfaceLanguage");
        if (state.selected.empty()) state.selected = L"en";
    }
    const Language* selected = nullptr;
    for (const auto& language : state.languages) if (language.id == state.selected) selected = &language;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * .65f);
    if (ImGui::BeginCombo("Language", selected ? selected->name.c_str() : Text("Unavailable language")))
    {
        for (const auto& language : state.languages)
        {
            ImGui::PushID(UTF8(language.id).c_str());
            if (ImGui::Selectable(language.name.c_str(), language.id == state.selected))
            {
                if (FarkashedLauncher::SetSetting(L"InterfaceLanguage", language.id)) state.selected = language.id;
                else state.error = "Cannot save the selected language.";
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    ImGui::TextWrapped("English is used for missing translations. Language is shared by the launcher and all editors.");
    if (state.selected != state.active) ImGui::TextWrapped("Restart the launcher and editors to apply the language.");
    const auto& style = ImGui::GetStyle();
    const float buttonsWidth = ImGui::CalcTextSize(Text("Open languages folder")).x +
        ImGui::CalcTextSize(Text("Refresh languages")).x + 4.f * style.FramePadding.x + style.ItemSpacing.x;
    const bool sameLine = buttonsWidth <= ImGui::GetContentRegionAvail().x;
    if (ImGui::Button("Open languages folder") && !state.directory.empty())
    {
        if (CreateDirectoryW(state.directory.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS)
        {
            CopyFileW((FarkashedLauncher::ModuleDirectory() + L"\\localization\\en.template.ini").c_str(),
                (state.directory + L"\\en.template.ini").c_str(), TRUE);
            CopyFileW((FarkashedLauncher::ModuleDirectory() + L"\\localization\\custom.template.ini").c_str(),
                (state.directory + L"\\custom.template.ini").c_str(), TRUE);
            CopyFileW((FarkashedLauncher::ModuleDirectory() + L"\\localization\\README.md").c_str(),
                (state.directory + L"\\README.md").c_str(), TRUE);
            ShellExecuteW(nullptr, L"open", state.directory.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        else state.error = "Cannot open the languages folder.";
    }
    if (sameLine) ImGui::SameLine();
    if (ImGui::Button("Refresh languages")) state.Refresh();
    if (!state.error.empty()) ImGui::TextWrapped("%s", state.error.c_str());
}
