// The containers of the engine use their own allocators
#define _ENFORCE_MATCHING_ALLOCATORS 0
#ifdef XR_IMGUI_STANDALONE
#include <windows.h>
#include <d3d9.h>
#include "imgui.h"
#else
#include "stdafx.h"
#endif
#include "SDKFileDialog.h"
#include "SDKLocalization.h"
#include "SDKLoading.h"
#include "ModernUI.h"
#include "imgui_internal.h"
#include "imgui_impl_dx9.h"
#include "imgui_impl_win32.h"
#include "../../LauncherAssets/ResourceIds.h"
#include <dwmapi.h>
#include <shlobj.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <algorithm>
#include <filesystem>
#include <set>
#include <string>
#include <vector>
#include <cwctype>
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shlwapi.lib")

extern LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace
{
namespace fs = std::filesystem;

std::string U8(const std::wstring& text)
{
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string result(size > 0 ? size : 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, &result[0], size, nullptr, nullptr);
    result.pop_back();
    return result;
}

std::wstring W(const char* utf8)
{
    if (!utf8 || !*utf8) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    std::wstring result(size > 0 ? size : 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, &result[0], size);
    result.pop_back();
    return result;
}

std::wstring Lower(std::wstring text)
{
    if (!text.empty()) CharLowerBuffW(&text[0], DWORD(text.size()));
    return text;
}

// * and ?, case is ignored
bool Match(const wchar_t* pattern, const wchar_t* name)
{
    while (*pattern)
    {
        if (*pattern == L'*')
        {
            while (*pattern == L'*') ++pattern;
            if (!*pattern) return true;
            for (; *name; ++name)
                if (Match(pattern, name)) return true;
            return false;
        }
        if (!*name) return false;
        if (*pattern != L'?' && std::towlower(*pattern) != std::towlower(*name)) return false;
        ++pattern;
        ++name;
    }
    return !*name;
}

std::vector<std::wstring> SplitPatterns(const wchar_t* patterns)
{
    std::vector<std::wstring> result;
    if (!patterns) return result;
    std::wstring current;
    for (const wchar_t* p = patterns;; ++p)
    {
        if (!*p || *p == L';' || *p == L',')
        {
            while (!current.empty() && current.front() == L' ') current.erase(current.begin());
            while (!current.empty() && current.back() == L' ') current.pop_back();
            if (!current.empty())
            {
                // ".dds" is understood as "*.dds"
                if (current.front() == L'.') current.insert(current.begin(), L'*');
                if (current == L"*.*" || current == L"*") { result.clear(); return result; }
                result.push_back(current);
            }
            current.clear();
            if (!*p) break;
        }
        else current += *p;
    }
    return result;
}

const char* IconFor(const fs::path& path, bool directory)
{
    if (directory) return "Folder";
    const std::wstring ext = Lower(path.extension().wstring());
    struct Kind { const wchar_t* ext; const char* icon; };
    static const Kind kinds[] = {
        {L".level", "Scene"}, {L".object", "cls_object"}, {L".ogf", "cls_object"}, {L".dm", "cls_object"}, {L".obj", "cls_object"},
        {L".dds", "Image"}, {L".tga", "Image"}, {L".png", "Image"}, {L".jpg", "Image"}, {L".jpeg", "Image"}, {L".bmp", "Image"}, {L".thm", "Image"},
        {L".ogg", "Sound"}, {L".wav", "Sound"}, {L".mp3", "Sound"},
        {L".script", "Script"}, {L".lua", "Script"}, {L".xpy", "Script"}, {L".py", "Script"}, {L".cpp", "Script"}, {L".h", "Script"},
        {L".ltx", "Config"}, {L".cfg", "Config"}, {L".ini", "Config"}, {L".xml", "Config"}, {L".json", "Config"},
        {L".omf", "Motion"}, {L".skl", "Motion"}, {L".skls", "Motion"}, {L".anm", "Motion"}, {L".anms", "Motion"},
        {L".xr", "Layers"}, {L".group", "cls_group"}, {L".part", "Layers"}, {L".log", "Log"}, {L".txt", "Log"}};
    for (const Kind& kind : kinds)
        if (ext == kind.ext) return kind.icon;
    return "Log";
}

std::string SizeText(ULONGLONG bytes)
{
    char text[32];
    if (bytes < 1024) sprintf_s(text, "%llu B", bytes);
    else if (bytes < 1024ull * 1024) sprintf_s(text, "%.0f KB", double(bytes) / 1024.0);
    else if (bytes < 1024ull * 1024 * 1024) sprintf_s(text, "%.1f MB", double(bytes) / (1024.0 * 1024.0));
    else sprintf_s(text, "%.2f GB", double(bytes) / (1024.0 * 1024.0 * 1024.0));
    return text;
}

fs::path KnownFolder(REFKNOWNFOLDERID id)
{
    PWSTR value = nullptr;
    if (FAILED(SHGetKnownFolderPath(id, 0, nullptr, &value))) return {};
    fs::path result(value);
    CoTaskMemFree(value);
    return result;
}

bool IsDirectory(const fs::path& path)
{
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

bool IsFile(const fs::path& path)
{
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

// A name Windows accepts for a file or a folder
bool ValidName(const std::wstring& name)
{
    if (name.empty() || name.size() > 255 || name.back() == L'.' || name.back() == L' ') return false;
    for (wchar_t ch : name)
        if (ch < 32 || wcschr(L"\\/:*?\"<>|", ch)) return false;
    std::wstring stem = Lower(name.substr(0, name.find(L'.')));
    static const wchar_t* reserved[] = { L"con", L"prn", L"aux", L"nul", L"conin$", L"conout$" };
    for (const wchar_t* word : reserved) if (stem == word) return false;
    if (stem.size() == 4 && (stem.compare(0, 3, L"com") == 0 || stem.compare(0, 3, L"lpt") == 0) && iswdigit(stem[3])) return false;
    return true;
}
}

// ------------------------------------------------------------------------------------------------
struct SDKFiles::Browser::Impl
{
    struct Entry
    {
        fs::path path;
        std::wstring key;   // lowercase name for the search
        std::string name, type, modified, size;
        ULONGLONG time = 0, bytes = 0;
        bool directory = false;
        const char* icon = "Log";
    };
    struct FilterItem { std::string label; std::vector<std::wstring> patterns; };
    struct PlaceItem { std::string name, detail; fs::path path; const char* icon; float used = -1.f; };

    bool saving = false, folderMode = false, multiple = false, confirmOverwrite = true;
    std::string title;
    std::vector<FilterItem> filters;
    int filter = 0;
    std::vector<PlaceItem> places, system, drives;

    fs::path directory;
    std::vector<fs::path> history;
    size_t historyAt = 0;
    std::vector<Entry> entries;
    std::vector<int> visible;
    std::set<std::wstring> selected; // full paths, lowercase
    int anchor = -1, cursor = -1;
    int sortColumn = 0;
    bool ascending = true;

    char fileName[2048] = {}, search[256] = {}, address[4096] = {}, folderName[256] = {};
    bool editingAddress = false, focusAddress = false, focusName = true, focusFolder = false, scrollToCursor = false;
    bool nameEdited = false;
    std::string error, folderError;
    fs::path replaceCandidate;
    bool askReplace = false;
    std::vector<fs::path> result;
    std::vector<std::wstring> resultText;
    float s = 1.f;

    explicit Impl(const SDKFiles::Options& options)
    {
        saving = (options.flags & SDKFiles::Save) != 0;
        folderMode = (options.flags & SDKFiles::Folder) != 0;
        multiple = !saving && !folderMode && (options.flags & SDKFiles::Multiple) != 0;
        confirmOverwrite = !(options.flags & SDKFiles::NoOverwritePrompt);
        title = options.title && *options.title ? U8(options.title) :
            folderMode ? "Select folder" : saving ? "Save as" : multiple ? "Open files" : "Open";

        for (int i = 0; i < options.filterCount && options.filters; ++i)
        {
            FilterItem item;
            item.patterns = SplitPatterns(options.filters[i].patterns);
            item.label = options.filters[i].name ? U8(options.filters[i].name) : std::string();
            if (item.label.empty()) item.label = item.patterns.empty() ? "All files" : U8(options.filters[i].patterns);
            filters.push_back(item);
        }
        if (filters.empty() && !folderMode) filters.push_back({ "All files", {} });
        filter = (std::max)(0, (std::min)(options.filterIndex, int(filters.size()) - 1));

        for (int i = 0; i < options.placeCount && options.places; ++i)
        {
            const SDKFiles::Place& place = options.places[i];
            if (!place.path || !IsDirectory(place.path)) continue;
            places.push_back({ U8(place.name ? place.name : place.path), std::string(), fs::path(place.path).lexically_normal(), place.icon ? place.icon : "Folder" });
        }
        const auto known = [&](REFKNOWNFOLDERID id, const char* name, const char* icon)
        {
            const fs::path path = KnownFolder(id);
            if (!path.empty() && IsDirectory(path)) system.push_back({ name, std::string(), path, icon });
        };
        known(FOLDERID_Desktop, "Desktop", "Render");
        known(FOLDERID_Documents, "Documents", "Log");
        known(FOLDERID_Downloads, "Downloads", "Download");
        system.push_back({ "This PC", std::string(), fs::path(), "Window" });
        LoadDrives();

        // Where to start: the folder of the given path, the given folder, the first place
        fs::path start = options.folder && *options.folder ? fs::path(options.folder) : fs::path();
        if (options.fileName && *options.fileName)
        {
            const fs::path given(options.fileName);
            if (given.has_parent_path() && given.is_absolute())
            {
                if (start.empty() || IsDirectory(given.parent_path())) start = given.parent_path();
            }
            if (!folderMode)
            {
                const std::string name = U8(given.filename().wstring());
                strncpy_s(fileName, name.c_str(), _TRUNCATE);
            }
        }
        if (saving && !fileName[0]) strncpy_s(fileName, ("untitled" + DefaultExtension()).c_str(), _TRUNCATE);
        if (start.empty() || !IsDirectory(start))
            start = !places.empty() ? places.front().path : KnownFolder(FOLDERID_Documents);
        Navigate(start);
    }

    void LoadDrives()
    {
        drives.clear();
        wchar_t list[512] = {};
        GetLogicalDriveStringsW(511, list);
        for (const wchar_t* drive = list; *drive; drive += wcslen(drive) + 1)
        {
            const UINT type = GetDriveTypeW(drive);
            wchar_t label[MAX_PATH] = {};
            // An empty card reader or DVD drive is not shown
            const UINT mode = SetErrorMode(SEM_FAILCRITICALERRORS);
            const bool ready = GetVolumeInformationW(drive, label, MAX_PATH, nullptr, nullptr, nullptr, nullptr, 0) != 0;
            SetErrorMode(mode);
            if (!ready && type != DRIVE_FIXED) continue;
            std::wstring letter(drive);
            while (!letter.empty() && letter.back() == L'\\') letter.pop_back();
            const char* kind = type == DRIVE_REMOTE ? "Network" : type == DRIVE_REMOVABLE ? "Removable" : type == DRIVE_CDROM ? "Disc" : "Local disk";
            PlaceItem item{ label[0] ? U8(label) + " (" + U8(letter) + ")" : std::string(kind) + " (" + U8(letter) + ")", std::string(), fs::path(drive), "Layers" };
            ULARGE_INTEGER available{}, total{}, free{};
            if (ready && GetDiskFreeSpaceExW(drive, &available, &total, &free) && total.QuadPart)
            {
                item.used = float(double(total.QuadPart - free.QuadPart) / double(total.QuadPart));
                item.detail = SizeText(free.QuadPart) + " free of " + SizeText(total.QuadPart);
            }
            drives.push_back(item);
        }
    }

    std::string DefaultExtension() const
    {
        if (filters.empty()) return {};
        for (const std::wstring& pattern : filters[filter].patterns)
        {
            const size_t dot = pattern.rfind(L'.');
            if (dot != std::wstring::npos && pattern.find_first_of(L"*?", dot) == std::wstring::npos)
                return U8(pattern.substr(dot));
        }
        return {};
    }

    bool Matches(const std::wstring& name) const
    {
        if (filters.empty() || filters[filter].patterns.empty()) return true;
        for (const std::wstring& pattern : filters[filter].patterns)
            if (Match(pattern.c_str(), name.c_str())) return true;
        return false;
    }

    // ---- folder contents
    void Refresh()
    {
        entries.clear();
        error.clear();
        if (directory.empty())
        {
            LoadDrives();
            for (const PlaceItem& drive : drives)
            {
                Entry entry;
                entry.path = drive.path;
                entry.name = drive.name;
                entry.key = Lower(W(drive.name.c_str()));
                entry.directory = true;
                entry.icon = "Layers";
                entry.type = "Drive";
                entry.size = drive.detail;
                entries.push_back(entry);
            }
        }
        else
        {
            WIN32_FIND_DATAW data;
            HANDLE find = FindFirstFileExW((directory / L"*").c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
            if (find == INVALID_HANDLE_VALUE)
            {
                if (GetLastError() != ERROR_FILE_NOT_FOUND) error = "Could not read the folder. Check the path and the permissions.";
            }
            else
            {
                do
                {
                    if (!wcscmp(data.cFileName, L".") || !wcscmp(data.cFileName, L"..")) continue;
                    if (data.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) continue;
                    const bool isDirectory = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                    if (!isDirectory && (folderMode || !Matches(data.cFileName))) continue;
                    Entry entry;
                    entry.path = directory / data.cFileName;
                    entry.directory = isDirectory;
                    entry.name = U8(data.cFileName);
                    entry.key = Lower(data.cFileName);
                    entry.icon = IconFor(entry.path, isDirectory);
                    entry.time = (ULONGLONG(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
                    entry.bytes = (ULONGLONG(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
                    FILETIME local;
                    SYSTEMTIME time;
                    if (FileTimeToLocalFileTime(&data.ftLastWriteTime, &local) && FileTimeToSystemTime(&local, &time))
                    {
                        char text[32];
                        sprintf_s(text, "%02u.%02u.%04u  %02u:%02u", time.wDay, time.wMonth, time.wYear, time.wHour, time.wMinute);
                        entry.modified = text;
                    }
                    if (isDirectory) entry.type = "Folder";
                    else
                    {
                        std::string ext = U8(entry.path.extension().wstring());
                        if (!ext.empty()) ext.erase(0, 1);
                        for (char& ch : ext) ch = char(toupper((unsigned char)ch));
                        entry.type = ext.empty() ? "File" : ext;
                        entry.size = SizeText(entry.bytes);
                    }
                    entries.push_back(std::move(entry));
                } while (FindNextFileW(find, &data));
                FindClose(find);
            }
        }
        Sort();
    }

    void Sort()
    {
        std::sort(entries.begin(), entries.end(), [&](const Entry& a, const Entry& b)
        {
            if (a.directory != b.directory) return a.directory;
            int order = 0;
            if (sortColumn == 1 && a.time != b.time) order = a.time < b.time ? -1 : 1;
            else if (sortColumn == 2) order = _stricmp(a.type.c_str(), b.type.c_str());
            else if (sortColumn == 3 && a.bytes != b.bytes) order = a.bytes < b.bytes ? -1 : 1;
            // Natural order: "level2" before "level10"
            if (!order) order = StrCmpLogicalW(a.key.c_str(), b.key.c_str());
            return ascending ? order < 0 : order > 0;
        });
        Filter();
    }

    void Filter()
    {
        visible.clear();
        const std::wstring needle = Lower(W(search));
        for (int i = 0; i < int(entries.size()); ++i)
            if (needle.empty() || entries[i].key.find(needle) != std::wstring::npos) visible.push_back(i);
        cursor = anchor = -1;
    }

    void Navigate(const fs::path& target, bool record = true)
    {
        if (!target.empty() && !IsDirectory(target))
        {
            error = "The folder is unavailable or does not exist.";
            return;
        }
        std::error_code ec;
        directory = target.empty() ? target : fs::absolute(target, ec).lexically_normal();
        // "C:" and "C:\." both mean the root of the drive
        if (!directory.empty() && !directory.has_filename() && directory.has_relative_path())
            directory = directory.parent_path();
        selected.clear();
        search[0] = 0;
        editingAddress = false;
        if (record)
        {
            if (!history.empty()) history.resize(historyAt + 1);
            history.push_back(directory);
            historyAt = history.size() - 1;
        }
        Refresh();
    }

    void Up()
    {
        if (directory.empty()) return;
        const fs::path parent = directory.parent_path();
        Navigate(parent == directory || !directory.has_relative_path() ? fs::path() : parent);
    }

    static std::wstring Key(const fs::path& path) { return Lower(path.wstring()); }
    bool IsSelected(const Entry& entry) const { return selected.count(Key(entry.path)) != 0; }

    // The name field follows the selection
    void SelectionChanged()
    {
        std::vector<const Entry*> picked;
        for (int index : visible)
        {
            const Entry& entry = entries[index];
            if (IsSelected(entry) && (folderMode ? entry.directory : !entry.directory)) picked.push_back(&entry);
        }
        if (!picked.empty() && !(saving && picked.size() > 1))
        {
            std::string text;
            if (picked.size() == 1) text = picked.front()->name;
            else for (const Entry* entry : picked) text += (text.empty() ? "\"" : " \"") + entry->name + "\"";
            strncpy_s(fileName, text.c_str(), _TRUNCATE);
            nameEdited = false;
        }
        error.clear();
        askReplace = false;
    }

    void Click(int row, bool ctrl, bool shift)
    {
        const Entry& entry = entries[visible[row]];
        if (multiple && shift && anchor >= 0)
        {
            if (!ctrl) selected.clear();
            for (int i = (std::min)(anchor, row); i <= (std::max)(anchor, row); ++i) selected.insert(Key(entries[visible[i]].path));
        }
        else if (multiple && ctrl)
        {
            const std::wstring key = Key(entry.path);
            if (!selected.erase(key)) selected.insert(key);
            anchor = row;
        }
        else
        {
            selected.clear();
            selected.insert(Key(entry.path));
            anchor = row;
        }
        cursor = row;
        SelectionChanged();
    }

    // ---- the answer
    std::vector<std::wstring> TypedNames() const
    {
        std::vector<std::wstring> names;
        const std::wstring text = W(fileName);
        if (text.find(L'"') == std::wstring::npos)
        {
            std::wstring name = text;
            while (!name.empty() && name.back() == L' ') name.pop_back();
            while (!name.empty() && name.front() == L' ') name.erase(name.begin());
            if (!name.empty()) names.push_back(name);
            return names;
        }
        // "a.dds" "b.dds"
        size_t at = 0;
        while ((at = text.find(L'"', at)) != std::wstring::npos)
        {
            const size_t end = text.find(L'"', at + 1);
            if (end == std::wstring::npos) break;
            if (end > at + 1) names.push_back(text.substr(at + 1, end - at - 1));
            at = end + 1;
        }
        return names;
    }

    fs::path Resolve(const std::wstring& name) const
    {
        fs::path path(name);
        if (path.is_relative()) path = directory / path;
        std::error_code ec;
        return fs::absolute(path, ec).lexically_normal();
    }

    bool Accept()
    {
        error.clear();
        if (folderMode)
        {
            fs::path target = directory;
            bool fromSelection = false;
            if (!nameEdited)
                for (int index : visible)
                    if (IsSelected(entries[index]) && entries[index].directory) { target = entries[index].path; fromSelection = true; break; }
            const std::vector<std::wstring> names = TypedNames();
            if (!fromSelection && !names.empty())
            {
                const fs::path typed = Resolve(names.front());
                if (!IsDirectory(typed)) { error = "The folder does not exist."; return false; }
                target = typed;
            }
            if (target.empty()) { error = "Choose a folder."; return false; }
            result = { target };
            return true;
        }
        std::vector<std::wstring> names = TypedNames();
        if (names.empty())
        {
            // A selected folder opens
            for (int index : visible)
                if (IsSelected(entries[index]) && entries[index].directory) { Navigate(entries[index].path); return false; }
            error = saving ? "Enter a name for the file." : "Choose a file.";
            return false;
        }
        std::vector<fs::path> chosen;
        for (const std::wstring& name : names)
        {
            if (directory.empty() && fs::path(name).is_relative()) { error = "Open a folder first."; return false; }
            fs::path path = Resolve(name);
            if (IsDirectory(path))
            {
                if (names.size() == 1) { Navigate(path); fileName[0] = 0; return false; }
                continue;
            }
            if (saving)
            {
                const std::string ext = DefaultExtension();
                if (!ext.empty() && !Matches(path.filename().wstring())) path += W(ext.c_str());
                if (!ValidName(path.filename().wstring())) { error = "The name contains characters Windows does not allow."; return false; }
                if (!IsDirectory(path.parent_path())) { error = "The folder of the file does not exist."; return false; }
            }
            else if (!IsFile(path))
            {
                // A name without its extension
                const std::string ext = DefaultExtension();
                fs::path completed = path;
                completed += W(ext.c_str());
                if (!ext.empty() && IsFile(completed)) path = completed;
                else { error = "The file \"" + U8(path.filename().wstring()) + "\" was not found."; return false; }
            }
            chosen.push_back(path);
        }
        if (chosen.empty()) { error = "Choose a file."; return false; }
        if (saving && confirmOverwrite && IsFile(chosen.front()))
        {
            replaceCandidate = chosen.front();
            askReplace = true;
            return false;
        }
        result = chosen;
        return true;
    }

    // ---- drawing
    bool SideItem(const PlaceItem& place, const char* id)
    {
        ImGui::PushID(id);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImGuiStyle& style = ImGui::GetStyle();
        const bool detail = place.used >= 0.f;
        const float height = (detail ? 42.f : 30.f) * s, width = ImGui::GetContentRegionAvail().x;
        const ImVec2 min = ImGui::GetCursorScreenPos(), max(min.x + width, min.y + height);
        const bool pressed = ImGui::InvisibleButton("##place", ImVec2(width, height));
        const bool active = directory == place.path;
        ImGuiStorage* storage = ImGui::GetStateStorage();
        const float over = ModernUI::AnimateState(storage, ImGui::GetItemID() ^ 0x51AD9C33u, ImGui::IsItemHovered());
        const float on = ModernUI::AnimateState(storage, ImGui::GetItemID() ^ 0x19C7E2D5u, active, 14.f);
        const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
        const float rounding = 8.f * s;
        if (over > 0.f) draw->AddRectFilled(min, max, ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_ButtonHovered], .7f * over * (1.f - on))), rounding);
        if (on > 0.f)
        {
            draw->AddRectFilled(min, max, ImGui::GetColorU32(ModernUI::Alpha(accent, .15f * on)), rounding);
            draw->AddRectFilled(ImVec2(min.x, min.y + 8.f * s), ImVec2(min.x + 3.f * s, max.y - 8.f * s), ImGui::GetColorU32(ModernUI::Alpha(accent, on)), 1.5f * s);
        }
        const float icon = 16.f * s;
        const float textTop = detail ? min.y + 5.f * s : min.y + (height - ImGui::GetFontSize()) * .5f;
        ModernUI::DrawPath(ModernUI::IconPath(place.icon), ImVec2(min.x + 11.f * s, detail ? min.y + 6.f * s : min.y + (height - icon) * .5f), icon,
            ImGui::GetColorU32(ModernUI::Mix(ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], over * .6f), accent, on)), draw);
        const float textX = min.x + 36.f * s;
        draw->PushClipRect(min, ImVec2(max.x - 6.f * s, max.y), true);
        draw->AddText(ImVec2(textX, textTop), ImGui::GetColorU32(ModernUI::Mix(ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], .75f + .25f * over), style.Colors[ImGuiCol_Text], on)),
            ModernUI::DisplayText(place.name.c_str()));
        draw->PopClipRect();
        if (detail)
        {
            // Space of the drive
            const float barY = max.y - 11.f * s, barX1 = max.x - 10.f * s;
            draw->AddRectFilled(ImVec2(textX, barY), ImVec2(barX1, barY + 4.f * s), ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_Text], .10f)), 2.f * s);
            const ImVec4 fill = place.used > .9f ? ImVec4(.95f, .33f, .30f, 1.f) : accent;
            draw->AddRectFilled(ImVec2(textX, barY), ImVec2(textX + (barX1 - textX) * place.used, barY + 4.f * s), ImGui::GetColorU32(ModernUI::Alpha(fill, .85f)), 2.f * s);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", place.detail.c_str());
        }
        else if (ImGui::IsItemHovered() && !place.path.empty()) ImGui::SetTooltip("%s", U8(place.path.wstring()).c_str());
        ImGui::PopID();
        return pressed;
    }

    void SideHeader(const char* text)
    {
        ImGui::Dummy(ImVec2(0, 4.f * s));
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 8.f * s);
        ImGui::PushFont(ModernUI::BoldFont());
        ImGui::TextDisabled("%s", ModernUI::DisplayText(text));
        ImGui::PopFont();
    }

    void Breadcrumbs(float width)
    {
        const ImGuiStyle& style = ImGui::GetStyle();
        const float h = ImGui::GetFrameHeight() + 4.f * s;
        const ImVec2 min = ImGui::GetCursorScreenPos(), max(min.x + width, min.y + h);
        if (editingAddress)
        {
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(style.FramePadding.x + 4.f * s, (h - ImGui::GetFontSize()) * .5f));
            ImGui::SetNextItemWidth(width);
            if (focusAddress) { ImGui::SetKeyboardFocusHere(); }
            const bool enter = ImGui::InputText("##address", address, sizeof(address), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
            ImGui::PopStyleVar();
            if (enter)
            {
                std::wstring typed = W(address);
                // %APPDATA% and the like
                wchar_t expanded[4096];
                if (ExpandEnvironmentStringsW(typed.c_str(), expanded, 4096)) typed = expanded;
                fs::path target(typed);
                if (!typed.empty() && target.is_relative() && !directory.empty()) target = directory / target;
                if (!typed.empty() && IsFile(target))
                {
                    Navigate(target.parent_path());
                    if (!folderMode) strncpy_s(fileName, U8(target.filename().wstring()).c_str(), _TRUNCATE);
                }
                else Navigate(typed.empty() ? fs::path() : target);
            }
            else if (!focusAddress && !ImGui::IsItemActive()) editingAddress = false;
            focusAddress = false;
            return;
        }
        ImDrawList* draw = ImGui::GetWindowDrawList();
        ImGui::Dummy(ImVec2(width, h));
        const bool frameHovered = ImGui::IsItemHovered();
        draw->AddRectFilled(min, max, ImGui::GetColorU32(ImGuiCol_FrameBg), style.FrameRounding + 2.f * s);
        if (frameHovered) draw->AddRect(min, max, ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_Text], .12f)), style.FrameRounding + 2.f * s);

        struct Crumb { std::string label; fs::path path; const char* icon; };
        std::vector<Crumb> crumbs;
        crumbs.push_back({ "This PC", fs::path(), "Window" });
        if (!directory.empty())
        {
            fs::path at = directory.root_path();
            std::wstring root = directory.root_name().wstring();
            std::string drive = U8(root.empty() ? at.wstring() : root);
            if (drive.size() == 2 && drive[1] == ':') drive[0] = char(toupper((unsigned char)drive[0]));
            crumbs.push_back({ drive, at, nullptr });
            for (const fs::path& part : directory.relative_path())
            {
                if (part.empty()) continue;
                at /= part;
                crumbs.push_back({ U8(part.wstring()), at, nullptr });
            }
        }
        const float pad = 8.f * s, chevron = 14.f * s, icon = 15.f * s;
        std::vector<float> widths;
        for (const Crumb& crumb : crumbs)
            widths.push_back(ImGui::CalcTextSize(ModernUI::DisplayText(crumb.label.c_str())).x + pad * 2.f + (crumb.icon ? icon + 5.f * s : 0.f));
        const float ellipsis = ImGui::CalcTextSize("...").x + pad * 2.f + chevron;
        const float room = width - 8.f * s;
        int first = int(crumbs.size()) - 1;
        float used = widths[first];
        while (first > 0 && used + chevron + widths[first - 1] + (first - 1 > 0 ? ellipsis : 0.f) <= room) { --first; used += chevron + widths[first]; }
        float x = min.x + 4.f * s;
        const float y0 = min.y + 3.f * s, y1 = max.y - 3.f * s;
        bool anyHovered = false;
        const auto separator = [&]()
        {
            const ImVec2 c(x + chevron * .5f, (min.y + max.y) * .5f);
            const float a = 3.f * s;
            draw->AddLine(ImVec2(c.x - a * .5f, c.y - a), ImVec2(c.x + a * .5f, c.y), ImGui::GetColorU32(ImGuiCol_TextDisabled), 1.4f * s);
            draw->AddLine(ImVec2(c.x + a * .5f, c.y), ImVec2(c.x - a * .5f, c.y + a), ImGui::GetColorU32(ImGuiCol_TextDisabled), 1.4f * s);
            x += chevron;
        };
        if (first > 0)
        {
            draw->AddText(ImVec2(x + pad, (min.y + max.y - ImGui::GetFontSize()) * .5f), ImGui::GetColorU32(ImGuiCol_TextDisabled), "...");
            x += ellipsis - chevron;
            separator();
        }
        for (int i = first; i < int(crumbs.size()); ++i)
        {
            if (i > first) separator();
            ImGui::PushID(i);
            ImGui::SetCursorScreenPos(ImVec2(x, y0));
            const bool last = i == int(crumbs.size()) - 1;
            const float w = (std::min)(widths[i], max.x - 4.f * s - x);
            if (w <= 4.f * s) { ImGui::PopID(); break; }
            if (ImGui::InvisibleButton("##crumb", ImVec2(w, y1 - y0)) && !last) Navigate(crumbs[i].path);
            const bool hovered = ImGui::IsItemHovered();
            anyHovered |= hovered;
            const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            if (hovered) draw->AddRectFilled(a, b, ImGui::GetColorU32(ImGuiCol_ButtonHovered), style.FrameRounding);
            float tx = a.x + pad;
            const ImU32 ink = ImGui::GetColorU32(last ? ImGuiCol_Text : hovered ? ImGuiCol_Text : ImGuiCol_TextDisabled);
            if (crumbs[i].icon)
            {
                ModernUI::DrawPath(ModernUI::IconPath(crumbs[i].icon), ImVec2(tx, (a.y + b.y - icon) * .5f), icon, ink, draw);
                tx += icon + 5.f * s;
            }
            draw->PushClipRect(a, b, true);
            draw->AddText(last ? ModernUI::BoldFont() : ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(tx, (a.y + b.y - ImGui::GetFontSize()) * .5f), ink,
                ModernUI::DisplayText(crumbs[i].label.c_str()));
            draw->PopClipRect();
            if (hovered && !last) ImGui::SetTooltip("%s", crumbs[i].path.empty() ? ModernUI::DisplayText("This PC") : U8(crumbs[i].path.wstring()).c_str());
            x += w;
            ImGui::PopID();
        }
        // The bar is the last item, so the next one on this line lines up with it
        ImGui::SetCursorScreenPos(min);
        ImGui::Dummy(ImVec2(width, h));
        // A click on the free part of the bar turns it into a text field
        if (!anyHovered && ImGui::IsMouseHoveringRect(min, max) && ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        {
            strncpy_s(address, U8(directory.wstring()).c_str(), _TRUNCATE);
            editingAddress = focusAddress = true;
        }
    }

    bool ToolButton(const char* id, const char* icon, const char* tip, bool enabled)
    {
        ImGui::BeginDisabled(!enabled);
        const bool pressed = ModernUI::IconButton(id, icon, ImGui::GetFrameHeight() + 4.f * s, tip);
        ImGui::EndDisabled();
        return pressed && enabled;
    }

    void Toolbar()
    {
        const ImGuiStyle& style = ImGui::GetStyle();
        if (ToolButton("##back", "ArrowLeft", "Back (Alt+Left)", historyAt > 0)) { --historyAt; Navigate(history[historyAt], false); }
        ImGui::SameLine(0, 2.f * s);
        if (ToolButton("##forward", "ArrowRight", "Forward (Alt+Right)", historyAt + 1 < history.size())) { ++historyAt; Navigate(history[historyAt], false); }
        ImGui::SameLine(0, 2.f * s);
        if (ToolButton("##up", "ArrowUp", "Up one level (Backspace)", !directory.empty())) Up();
        ImGui::SameLine(0, 2.f * s);
        if (ToolButton("##refresh", "Refresh", "Refresh (F5)", true)) Refresh();
        ImGui::SameLine(0, 8.f * s);
        const float searchWidth = (std::min)(240.f * s, ImGui::GetContentRegionAvail().x * .3f);
        const float folderButton = ImGui::GetFrameHeight() + 4.f * s;
        const float crumbs = ImGui::GetContentRegionAvail().x - searchWidth - folderButton - style.ItemSpacing.x * 2.f;
        Breadcrumbs(crumbs);
        ImGui::SameLine();
        // SearchField adds 2 px of padding itself: the same height as the address bar
        if (ModernUI::SearchField("##search", "Search in this folder", search, sizeof(search), searchWidth)) Filter();
        ImGui::SameLine();
        if (ToolButton("##newfolder", "Plus", "New folder", !directory.empty()))
        {
            folderName[0] = 0;
            folderError.clear();
            focusFolder = true;
            ImGui::OpenPopup("##new_folder");
        }
        if (ImGui::BeginPopup("##new_folder"))
        {
            ImGui::TextUnformatted(ModernUI::DisplayText("New folder"));
            ImGui::SetNextItemWidth(280.f * s);
            if (focusFolder) { ImGui::SetKeyboardFocusHere(); focusFolder = false; }
            bool create = ImGui::InputTextWithHint("##folder_name", "Name of the folder", folderName, sizeof(folderName), ImGuiInputTextFlags_EnterReturnsTrue);
            if (!folderError.empty()) ImGui::TextColored(style.Colors[ImGuiCol_CheckMark], "%s", ModernUI::DisplayText(folderError.c_str()));
            if (ImGui::Button("Create", ImVec2(136.f * s, 0))) create = true;
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(136.f * s, 0))) ImGui::CloseCurrentPopup();
            if (create)
            {
                const std::wstring name = W(folderName);
                if (!ValidName(name)) folderError = "Invalid folder name.";
                else if (CreateDirectoryW((directory / name).c_str(), nullptr))
                {
                    const fs::path created = directory / name;
                    Refresh();
                    selected = { Key(created) };
                    ImGui::CloseCurrentPopup();
                }
                else folderError = GetLastError() == ERROR_ALREADY_EXISTS ? "A folder with this name already exists." : "Could not create the folder. Check the permissions.";
            }
            ImGui::EndPopup();
        }
    }

    void Sidebar(float height)
    {
        const ImGuiStyle& style = ImGui::GetStyle();
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.f * s, 6.f * s));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(style.ItemSpacing.x, 2.f * s));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10.f * s);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ModernUI::Mix(style.Colors[ImGuiCol_WindowBg], style.Colors[ImGuiCol_Text], .035f));
        ImGui::BeginChild("##sidebar", ImVec2(210.f * s, height), false, ImGuiWindowFlags_AlwaysUseWindowPadding);
        if (!places.empty())
        {
            SideHeader("SDK");
            for (size_t i = 0; i < places.size(); ++i)
            {
                char id[16]; sprintf_s(id, "p%zu", i);
                if (SideItem(places[i], id)) Navigate(places[i].path);
            }
        }
        SideHeader("Computer");
        for (size_t i = 0; i < system.size(); ++i)
        {
            char id[16]; sprintf_s(id, "s%zu", i);
            if (SideItem(system[i], id)) Navigate(system[i].path);
        }
        if (!drives.empty())
        {
            SideHeader("Drives");
            for (size_t i = 0; i < drives.size(); ++i)
            {
                char id[16]; sprintf_s(id, "d%zu", i);
                if (SideItem(drives[i], id)) Navigate(drives[i].path);
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(3);
    }

    // Returns true when a file was opened with a double click
    bool List(float height)
    {
        const ImGuiStyle& style = ImGui::GetStyle();
        const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
        bool open = false;
        fs::path enter;
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10.f * s);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.f * s, 4.f * s));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ModernUI::Mix(style.Colors[ImGuiCol_WindowBg], style.Colors[ImGuiCol_Text], .02f));
        ImGui::BeginChild("##list", ImVec2(0, height), false, ImGuiWindowFlags_AlwaysUseWindowPadding | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PushStyleColor(ImGuiCol_Header, ModernUI::Alpha(accent, .22f));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ModernUI::Alpha(style.Colors[ImGuiCol_ButtonHovered], .75f));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, ModernUI::Alpha(accent, .32f));
        ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_TableBorderLight, ModernUI::Alpha(style.Colors[ImGuiCol_Text], .05f));
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(8.f * s, 0.f));
        if (ImGui::BeginTable("##entries", 4, ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable | ImGuiTableFlags_Sortable |
            ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_NoBordersInBody | ImGuiTableFlags_SizingFixedFit))
        {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_DefaultSort | ImGuiTableColumnFlags_WidthStretch, 1.f, 0);
            ImGui::TableSetupColumn("Date modified", ImGuiTableColumnFlags_WidthFixed, 140.f * s, 1);
            ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 80.f * s, 2);
            ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_PreferSortDescending, 90.f * s, 3);
            // The header: ImGui keeps the clicks and the sorting, the look is drawn here
            const float headerHeight = 32.f * s;
            ImGui::TableNextRow(ImGuiTableRowFlags_Headers, headerHeight);
            ImGuiTable* table = ImGui::GetCurrentTable();
            for (int column = 0; column < 4; ++column)
            {
                ImGui::TableSetColumnIndex(column);
                const ImVec2 cell = ImGui::GetCursorScreenPos();
                const float cellWidth = ImGui::GetContentRegionAvail().x;
                const ImVec4 none(0, 0, 0, 0);
                ImGui::PushStyleColor(ImGuiCol_Header, none);
                ImGui::PushStyleColor(ImGuiCol_HeaderHovered, none);
                ImGui::PushStyleColor(ImGuiCol_HeaderActive, none);
                ImGui::PushStyleColor(ImGuiCol_Text, none);
                ImGui::PushID(column);
                ImGui::TableHeader("##header");
                ImGui::PopID();
                ImGui::PopStyleColor(4);
                const bool hovered = ImGui::IsItemHovered(), sorted = column == sortColumn;
                const float over = ModernUI::AnimateState(ImGui::GetStateStorage(), ImGui::GetID("header") + column, hovered);
                ImDrawList* draw = ImGui::GetWindowDrawList();
                const char* name = ModernUI::DisplayText(ImGui::TableGetColumnName(column));
                ImFont* font = sorted ? ModernUI::BoldFont() : ImGui::GetFont();
                const float textWidth = font->CalcTextSizeA(ImGui::GetFontSize(), FLT_MAX, 0.f, name).x;
                const float arrow = sorted ? 12.f * s : 0.f;
                const bool right = column == 3;
                const float x = right ? cell.x + cellWidth - textWidth - arrow : cell.x + (column == 0 ? 2.f * s : 0.f);
                const float y = cell.y + (headerHeight - ImGui::GetFontSize()) * .5f;
                const ImVec4 ink = ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], sorted ? 1.f : over * .8f);
                draw->AddText(font, ImGui::GetFontSize(), ImVec2(x, y), ImGui::GetColorU32(ink), name);
                if (sorted)
                {
                    const ImVec2 c(x + textWidth + 7.f * s, cell.y + headerHeight * .5f);
                    const float a = 3.2f * s, dir = ascending ? -1.f : 1.f;
                    draw->AddTriangleFilled(ImVec2(c.x - a, c.y - dir * a * .5f), ImVec2(c.x + a, c.y - dir * a * .5f), ImVec2(c.x, c.y + dir * a * .7f),
                        ImGui::GetColorU32(accent));
                }
                if (column == 3)
                {
                    // A hairline under the whole header
                    draw->PushClipRect(table->OuterRect.Min, table->OuterRect.Max, false);
                    const float line = cell.y + headerHeight - 1.f;
                    draw->AddLine(ImVec2(table->OuterRect.Min.x + 4.f * s, line), ImVec2(table->OuterRect.Max.x - 4.f * s, line),
                        ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_Text], .08f)), 1.f);
                    draw->PopClipRect();
                }
            }
            if (ImGuiTableSortSpecs* sort = ImGui::TableGetSortSpecs())
                if (sort->SpecsDirty && sort->SpecsCount)
                {
                    sortColumn = sort->Specs[0].ColumnUserID;
                    ascending = sort->Specs[0].SortDirection != ImGuiSortDirection_Descending;
                    Sort();
                    sort->SpecsDirty = false;
                }
            const float rowHeight = 30.f * s;
            ImGuiListClipper clipper;
            clipper.Begin(int(visible.size()), rowHeight);
            if (scrollToCursor && cursor >= 0) clipper.ForceDisplayRangeByIndices(cursor, cursor + 1);
            const ImGuiIO& io = ImGui::GetIO();
            while (clipper.Step())
                for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
                {
                    const Entry& entry = entries[visible[row]];
                    ImGui::PushID(row);
                    ImGui::TableNextRow(0, rowHeight);
                    ImGui::TableSetColumnIndex(0);
                    const ImVec2 origin = ImGui::GetCursorScreenPos();
                    const bool isSelected = IsSelected(entry);
                    if (ImGui::Selectable("##entry", isSelected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick |
                        ImGuiSelectableFlags_AllowItemOverlap, ImVec2(0, rowHeight)))
                    {
                        Click(row, io.KeyCtrl, io.KeyShift);
                        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                        {
                            if (entry.directory) enter = entry.path;
                            else open = true;
                        }
                    }
                    if (scrollToCursor && row == cursor) { ImGui::SetScrollHereY(); scrollToCursor = false; }
                    if (ImGui::BeginPopupContextItem("##entry_menu"))
                    {
                        if (!isSelected) Click(row, false, false);
                        if (ImGui::MenuItem(entry.directory ? "Open folder" : (saving ? "Choose" : "Open"))) { if (entry.directory) enter = entry.path; else open = true; }
                        if (ImGui::MenuItem("Copy path")) ImGui::SetClipboardText(U8(entry.path.wstring()).c_str());
                        if (ImGui::MenuItem("Show in Explorer"))
                        {
                            const std::wstring args = L"/select,\"" + entry.path.wstring() + L"\"";
                            ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
                        }
                        ImGui::EndPopup();
                    }
                    ImDrawList* draw = ImGui::GetWindowDrawList();
                    const float icon = 17.f * s;
                    const ImVec4 iconInk = entry.directory ? accent : ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], .35f);
                    ModernUI::DrawPath(ModernUI::IconPath(entry.icon), ImVec2(origin.x + 2.f * s, origin.y + (rowHeight - icon) * .5f), icon, ImGui::GetColorU32(iconInk), draw);
                    const float textY = origin.y + (rowHeight - ImGui::GetFontSize()) * .5f;
                    draw->AddText(ImVec2(origin.x + icon + 10.f * s, textY), ImGui::GetColorU32(ImGuiCol_Text), entry.name.c_str());
                    const auto cell = [&](int column, const std::string& text, bool right)
                    {
                        ImGui::TableSetColumnIndex(column);
                        const ImVec2 at = ImGui::GetCursorScreenPos();
                        const float w = ImGui::GetContentRegionAvail().x;
                        const float tw = ImGui::CalcTextSize(text.c_str()).x;
                        draw->AddText(ImVec2(right ? at.x + w - tw : at.x, textY), ImGui::GetColorU32(ImGuiCol_TextDisabled), text.c_str());
                    };
                    cell(1, entry.modified, false);
                    cell(2, entry.type, false);
                    cell(3, entry.size, true);
                    ImGui::PopID();
                }
            ImGui::EndTable();
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(5);
        // Nothing to show: say why
        if (visible.empty())
        {
            const ImVec2 pos = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
            const char* text = !error.empty() && entries.empty() ? error.c_str() : search[0] ? "Nothing matches the search." :
                folderMode ? "No folders here." : "No matching files in this folder.";
            text = ModernUI::DisplayText(text);
            const float icon = 40.f * s;
            const ImVec2 center(pos.x + size.x * .5f, pos.y + size.y * .5f);
            ImDrawList* draw = ImGui::GetWindowDrawList();
            ModernUI::DrawPath(ModernUI::IconPath(search[0] ? "Search" : "Folder"), ImVec2(center.x - icon * .5f, center.y - icon - 6.f * s), icon,
                ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_TextDisabled], .6f)), draw);
            const float tw = ImGui::CalcTextSize(text).x;
            draw->AddText(ImVec2(center.x - tw * .5f, center.y + 6.f * s), ImGui::GetColorU32(ImGuiCol_TextDisabled), text);
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        if (!enter.empty()) { Navigate(enter); return false; }
        return open;
    }

    // Arrows, Enter, Backspace and the rest while no text field is typed into
    bool Keys()
    {
        const ImGuiIO& io = ImGui::GetIO();
        if (!ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) return false;
        if (io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_LeftArrow) && historyAt > 0) { --historyAt; Navigate(history[historyAt], false); }
        if (io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_RightArrow) && historyAt + 1 < history.size()) { ++historyAt; Navigate(history[historyAt], false); }
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) Refresh();
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_L, false))
        {
            strncpy_s(address, U8(directory.wstring()).c_str(), _TRUNCATE);
            editingAddress = focusAddress = true;
        }
        if (io.WantTextInput) return false;
        if (ImGui::IsKeyPressed(ImGuiKey_Backspace)) Up();
        if (!visible.empty())
        {
            int move = 0;
            if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) move = 1;
            if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) move = -1;
            if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) move = 10;
            if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) move = -10;
            if (ImGui::IsKeyPressed(ImGuiKey_Home)) move = -int(visible.size());
            if (ImGui::IsKeyPressed(ImGuiKey_End)) move = int(visible.size());
            if (move)
            {
                const int row = (std::max)(0, (std::min)(int(visible.size()) - 1, (cursor < 0 ? (move > 0 ? -1 : int(visible.size())) : cursor) + move));
                Click(row, false, io.KeyShift);
                scrollToCursor = true;
            }
            if (multiple && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A, false))
            {
                for (int index : visible) if (!entries[index].directory) selected.insert(Key(entries[index].path));
                SelectionChanged();
            }
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))
        {
            if (cursor >= 0 && cursor < int(visible.size()) && entries[visible[cursor]].directory && !folderMode) { Navigate(entries[visible[cursor]].path); return false; }
            return true;
        }
        return false;
    }

    SDKFiles::Browser::Result Draw()
    {
        s = ImClamp(ImGui::GetFontSize() / 16.f, .75f, 3.f);
        const ImGuiStyle& base = ImGui::GetStyle();
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.f * s, 8.f * s));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2((std::max)(base.FramePadding.x, 9.f * s), (std::max)(base.FramePadding.y, 5.f * s)));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, (std::max)(base.FrameRounding, 6.f * s));
        const ImGuiStyle& style = ImGui::GetStyle();
        bool accept = false, cancel = false;

        Toolbar();
        const float footer = ImGui::GetFrameHeight() * 2.f + style.ItemSpacing.y * 2.f + 8.f * s;
        const float body = (std::max)(120.f * s, ImGui::GetContentRegionAvail().y - footer);
        Sidebar(body);
        ImGui::SameLine();
        if (List(body)) accept = true;

        // ---- the name and the type
        ImGui::Dummy(ImVec2(0, 2.f * s));
        const float label = 70.f * s;
        const float filterWidth = filters.size() > 1 ? (std::min)(260.f * s, ImGui::GetContentRegionAvail().x * .32f) : 0.f;
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", ModernUI::DisplayText(folderMode ? "Folder" : multiple ? "Files" : "Name"));
        ImGui::SameLine(label);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - (filterWidth > 0.f ? filterWidth + style.ItemSpacing.x : 0.f));
        if (focusName) { ImGui::SetKeyboardFocusHere(); focusName = false; }
        if (ImGui::InputTextWithHint("##filename", folderMode ? "The current folder, or the name of a folder in it" : saving ? "Name of the file" : "Name of the file, or a full path",
            fileName, sizeof(fileName), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll))
            accept = true;
        if (ImGui::IsItemEdited()) { nameEdited = true; error.clear(); askReplace = false; }
        if (filterWidth > 0.f)
        {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(filterWidth);
            if (ImGui::BeginCombo("##filter", ModernUI::DisplayText(filters[filter].label.c_str())))
            {
                for (int i = 0; i < int(filters.size()); ++i)
                    if (ImGui::Selectable(ModernUI::DisplayText(filters[i].label.c_str()), i == filter) && i != filter)
                    {
                        filter = i;
                        // The extension of a typed name follows the type
                        const std::string ext = DefaultExtension();
                        if (saving && !ext.empty() && fileName[0] && !strchr(fileName, '"'))
                        {
                            fs::path name(W(fileName));
                            name.replace_extension(W(ext.c_str()));
                            strncpy_s(fileName, U8(name.wstring()).c_str(), _TRUNCATE);
                        }
                        Refresh();
                    }
                ImGui::EndCombo();
            }
        }

        // ---- status and actions
        const float buttonWidth = 120.f * s;
        const float actions = buttonWidth * 2.f + style.ItemSpacing.x;
        const float rowY = ImGui::GetCursorPosY();
        ImGui::AlignTextToFramePadding();
        if (askReplace)
        {
            const float icon = 16.f * s;
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ModernUI::DrawPath(ModernUI::IconPath("Warning"), ImVec2(p.x, p.y + (ImGui::GetFrameHeight() - icon) * .5f), icon, ImGui::GetColorU32(ImVec4(1.f, .70f, .22f, 1.f)));
            ImGui::SetCursorScreenPos(ImVec2(p.x + icon + 8.f * s, p.y));
            ImGui::AlignTextToFramePadding();
            ImGui::Text("%s  %s", ("\"" + U8(replaceCandidate.filename().wstring()) + "\"").c_str(), ModernUI::DisplayText("already exists. Replace it?"));
        }
        else if (!error.empty())
            ImGui::TextColored(ImVec4(.95f, .40f, .38f, 1.f), "%s", ModernUI::DisplayText(error.c_str()));
        else
        {
            int count = 0;
            for (int index : visible) if (IsSelected(entries[index])) ++count;
            char status[96];
            if (count > 1) sprintf_s(status, "%d / %d", count, int(visible.size()));
            else sprintf_s(status, "%d", int(visible.size()));
            ImGui::TextDisabled("%s %s", status, ModernUI::DisplayText(count > 1 ? "selected" : "items"));
        }
        ImGui::SetCursorPosY(rowY);
        ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - actions);
        if (askReplace)
        {
            if (ImGui::Button("Keep", ImVec2(buttonWidth, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) askReplace = false;
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(.85f, .30f, .28f, .9f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(.95f, .36f, .33f, 1.f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
            if (ImGui::Button("Replace", ImVec2(buttonWidth, 0)))
            {
                result = { replaceCandidate };
                askReplace = false;
            }
            ImGui::PopStyleColor(3);
        }
        else
        {
            if (ImGui::Button("Cancel", ImVec2(buttonWidth, 0))) cancel = true;
            ImGui::SameLine();
            const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
            ImGui::PushStyleColor(ImGuiCol_Button, ModernUI::Alpha(accent, .85f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, accent);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ModernUI::Mix(accent, ImVec4(0, 0, 0, 1), .2f));
            ImGui::PushStyleColor(ImGuiCol_Text, ModernUI::Contrast(accent));
            if (ImGui::Button(folderMode ? "Select folder" : saving ? "Save" : "Open", ImVec2(buttonWidth, 0))) accept = true;
            ImGui::PopStyleColor(4);
        }

        if (!askReplace && Keys()) accept = true;
        const bool escape = !askReplace && !editingAddress && ImGui::IsKeyPressed(ImGuiKey_Escape, false) &&
            !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
        if (escape) cancel = true;
        ImGui::PopStyleVar(3);

        if (cancel) return SDKFiles::Browser::Cancelled;
        if (accept && result.empty()) Accept();
        if (!result.empty())
        {
            resultText.clear();
            for (const fs::path& path : result) resultText.push_back(path.wstring());
            return SDKFiles::Browser::Accepted;
        }
        return SDKFiles::Browser::Pending;
    }
};

SDKFiles::Browser::Browser(const Options& options) : impl(new Impl(options)) {}
SDKFiles::Browser::~Browser() { delete impl; }
SDKFiles::Browser::Result SDKFiles::Browser::Draw() { return impl->Draw(); }
int SDKFiles::Browser::Count() const { return int(impl->resultText.size()); }
const wchar_t* SDKFiles::Browser::Path(int index) const { return index >= 0 && index < Count() ? impl->resultText[index].c_str() : L""; }
const char* SDKFiles::Browser::Title() const { return impl->title.c_str(); }
const char* SDKFiles::Browser::Icon() const { return impl->folderMode ? "Folder" : impl->saving ? "Save" : "Folder"; }
bool SDKFiles::Browser::Saving() const { return impl->saving; }

// ------------------------------------------------------------------------------------------------
// The separate window: an own device and ImGui context, like the message boxes.
namespace
{
struct Host
{
    ImGuiContext* context = nullptr;
    int captionHeight = 40, closeWidth = 48, border = 6;
    bool close = false;
    UINT width = 0, height = 0; // the size of the client area, changed by WM_SIZE
    POINT minimum{ 640, 420 };
};

LRESULT CALLBACK HostProc(HWND window, UINT message, WPARAM w, LPARAM l)
{
    auto* host = reinterpret_cast<Host*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    switch (message)
    {
    case WM_NCCREATE:
        host = static_cast<Host*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(host));
        break;
    case WM_NCCALCSIZE:
        // The whole window is the client area; the frame stays for resizing and the shadow of DWM
        if (w) return 0;
        break;
    case WM_CLOSE:
        if (host) host->close = true;
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        if (host && w != SIZE_MINIMIZED) { host->width = LOWORD(l); host->height = HIWORD(l); }
        break;
    case WM_GETMINMAXINFO:
        if (host) { reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = host->minimum; return 0; }
        break;
    case WM_MOUSEACTIVATE:
        SetFocus(window);
        return MA_ACTIVATE;
    case WM_NCHITTEST:
        if (host)
        {
            POINT point{ static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l)) };
            ScreenToClient(window, &point);
            RECT rect;
            GetClientRect(window, &rect);
            const int b = host->border;
            const bool left = point.x < b, right = point.x >= rect.right - b, top = point.y < b, bottom = point.y >= rect.bottom - b;
            if (top && left) return HTTOPLEFT;
            if (top && right) return HTTOPRIGHT;
            if (bottom && left) return HTBOTTOMLEFT;
            if (bottom && right) return HTBOTTOMRIGHT;
            if (left) return HTLEFT;
            if (right) return HTRIGHT;
            if (top) return HTTOP;
            if (bottom) return HTBOTTOM;
            if (point.y < host->captionHeight && point.x < rect.right - host->closeWidth) return HTCAPTION;
            return HTCLIENT;
        }
        break;
    }
    if (host && host->context)
    {
        ImGuiContext* saved = ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(host->context);
        if (message == WM_LBUTTONDOWN || message == WM_LBUTTONUP || message == WM_LBUTTONDBLCLK)
            ImGui::GetIO().AddMousePosEvent(float(static_cast<short>(LOWORD(l))), float(static_cast<short>(HIWORD(l))));
        const LRESULT handled = ImGui_ImplWin32_WndProcHandler(window, message, w, l);
        ImGui::SetCurrentContext(saved);
        if (handled) return handled;
    }
    return DefWindowProcW(window, message, w, l);
}

