#include "stdafx.h"
#pragma hdrstop

#include "EditorFileDialog.h"
#include "../../XrEUI/SDKMessageBox.h"
#include <commdlg.h>
#include <type_traits>

namespace
{
struct PlaceStore
{
    xr_vector<std::wstring> names, paths;
    xr_vector<SDKFiles::Place> places;
};

PlaceStore& Store()
{
    static PlaceStore store;
    return store;
}

// The paths go through the engine as ANSI text: a name it cannot represent would open another file
bool ToEngine(const std::wstring& wide, xr_string& path)
{
    const std::string narrow = SDKFiles::Narrow(wide);
    if (narrow.empty())
    {
        SDKDialogs::Show(nullptr, "The path contains characters the editor cannot use. Rename the file or the folder with Latin letters and try again.",
            "X-Ray SDK", MB_ICONWARNING);
        return false;
    }
    path = narrow.c_str();
    return true;
}

bool Hook(bool save, bool multiple, LPCSTR initialDir, LPCSTR caption, LPCSTR patterns, int filterIndex, LPSTR buffer, int bufferSize)
{
    // The same filters as the Windows dialog had: all extensions of the path, each one of them, everything
    xr_vector<std::wstring> names, lists;
    if (patterns && patterns[0])
    {
        const std::wstring info = SDKFiles::Widen(caption && caption[0] ? caption : "Files");
        const std::wstring all = SDKFiles::Widen(patterns);
        names.push_back(info + L" (" + all + L")");
        lists.push_back(all);
        const int count = _GetItemCount(patterns, ';');
        if (count > 1)
            for (int i = 0; i < count; ++i)
            {
                string256 item;
                _GetItem(patterns, i, item, ';');
                const std::wstring one = SDKFiles::Widen(item);
                names.push_back(info + L" (" + one + L")");
                lists.push_back(one);
            }
    }
    names.push_back(L"All files (*.*)");
    lists.push_back(L"*.*");
    xr_vector<SDKFiles::Filter> filters;
    for (size_t i = 0; i < names.size(); ++i) filters.push_back({ names[i].c_str(), lists[i].c_str() });

    SDKFiles::Options options;
    options.flags = (save ? SDKFiles::Save : 0u) | (multiple ? SDKFiles::Multiple : 0u);
    const std::wstring folder = SDKFiles::Widen(initialDir), name = SDKFiles::Widen(buffer);
    options.folder = folder.c_str();
    if (!name.empty()) options.fileName = name.c_str();
    options.filters = filters.data();
    options.filterCount = int(filters.size());
    // -1 is the filter of all the extensions, 0..n each of them
    const int single = int(filters.size()) - 2; // the last one is "All files"
    options.filterIndex = filterIndex >= 0 && single > 0 ? (std::min)(filterIndex + 1, single) : 0;

    xr_vector<xr_string> paths;
    if (!EditorFiles::Pick(options, paths)) return false;
    xr_string joined;
    for (const xr_string& path : paths)
    {
        if (!joined.empty()) joined += ",";
        joined += path;
    }
    if (int(joined.size()) >= bufferSize)
    {
        SDKDialogs::Show(nullptr, "Too many files selected.", "X-Ray SDK", MB_ICONWARNING);
        return false;
    }
    xr_strcpy(buffer, bufferSize, joined.c_str());
    return true;
}
}

void EditorFiles::Install() { EFS_Utils::SetFileDialogHook(Hook); }
void EditorFiles::Uninstall() { EFS_Utils::SetFileDialogHook(nullptr); }

const SDKFiles::Place* EditorFiles::Places(int& count)
{
    struct Known { LPCSTR alias; const wchar_t* name; const char* icon; };
    static const Known known[] = {
        { "$game_data$", L"Gamedata", "Folder" },
        { "$maps$", L"Levels", "Scene" },
        { "$objects$", L"Objects", "cls_object" },
        { "$groups$", L"Groups", "cls_group" },
        { "$textures$", L"Textures", "Image" },
        { "$sounds$", L"Sounds", "Sound" },
        { "$import$", L"Import", "Download" },
    };
    PlaceStore& store = Store();
    store.names.clear();
    store.paths.clear();
    store.places.clear();
    store.names.reserve(_countof(known));
    store.paths.reserve(_countof(known));
    for (const Known& item : known)
    {
        if (!FS.path_exist(item.alias)) continue;
        const std::wstring path = SDKFiles::Widen(FS.get_path(item.alias)->m_Path);
        if (path.empty()) continue;
        bool duplicate = false;
        for (const std::wstring& other : store.paths) duplicate |= _wcsicmp(other.c_str(), path.c_str()) == 0;
        if (duplicate) continue;
        store.names.push_back(item.name);
        store.paths.push_back(path);
    }
    for (size_t i = 0; i < store.paths.size(); ++i)
    {
        const char* icon = "Folder";
        for (const Known& item : known) if (store.names[i] == item.name) icon = item.icon;
        store.places.push_back({ store.names[i].c_str(), store.paths[i].c_str(), icon });
    }
    count = int(store.places.size());
    return store.places.data();
}

bool EditorFiles::Pick(SDKFiles::Options options, xr_vector<xr_string>& paths)
{
    paths.clear();
    if (!options.placeCount) options.places = Places(options.placeCount);
    if (!options.owner) options.owner = GetActiveWindow();
    for (const std::wstring& wide : SDKFiles::Pick(options))
    {
        xr_string path;
        if (!ToEngine(wide, path)) { paths.clear(); return false; }
        paths.push_back(path);
    }
    return !paths.empty();
}