HWND OwnWindow(HWND owner)
{
    if (owner && IsWindow(owner)) return owner;
    HWND active = GetActiveWindow();
    if (!active) active = GetForegroundWindow();
    DWORD process = 0;
    if (active) GetWindowThreadProcessId(active, &process);
    return process == GetCurrentProcessId() ? active : nullptr;
}
}

int SDKFiles::Show(const Options& options, wchar_t* output, size_t capacity)
{
    if (!output || capacity < 2) return 0;
    output[0] = output[1] = 0;
    ImGuiContext* saved = ImGui::GetCurrentContext();
    ImGuiStyle style;
    float fontSize = 16.f;
    if (saved) { style = ImGui::GetStyle(); fontSize = (std::max)(13.f, ImGui::GetFontSize()); }
    else ImGui::StyleColorsDark(&style);
    const float scale = fontSize / 16.f;
    const HWND owner = OwnWindow(options.owner);

#ifndef XR_IMGUI_STANDALONE
    SDKLoading::Suspend(true);
    struct Resume { ~Resume() { SDKLoading::Suspend(false); } } resume;
#endif

    Host host;
    ImGuiContext* own = ImGui::CreateContext();
    ImGui::SetCurrentContext(own);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    SDKLocalization::Initialize(io);
    // The SDK font from the asset library, Cyrillic and whatever the localization needs
    wchar_t modulePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, modulePath, MAX_PATH);
    if (wchar_t* separator = wcsrchr(modulePath, L'\\')) *(separator + 1) = 0;
    HMODULE assets = LoadLibraryExW((std::wstring(modulePath) + L"LauncherAssets.dll").c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
    ImFontGlyphRangesBuilder glyphs;
    glyphs.AddRanges(io.Fonts->GetGlyphRangesDefault());
    glyphs.AddRanges(io.Fonts->GetGlyphRangesCyrillic());
    if (const ImWchar* localized = SDKLocalization::GlyphRanges()) glyphs.AddRanges(localized);
    ImVector<ImWchar> ranges;
    glyphs.BuildRanges(&ranges);
    const auto addFont = [&](int resource, const char* name)
    {
        HRSRC found = assets ? FindResourceW(assets, MAKEINTRESOURCEW(resource), MAKEINTRESOURCEW(10)) : nullptr;
        HGLOBAL data = found ? LoadResource(assets, found) : nullptr;
        if (!data) return (ImFont*)nullptr;
        ImFontConfig config;
        config.FontDataOwnedByAtlas = false;
        config.OversampleH = 2;
        strncpy_s(config.Name, name, _TRUNCATE);
        return io.Fonts->AddFontFromMemoryTTF(LockResource(data), int(SizeofResource(assets, found)), fontSize, &config, ranges.Data);
    };
    ImFont* regular = addFont(IDR_LAUNCHER_FONT, "Roboto");
    if (!regular) regular = io.Fonts->AddFontDefault();
    SDKLocalization::AddFontFallbacks(regular, fontSize, ranges.Data);
    // Merged fallbacks belong to the regular face, the bold one goes after them
    addFont(IDR_FONT_BOLD, "Roboto Bold");

    // ---- the window: centred on the owner, inside the monitor
    MONITORINFO monitor{ sizeof(monitor) };
    GetMonitorInfoW(MonitorFromWindow(owner ? owner : GetDesktopWindow(), MONITOR_DEFAULTTONEAREST), &monitor);
    const RECT work = monitor.rcWork;
    const int width = (std::min)(int(1000.f * scale), int(work.right - work.left) - 40);
    const int height = (std::min)(int(660.f * scale), int(work.bottom - work.top) - 40);
    RECT area = work;
    if (owner && !IsIconic(owner) && IsWindowVisible(owner)) GetWindowRect(owner, &area);
    const int left = (std::max)(int(work.left), (std::min)(int(area.left + (area.right - area.left - width) / 2), int(work.right) - width));
    const int top = (std::max)(int(work.top), (std::min)(int(area.top + (area.bottom - area.top - height) / 2), int(work.bottom) - height));
    host.captionHeight = int(44.f * scale);
    host.closeWidth = int(56.f * scale);
    host.border = int(6.f * scale);
    host.minimum = { LONG(660.f * scale), LONG(420.f * scale) };
    host.width = UINT(width);
    host.height = UINT(height);

    WNDCLASSW cls{};
    cls.lpfnWndProc = HostProc;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&HostProc), &cls.hInstance);
    cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
    cls.lpszClassName = L"XRaySDKFileDialog";
    RegisterClassW(&cls);
    SDKFiles::Browser browser(options);
    const std::wstring caption = W(browser.Title());
    HWND window = CreateWindowExW(0, cls.lpszClassName, caption.c_str(), WS_POPUP | WS_THICKFRAME | WS_SYSMENU,
        left, top, width, height, owner, nullptr, cls.hInstance, &host);
    IDirect3D9* d3d = window ? Direct3DCreate9(D3D_SDK_VERSION) : nullptr;
    IDirect3DDevice9* device = nullptr;
    D3DPRESENT_PARAMETERS parameters{};
    parameters.Windowed = TRUE;
    parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    parameters.BackBufferFormat = D3DFMT_X8R8G8B8;
    parameters.BackBufferWidth = UINT(width);
    parameters.BackBufferHeight = UINT(height);
    parameters.hDeviceWindow = window;
    parameters.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
    if (!d3d || FAILED(d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
        D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &parameters, &device)))
    {
        if (d3d) d3d->Release();
        if (window) DestroyWindow(window);
        UnregisterClassW(cls.lpszClassName, cls.hInstance);
        ImGui::DestroyContext(own);
        ImGui::SetCurrentContext(saved);
        if (assets) FreeLibrary(assets);
        SDKDialogs::Show(owner, "Could not open the file dialog.", "X-Ray SDK", MB_ICONERROR);
        return 0;
    }
    // The shadow and, on Windows 11, the rounded corners come from DWM
    const MARGINS shadow = { 1, 1, 1, 1 };
    DwmExtendFrameIntoClientArea(window, &shadow);
    const int round = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(window, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &round, sizeof(round));
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));

    host.context = own;
    ImGuiStyle& look = ImGui::GetStyle();
    look = style;
    look.Alpha = 1.f;
    look.WindowMinSize = ImVec2(1.f, 1.f);
    look.WindowBorderSize = 0.f;
    look.LiquidGlass = 0.f; // there is nothing behind this window to see through
    ImGui_ImplWin32_Init(window);
    ImGui_ImplDX9_Init(device);
    const bool enabled = owner && IsWindowEnabled(owner);
    if (enabled) EnableWindow(owner, FALSE);

    int count = 0;
    bool first = true, quitting = false;
    const ULONGLONG opened = GetTickCount64();
    SDKFiles::Browser::Result state = SDKFiles::Browser::Pending;
    while (state == SDKFiles::Browser::Pending && !host.close)
    {
        MSG message;
        // Only this window: the suspended editor frame must not run again
        while (PeekMessageW(&message, window, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT) { PostQuitMessage(int(message.wParam)); quitting = true; break; }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (quitting) break;
        HRESULT status = device->TestCooperativeLevel();
        if (status == D3DERR_DEVICELOST) { Sleep(16); continue; }
        if (status == D3DERR_DEVICENOTRESET || (host.width && host.height &&
            (host.width != parameters.BackBufferWidth || host.height != parameters.BackBufferHeight)))
        {
            ImGui_ImplDX9_InvalidateDeviceObjects();
            if (host.width && host.height) { parameters.BackBufferWidth = host.width; parameters.BackBufferHeight = host.height; }
            if (FAILED(device->Reset(&parameters))) { Sleep(16); continue; }
            ImGui_ImplDX9_CreateDeviceObjects();
        }
        ImGui_ImplDX9_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        const ImGuiStyle& current = ImGui::GetStyle();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.f * scale, 0.f));
        ImGui::Begin("##SDKFileDialog", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
        ImGui::PopStyleVar(2);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        // ---- caption: an icon in the accent, the title, the close button
        const float captionHeight = float(host.captionHeight);
        const ImVec4 accent = current.Colors[ImGuiCol_CheckMark];
        const ImVec2 size = io.DisplaySize;
        draw->AddRectFilled(ImVec2(0, 0), ImVec2(size.x, 2.f * scale), ImGui::GetColorU32(ModernUI::Alpha(accent, .9f)));
        const float badge = 26.f * scale;
        const ImVec2 badgeMin(14.f * scale, (captionHeight - badge) * .5f + 1.f * scale);
        draw->AddRectFilled(badgeMin, ImVec2(badgeMin.x + badge, badgeMin.y + badge), ImGui::GetColorU32(ModernUI::Alpha(accent, .16f)), 7.f * scale);
        const float iconSize = 15.f * scale;
        ModernUI::DrawPath(ModernUI::IconPath(browser.Icon()), ImVec2(badgeMin.x + (badge - iconSize) * .5f, badgeMin.y + (badge - iconSize) * .5f), iconSize,
            ImGui::GetColorU32(accent), draw);
        draw->AddText(ImVec2(badgeMin.x + badge + 10.f * scale, floorf((captionHeight - ImGui::GetFontSize()) * .5f) + 1.f * scale),
            ImGui::GetColorU32(ImGuiCol_Text), ModernUI::DisplayText(browser.Title()));
        ImGui::SetCursorScreenPos(ImVec2(size.x - host.closeWidth + (host.closeWidth - 30.f * scale) * .5f, (captionHeight - 30.f * scale) * .5f));
        if (ModernUI::IconButton("##close", "Close", 30.f * scale, nullptr)) host.close = true;
        ImGui::SetCursorScreenPos(ImVec2(14.f * scale, captionHeight + 4.f * scale));
        ImGui::BeginChild("##browser", ImVec2(size.x - 28.f * scale, size.y - captionHeight - 18.f * scale), false,
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground);
        state = browser.Draw();
        ImGui::EndChild();
        draw->AddRect(ImVec2(0, 0), size, ImGui::GetColorU32(ModernUI::Alpha(current.Colors[ImGuiCol_Text], .10f)));
        ImGui::End();
        ImGui::Render();
        // The content appears softly over the background
        const float appear = current.MotionSpeed > 0.f ? (std::min)(1.f, float(GetTickCount64() - opened) / 160.f) : 1.f;
        if (appear < 1.f)
        {
            ImDrawData* data = ImGui::GetDrawData();
            const float eased = ModernUI::EaseOut(appear);
            for (int n = 0; n < data->CmdListsCount; ++n)
                for (ImDrawVert& vertex : data->CmdLists[n]->VtxBuffer)
                {
                    const ImU32 alpha = (vertex.col & IM_COL32_A_MASK) >> IM_COL32_A_SHIFT;
                    vertex.col = (vertex.col & ~IM_COL32_A_MASK) | (ImU32(alpha * eased) << IM_COL32_A_SHIFT);
                }
        }
        const ImVec4 bg = current.Colors[ImGuiCol_WindowBg];
        device->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_RGBA(int(bg.x * 255.f), int(bg.y * 255.f), int(bg.z * 255.f), 255), 1.f, 0);
        if (SUCCEEDED(device->BeginScene()))
        {
            ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
            device->EndScene();
        }
        device->Present(nullptr, nullptr, nullptr, nullptr);
        if (first)
        {
            ShowWindow(window, SW_SHOW);
            SetForegroundWindow(window);
            SetFocus(window);
            first = false;
        }
    }
    if (state == SDKFiles::Browser::Accepted)
    {
        size_t used = 0;
        for (int i = 0; i < browser.Count(); ++i)
        {
            const size_t length = wcslen(browser.Path(i));
            if (used + length + 2 > capacity) break;
            memcpy(output + used, browser.Path(i), length * sizeof(wchar_t));
            used += length;
            output[used++] = 0;
            ++count;
        }
        output[used] = 0;
    }
    ImGui_ImplDX9_Shutdown();
    ImGui_ImplWin32_Shutdown();
    host.context = nullptr;
    ImGui::DestroyContext(own);
    ImGui::SetCurrentContext(saved);
    device->Release();
    d3d->Release();
    if (enabled) EnableWindow(owner, TRUE);
    DestroyWindow(window);
    UnregisterClassW(cls.lpszClassName, cls.hInstance);
    if (assets) FreeLibrary(assets);
    if (enabled) SetForegroundWindow(owner);
    return count;
}