bool EditorFiles::PickOne(const SDKFiles::Options& options, xr_string& path)
{
    xr_vector<xr_string> paths;
    if (!Pick(options, paths)) return false;
    path = paths.front();
    return true;
}

std::wstring EditorFiles::PickFolder(const wchar_t* title, const wchar_t* start, HWND owner)
{
    SDKFiles::Options options;
    options.owner = owner ? owner : GetActiveWindow();
    options.flags = SDKFiles::Folder;
    options.title = title;
    options.folder = start;
    options.places = Places(options.placeCount);
    const std::vector<std::wstring> paths = SDKFiles::Pick(options);
    return paths.empty() ? std::wstring() : paths.front();
}

namespace
{
std::wstring Wide(const char* text) { return SDKFiles::Widen(text); }
std::wstring Wide(const wchar_t* text) { return text ? text : L""; }

template<class Char> size_t Length(const Char* text)
{
    size_t size = 0;
    while (text[size]) ++size;
    return size;
}

// Writes the paths the way the Windows dialog does: one full path, or the folder followed by the names
template<class Char> bool Answer(Char* buffer, DWORD capacity, const xr_vector<std::basic_string<Char>>& paths,
    WORD& fileOffset, WORD& extensionOffset, bool explorerList)
{
    std::basic_string<Char> text;
    if (paths.size() == 1 || !explorerList) text = paths.front();
    else
    {
        const size_t slash = paths.front().find_last_of(Char('\\'));
        text = paths.front().substr(0, slash);
        for (const auto& path : paths)
        {
            text.push_back(0);
            text += path.substr(path.find_last_of(Char('\\')) + 1);
        }
    }
    text.push_back(0);
    if (text.size() + 1 > capacity) return false;
    memcpy(buffer, text.data(), text.size() * sizeof(Char));
    buffer[text.size()] = 0;
    if (paths.size() == 1)
    {
        const auto& path = paths.front();
        const size_t slash = path.find_last_of(Char('\\'));
        const size_t dot = path.find_last_of(Char('.'));
        fileOffset = WORD(slash == std::basic_string<Char>::npos ? 0 : slash + 1);
        extensionOffset = WORD(dot == std::basic_string<Char>::npos || dot < fileOffset ? path.size() : dot + 1);
    }
    else
    {
        fileOffset = WORD(text.find(Char(0)) + 1);
        extensionOffset = 0;
    }
    return true;
}

template<class Ofn> bool OpenWith(Ofn& ofn, bool save)
{
    using Char = std::remove_const_t<std::remove_pointer_t<decltype(ofn.lpstrFile)>>;
    xr_vector<std::wstring> names, patterns;
    if (ofn.lpstrFilter)
        for (auto p = ofn.lpstrFilter; *p;)
        {
            const std::wstring name = Wide(p);
            p += Length(p) + 1;
            if (!*p) break;
            names.push_back(name);
            patterns.push_back(Wide(p));
            p += Length(p) + 1;
        }
    xr_vector<SDKFiles::Filter> filters;
    for (size_t i = 0; i < names.size(); ++i) filters.push_back({ names[i].c_str(), patterns[i].c_str() });

    const std::wstring title = Wide(ofn.lpstrTitle), folder = Wide(ofn.lpstrInitialDir);
    const std::wstring name = ofn.lpstrFile && ofn.lpstrFile[0] ? Wide(ofn.lpstrFile) : std::wstring();
    SDKFiles::Options options;
    options.owner = ofn.hwndOwner;
    options.title = title.empty() ? nullptr : title.c_str();
    options.flags = (save ? SDKFiles::Save : 0u) |
        (!save && (ofn.Flags & OFN_ALLOWMULTISELECT) ? SDKFiles::Multiple : 0u) |
        (save && !(ofn.Flags & OFN_OVERWRITEPROMPT) ? SDKFiles::NoOverwritePrompt : 0u);
    options.folder = folder.empty() ? nullptr : folder.c_str();
    options.fileName = name.empty() ? nullptr : name.c_str();
    options.filters = filters.data();
    options.filterCount = int(filters.size());
    options.filterIndex = ofn.nFilterIndex > 0 ? int(ofn.nFilterIndex) - 1 : 0;
    if (!options.owner) options.owner = GetActiveWindow();
    options.places = EditorFiles::Places(options.placeCount);

    const std::vector<std::wstring> chosen = SDKFiles::Pick(options);
    if (chosen.empty()) return false;
    xr_vector<std::basic_string<Char>> paths;
    for (const std::wstring& wide : chosen)
    {
        if constexpr (sizeof(Char) == sizeof(wchar_t)) paths.push_back(wide);
        else
        {
            xr_string path;
            if (!ToEngine(wide, path)) return false;
            paths.emplace_back(path.c_str());
        }
    }
    if (!Answer(ofn.lpstrFile, ofn.nMaxFile, paths, ofn.nFileOffset, ofn.nFileExtension, (ofn.Flags & OFN_ALLOWMULTISELECT) != 0))
    {
        SDKDialogs::Show(nullptr, "The path is too long.", "X-Ray SDK", MB_ICONWARNING);
        return false;
    }
    return true;
}
}

bool EditorFiles::Open(OPENFILENAMEA& ofn, bool save) { return OpenWith(ofn, save); }
bool EditorFiles::Open(OPENFILENAMEW& ofn, bool save) { return OpenWith(ofn, save); }
