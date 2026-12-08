#define _ENFORCE_MATCHING_ALLOCATORS 0
#include "stdafx.h"
#include "UISceneFileDialog.h"
#include "../../XrEUI/ModernUI.h"
#include <shlobj.h>
#include <filesystem>
#include <array>
#include <vector>
#include <algorithm>
#include <string>
#include <memory>

#pragma comment(lib, "shell32.lib")

namespace UISceneFileDialog
{
namespace
{
namespace fs = std::filesystem;

void BeginGlassChild(const char* id, ImVec2 size, float strength)
{
    const ImVec4 background = ImGui::GetStyleColorVec4(ImGuiCol_ChildBg);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(background.x, background.y, background.z,
        ImGui::GetStyle().LiquidGlass > 0.f ? 0.f : background.w));
    ImGui::BeginChild(id, size, true);
    ImGui::PopStyleColor();
    if (ImGui::GetStyle().LiquidGlass <= 0.f) return;
    const ImGuiViewport* viewport = ImGui::GetWindowViewport();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ModernUI::GlassCapture(draw);
    const ImVec2 pos = ImGui::GetWindowPos(), sizeActual = ImGui::GetWindowSize();
    ModernUI::GlassSurface(draw, pos, ImVec2(pos.x + sizeActual.x, pos.y + sizeActual.y),
        ImGui::GetStyle().ChildRounding, ImDrawFlags_RoundCornersAll, ImGui::GetColorU32(background),
        strength, viewport->Pos, viewport->Size);
}

template<size_t N> void Set(std::array<char, N>& buffer, const std::string& value)
{
    const size_t size = (std::min)(value.size(), N - 1);
    memcpy(buffer.data(), value.data(), size);
    buffer[size] = 0;
}

bool Same(const fs::path& a, const fs::path& b)
{
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}

std::string EditorPath(const fs::path& path, bool utf8Path = false)
{
	if (utf8Path) return path.u8string();
    const bool utf8 = GetACP() == CP_UTF8;
    BOOL substituted = FALSE;
    const auto wide = path.wstring();
    const DWORD flags = utf8 ? 0 : WC_NO_BEST_FIT_CHARS;
    const int size = WideCharToMultiByte(CP_ACP, flags, wide.c_str(), -1, nullptr, 0,
        nullptr, utf8 ? nullptr : &substituted);
    if (size <= 1 || size >= sizeof(string_path) || substituted) return {};
    std::string result(size, '\0');
    WideCharToMultiByte(CP_ACP, flags, wide.c_str(), -1, &result[0], size,
        nullptr, utf8 ? nullptr : &substituted);
    if (substituted) return {};
    result.pop_back();
    return result;
}

fs::path KnownFolder(REFKNOWNFOLDERID id)
{
    PWSTR value = nullptr;
    if (FAILED(SHGetKnownFolderPath(id, 0, nullptr, &value))) return {};
    fs::path result(value);
    CoTaskMemFree(value);
    return result;
}

std::string Lowercase(std::string value)
{
    for (char& ch : value) if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
    return value;
}

bool ValidName(const std::string& name)
{
    if (name.empty() || name.size() > 4096 || name.front() == '/' || name.back() == '/') return false;
    for (unsigned char ch : name)
        if (ch < 32 || ch == 127 || ch == '\\' || ch == ':' || ch == '*' || ch == '?' ||
            ch == '"' || ch == '<' || ch == '>' || ch == '|') return false;
    // Validate UTF-8 rather than letting Windows normalize malformed paths.
    for (std::size_t i = 0; i < name.size();)
    {
        const auto ch = static_cast<unsigned char>(name[i++]);
        if (ch < 128) continue;
        unsigned more = ch >= 0xc2 && ch <= 0xdf ? 1 : ch >= 0xe0 && ch <= 0xef ? 2 :
            ch >= 0xf0 && ch <= 0xf4 ? 3 : 99;
        if (more == 99 || more > name.size() - i) return false;
        const auto first = static_cast<unsigned char>(name[i]);
        if ((ch == 0xe0 && first < 0xa0) || (ch == 0xed && first >= 0xa0) ||
            (ch == 0xf0 && first < 0x90) || (ch == 0xf4 && first >= 0x90)) return false;
        while (more--) if ((static_cast<unsigned char>(name[i++]) & 0xc0) != 0x80) return false;
    }
    std::size_t begin = 0;
    while (begin < name.size())
    {
        const auto slash = name.find('/', begin);
        const auto segment = name.substr(begin, slash == std::string::npos ? slash : slash - begin);
        if (segment.empty() || segment.back() == '.' || segment.back() == ' ') return false;
        const auto stem = Lowercase(segment.substr(0, segment.find('.')));
        if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul" || stem == "conin$" ||
            stem == "conout$" || (stem.size() == 4 && (stem.substr(0, 3) == "com" || stem.substr(0, 3) == "lpt") &&
                stem[3] >= '0' && stem[3] <= '9')) return false;
        if (slash == std::string::npos) break;
        begin = slash + 1;
    }
    return true;
}

struct Item
{
    fs::path path;
    std::string name, modified;
    bool directory = false;
    ULONGLONG time = 0, size = 0;
};

struct Dialog
{
    fs::path directory, selected, pending, result, maps, desktop, documents;
    std::vector<fs::path> history;
    size_t historyIndex = 0;
    std::vector<Item> items;
    std::array<char, 8192> address = {}, filename = {};
    std::array<char, 1024> folderName = {};
    std::string error, folderError;
    int sortColumn = 0;
    bool ascending = true, focusFilename = true, focusFolder = false;
    bool saving;
	std::string filterExtension;
	bool utf8Paths = false;
	std::string DefaultExtension() const
	{
		return filterExtension.substr(0, filterExtension.find(';'));
	}
	bool MatchesExtension(const fs::path& path) const
	{
		if (filterExtension == "*") return true;
		const std::string extension = path.extension().u8string();
		size_t start = 0;
		while (start < filterExtension.size())
		{
			const size_t end = filterExtension.find(';', start);
			if (_stricmp(extension.c_str(), filterExtension.substr(start, end - start).c_str()) == 0) return true;
			if (end == std::string::npos) break;
			start = end + 1;
		}
		return false;
	}

    Dialog(bool save, const xr_string& initial, const char* directoryAlias = _maps_, const char* extension = "", bool utf8 = false)
        : saving(save), filterExtension(extension ? extension : ""), utf8Paths(utf8)
    {
        if (!directoryAlias || !directoryAlias[0]) directoryAlias = _game_data_;
        maps = fs::absolute(directoryAlias[0] == '$' ? fs::path(FS.get_path(directoryAlias)->m_Path) : fs::u8path(directoryAlias)).lexically_normal();
        desktop = KnownFolder(FOLDERID_Desktop);
        documents = KnownFolder(FOLDERID_Documents);
        fs::path input = initial.empty() ? maps / (saving ? "untitled" + (filterExtension.empty() ? std::string(".level") : DefaultExtension()) : "") :
            (utf8Paths ? fs::u8path(initial.c_str()) : fs::path(initial.c_str()));
        if (input.is_relative()) input = maps / input;
        auto name = input.filename();
        if (saving && !filterExtension.empty() && filterExtension != "*")
        {
            if (!MatchesExtension(name)) name.replace_extension(fs::u8path(DefaultExtension()));
        }
        else if (saving && filterExtension.empty()) name.replace_extension(L".level");
        Set(filename, name.u8string());
        std::error_code ec;
        auto parent = initial.empty() ? maps : input.parent_path();
        if (!fs::is_directory(parent, ec)) parent = maps;
        Navigate(parent);
    }

    void Sort()
    {
        std::sort(items.begin(), items.end(), [&](const Item& a, const Item& b) {
            if (a.directory != b.directory) return a.directory;
            int comparison = 0;
            if (sortColumn == 1 && a.time != b.time) comparison = a.time < b.time ? -1 : 1;
            else if (sortColumn == 3 && a.size != b.size) comparison = a.size < b.size ? -1 : 1;
            if (!comparison) comparison = CompareStringOrdinal(a.path.filename().c_str(), -1,
                b.path.filename().c_str(), -1, TRUE) - CSTR_EQUAL;
            return ascending ? comparison < 0 : comparison > 0;
        });
    }

    void Refresh()
    {
        try
        {
        items.clear();
        selected.clear();
        if (directory.empty())
        {
            wchar_t drives[512] = {};
            GetLogicalDriveStringsW(511, drives);
            for (const wchar_t* drive = drives; *drive; drive += wcslen(drive) + 1)
            {
                Item item;
                item.path = drive;
                item.name = item.path.u8string();
                item.directory = true;
                items.push_back(std::move(item));
            }
        }
        else
        {
            std::error_code ec;
            fs::directory_iterator it(directory, ec), end;
            if (ec) { error = "Could not read the folder. Check the path and permissions."; return; }
            while (it != end)
            {
                const auto& entry = *it;
                WIN32_FILE_ATTRIBUTE_DATA attributes = {};
                if (GetFileAttributesExW(entry.path().c_str(), GetFileExInfoStandard, &attributes) &&
                    !(attributes.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)))
                {
                    Item item;
                    item.path = entry.path();
                    item.directory = (attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                    const bool level = _wcsicmp(item.path.extension().c_str(), L".level") == 0;
                    const bool matches = filterExtension.empty() ? level : MatchesExtension(item.path);
                    if (item.directory || matches)
                    {
                        item.name = item.path.filename().u8string();
                        item.time = (ULONGLONG(attributes.ftLastWriteTime.dwHighDateTime) << 32) | attributes.ftLastWriteTime.dwLowDateTime;
                        item.size = (ULONGLONG(attributes.nFileSizeHigh) << 32) | attributes.nFileSizeLow;
                        FILETIME local;
                        SYSTEMTIME time;
                        if (FileTimeToLocalFileTime(&attributes.ftLastWriteTime, &local) && FileTimeToSystemTime(&local, &time))
                        {
                            char text[32];
                            sprintf_s(text, "%02u.%02u.%04u  %02u:%02u", time.wDay, time.wMonth, time.wYear, time.wHour, time.wMinute);
                            item.modified = text;
                        }
                        items.push_back(std::move(item));
                    }
                }
                it.increment(ec);
                if (ec) { error = "Could not read the folder contents."; break; }
            }
        }
        Sort();
        }
        catch (const std::exception&) { items.clear(); error = "Could not read the folder contents."; }
    }

    void Navigate(const fs::path& target, bool record = true)
    {
        try
        {
        std::error_code ec;
        if (!target.empty() && !fs::is_directory(target, ec))
        {
            error = "The folder is unavailable or does not exist.";
            return;
        }
        directory = target.empty() ? target : fs::absolute(target).lexically_normal();
        error.clear();
        Set(address, directory.u8string());
        if (record)
        {
            if (!history.empty()) history.resize(historyIndex + 1);
            history.push_back(directory);
            historyIndex = history.size() - 1;
        }
        Refresh();
        }
        catch (const std::exception&) { error = "Could not open the selected folder."; }
    }

    void Accept()
    {
        try
        {
        error.clear();
        std::string name(filename.data());
        if (name.size() >= 2 && name.front() == '"' && name.back() == '"') name = name.substr(1, name.size() - 2);
        if (name.empty()) { error = "Enter a file name."; return; }
        fs::path path = fs::u8path(name);
        if (path.is_relative())
        {
            if (directory.empty()) { error = "Select a folder to save the file in."; return; }
            path = directory / path;
        }
        path = fs::absolute(path).lexically_normal();
        std::error_code ec;
        if (fs::is_directory(path, ec)) { Navigate(path); return; }
        if (!path.has_extension())
        {
            if (filterExtension != "*")
                path.replace_extension(filterExtension.empty() ? fs::path(L".level") : fs::u8path(DefaultExtension()));
        }
        if (!filterExtension.empty() ? !MatchesExtension(path) :
            (_wcsicmp(path.extension().c_str(), L".level") != 0))
        {
            error = filterExtension.empty() ? "Choose the .level format." : "Choose a file of the selected type.";
            return;
        }
        if (filterExtension.empty() && !ValidName(path.filename().u8string())) { error = "Invalid file name."; return; }
        if (!fs::is_directory(path.parent_path(), ec)) { error = "The selected folder does not exist."; return; }
        if (EditorPath(path, utf8Paths).empty()) { error = "The path is too long or contains characters unsupported by the editor."; return; }
        if (!saving)
        {
            if (!fs::is_regular_file(path, ec)) { error = "The selected file does not exist or is unavailable."; return; }
            result = path;
        }
        else if (fs::exists(path, ec))
        {
            if (!fs::is_regular_file(path, ec)) { error = "The selected path is not a file."; return; }
            pending = path;
            ImGui::OpenPopup("Replace file?###SceneSaveReplace");
        }
        else result = path;
        }
        catch (const std::exception&) { error = "Invalid save path."; }
    }

    void Shortcut(const char* id, const char* icon, const char* text, const fs::path& path, float scale)
    {
        if (path.empty() && strcmp(id, "computer") != 0) return;
        ImGui::PushID(id);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const bool active = Same(directory, path);
        if (ImGui::Selectable("##place", active, 0, ImVec2(0, 34.f * scale))) Navigate(path);
        ModernUI::DrawPath(ModernUI::IconPath(icon), ImVec2(origin.x + 10.f * scale, origin.y + 8.f * scale),
            18.f * scale, ImGui::GetColorU32(active ? ImGuiCol_CheckMark : ImGuiCol_TextDisabled));
        ImGui::GetWindowDrawList()->AddText(ImVec2(origin.x + 38.f * scale, origin.y + 9.f * scale),
            ImGui::GetColorU32(ImGuiCol_Text), text);
        ImGui::PopID();
    }

    int Draw(float scale)
    {
        bool accept = false;
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float button = 30.f * scale;
        ImGui::BeginDisabled(historyIndex == 0);
        if (ModernUI::IconButton("back", "ArrowLeft", button, "Back")) { --historyIndex; Navigate(history[historyIndex], false); }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(historyIndex + 1 >= history.size());
        if (ModernUI::IconButton("forward", "ArrowRight", button, "Forward")) { ++historyIndex; Navigate(history[historyIndex], false); }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(directory.empty());
        if (ModernUI::IconButton("parent", "ArrowUp", button, "Up one level"))
            Navigate(directory.parent_path() == directory ? fs::path() : directory.parent_path());
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - button - spacing);
        if (ImGui::InputTextWithHint("##address", "This PC", address.data(), address.size(), ImGuiInputTextFlags_EnterReturnsTrue))
        {
            auto path = fs::u8path(address.data());
            if (path.is_relative() && !directory.empty()) path = directory / path;
            Navigate(path);
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(directory.empty());
        if (ModernUI::IconButton("new_folder", "Folder", button, "New folder"))
        {
            folderName[0] = 0;
            folderError.clear();
            focusFolder = true;
            ImGui::OpenPopup("New folder###SceneSaveFolder");
        }
        ImGui::EndDisabled();
        ImGui::Spacing();

        const float footer = 142.f * scale;
        const float body = (std::max)(90.f * scale, ImGui::GetContentRegionAvail().y - footer);
        BeginGlassChild("##places", ImVec2(170.f * scale, body), ImGui::GetStyle().LiquidGlass * .35f);
        ImGui::TextDisabled("Quick access");
        ImGui::Spacing();
        Shortcut("desktop", "Render", "Desktop", desktop, scale);
        Shortcut("documents", "Log", "Documents", documents, scale);
        const auto mapsName = maps.filename().u8string();
        Shortcut("maps", "Folder", mapsName.empty() ? "Locations" : mapsName.c_str(), maps, scale);
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        Shortcut("computer", "Window", "This PC", fs::path(), scale);
        ImGui::EndChild();
        ImGui::SameLine();
        BeginGlassChild("##files", ImVec2(0, body), ImGui::GetStyle().LiquidGlass * .35f);
        fs::path nextDirectory;
        bool navigate = false;
        if (ImGui::BeginTable("##entries", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
            ImGuiTableFlags_Resizable | ImGuiTableFlags_Sortable | ImGuiTableFlags_BordersInnerH))
        {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_DefaultSort | ImGuiTableColumnFlags_WidthStretch, 1.f, 0);
            ImGui::TableSetupColumn("Date modified", ImGuiTableColumnFlags_WidthFixed, 150.f * scale, 1);
            ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_NoSort | ImGuiTableColumnFlags_WidthFixed, 70.f * scale, 2);
            ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 75.f * scale, 3);
            ImGui::TableHeadersRow();
            if (auto* sort = ImGui::TableGetSortSpecs())
                if (sort->SpecsDirty && sort->SpecsCount)
                {
                    sortColumn = sort->Specs[0].ColumnUserID;
                    ascending = sort->Specs[0].SortDirection != ImGuiSortDirection_Descending;
                    Sort();
                    sort->SpecsDirty = false;
                }
            ImGuiListClipper clipper;
            clipper.Begin(int(items.size()));
            while (clipper.Step()) for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                const auto& item = items[i];
                ImGui::PushID(i);
                ImGui::TableNextRow(0, 30.f * scale);
                ImGui::TableSetColumnIndex(0);
                const auto origin = ImGui::GetCursorScreenPos();
                if (ImGui::Selectable("##entry", Same(selected, item.path),
                    ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0, 27.f * scale)))
                {
                    selected = item.path;
                    if (!item.directory) Set(filename, item.name);
                    if (ImGui::IsMouseDoubleClicked(0))
                    {
                        if (item.directory) { nextDirectory = item.path; navigate = true; }
                        else accept = true;
                    }
                }
                ModernUI::DrawPath(ModernUI::IconPath(item.directory ? "Folder" : "Scene"),
                    ImVec2(origin.x + 4.f * scale, origin.y + 4.f * scale), 18.f * scale,
                    ImGui::GetColorU32(item.directory ? ImGuiCol_CheckMark : ImGuiCol_TextDisabled));
                ImGui::SetCursorScreenPos(ImVec2(origin.x + 30.f * scale, origin.y + 5.f * scale));
                ImGui::TextUnformatted(item.name.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::TextDisabled("%s", item.modified.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::TextDisabled("%s", item.directory ? "Folder" : item.path.extension().u8string().c_str());
                ImGui::TableSetColumnIndex(3);
                if (!item.directory) ImGui::TextDisabled("%.0f %s", double((item.size + 1023) / 1024), "KB");
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (items.empty())
            ImGui::GetWindowDrawList()->AddText(ImVec2(ImGui::GetWindowPos().x + 14.f * scale,
                ImGui::GetWindowPos().y + 52.f * scale), ImGui::GetColorU32(ImGuiCol_TextDisabled),
                "No matching files in this folder.");
        ImGui::EndChild();
        if (navigate) Navigate(nextDirectory);
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) { error.clear(); Refresh(); }
        ImGui::Spacing();

        const float label = 112.f * scale, actions = 220.f * scale;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("File name:");
        ImGui::SameLine(label);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - actions - spacing);
        if (focusFilename) { ImGui::SetKeyboardFocusHere(); focusFilename = false; }
        if (ImGui::InputText("##filename", filename.data(), filename.size(), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) accept = true;
        ImGui::SameLine();
        if (ImGui::Button(saving ? "Save" : "Open", ImVec2(104.f * scale, 0))) accept = true;
        ImGui::SameLine();
        const bool cancel = ImGui::Button("Cancel", ImVec2(104.f * scale, 0));

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("File type:");
        ImGui::SameLine(label);
        ImGui::TextUnformatted(filterExtension.empty() ? "X-Ray level (*.level)" : filterExtension.c_str());
        if (!error.empty()) { ImGui::PushTextWrapPos(); ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark), "%s", error.c_str()); ImGui::PopTextWrapPos(); }
        if (accept) Accept();

        if (ImGui::BeginPopupModal("Replace file?###SceneSaveReplace", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextUnformatted("The file already exists. Replace it?");
            ImGui::TextDisabled("%s", pending.filename().u8string().c_str());
            ImGui::Spacing();
            if (ImGui::Button("Replace", ImVec2(120.f * scale, 0))) { result = pending; ImGui::CloseCurrentPopup(); }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(120.f * scale, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        if (ImGui::BeginPopupModal("New folder###SceneSaveFolder", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            if (focusFolder) { ImGui::SetKeyboardFocusHere(); focusFolder = false; }
            ImGui::SetNextItemWidth(320.f * scale);
            bool create = ImGui::InputText("##foldername", folderName.data(), folderName.size(), ImGuiInputTextFlags_EnterReturnsTrue);
            if (!folderError.empty()) ImGui::TextUnformatted(folderError.c_str());
            if (ImGui::Button("Create", ImVec2(120.f * scale, 0))) create = true;
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(120.f * scale, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
            if (create)
            {
                const std::string name(folderName.data());
                if (!ValidName(name) || name.find('/') != std::string::npos) folderError = "Invalid folder name.";
                else
                {
                    std::error_code ec;
                    if (fs::create_directory(directory / fs::u8path(name), ec)) { Refresh(); ImGui::CloseCurrentPopup(); }
                    else folderError = "Could not create the folder. Check the name and permissions.";
                }
            }
            ImGui::EndPopup();
        }
        return cancel ? IDCANCEL : result.empty() ? 0 : IDOK;
    }

};

std::unique_ptr<Dialog> active;
std::function<void(bool)> continuation;
std::function<void(const std::string&)> fileComplete;
EScene* ownerScene = nullptr;
bool requestPopup = false, finished = false, accepted = false, childWasOpen = false;
}

void Open(bool save, const xr_string& path)
{
    if (active) return;
    try
    {
        active = std::make_unique<Dialog>(save, path);
        ownerScene = Scene;
        requestPopup = true;
        finished = accepted = false;
        childWasOpen = false;
        continuation = {};
        fileComplete = {};
    }
    catch (const std::exception&) { ELog.DlgMsg(mtError, "Cannot open the scene file dialog."); }
}

bool IsOpen() { return active != nullptr; }

void OnComplete(std::function<void(bool)> action) { if (active) continuation = std::move(action); }

void Draw()
{
    if (!active)
    {
        Workspaces::FileDialogRequest request;
        if (Workspaces::TakeFileDialog(request))
        {
            try
            {
                active = std::make_unique<Dialog>(request.save, xr_string(request.initial.c_str()),
                    request.directoryAlias.c_str(), request.extension.c_str(), request.utf8Paths);
                fileComplete = std::move(request.complete);
                ownerScene = nullptr;
                requestPopup = true;
                finished = accepted = childWasOpen = false;
            }
            catch (const std::exception&) { Workspaces::FinishFileDialog(); request.complete({}); }
        }
    }
    if (!active || finished) return;
    const char* title = active->saving ? "Save###SceneFileDialog" : "Open###SceneFileDialog";
    if (requestPopup)
    {
        ImGui::OpenPopup(title);
        requestPopup = false;
    }
    const auto* viewport = ImGui::GetMainViewport();
    const float scale = XrUIManager::GetUIScale();
    const ImVec2 available(viewport->WorkSize.x - 32.f * scale, viewport->WorkSize.y - 32.f * scale);
    ImGui::SetNextWindowSizeConstraints(ImVec2((std::min)(620.f * scale, available.x),
        (std::min)(400.f * scale, available.y)), available);
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(.5f, .5f));
    ImGui::SetNextWindowSize(ImVec2((std::min)(940.f * scale, available.x),
        (std::min)(620.f * scale, available.y)), ImGuiCond_Appearing);
    bool open = true;
    ImVec4 titleBackground = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
    if (ImGui::GetStyle().LiquidGlass > 0.f) titleBackground.w = 0.f;
    ImGui::PushStyleColor(ImGuiCol_TitleBg, titleBackground);
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, titleBackground);
    ImGui::PushStyleColor(ImGuiCol_TitleBgCollapsed, titleBackground);
    if (ImGui::BeginPopupModal(title, &open, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
    {
        const bool hadPopup = childWasOpen || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
        const int answer = active->Draw(scale);
        const bool nestedPopup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
        childWasOpen = nestedPopup;
        const bool escape = !hadPopup && !nestedPopup && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
            ImGui::IsKeyPressed(ImGuiKey_Escape, false);
        if (answer || !open || escape)
        {
            accepted = answer == IDOK;
            finished = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    else if (!open) finished = true;
    ImGui::PopStyleColor(3);
}

void Update()
{
    if (!active || !finished) return;
    const bool save = active->saving;
    const std::string path = accepted ? EditorPath(active->result, active->utf8Paths) : std::string();
    const bool sameScene = ownerScene == Scene;
    auto complete = std::move(continuation);
    auto selectedFile = std::move(fileComplete);
    Shutdown();
    if (selectedFile) { Workspaces::FinishFileDialog(); selectedFile(path); return; }
    bool success = false;
    if (sameScene && !path.empty())
        success = u32(ExecCommand(save ? COMMAND_SAVE : COMMAND_LOAD, xr_string(path.c_str()), 0)) != 0;
    if (complete) complete(success);
}

void Shutdown()
{
    if (fileComplete) Workspaces::FinishFileDialog();
    active.reset();
    continuation = {};
    fileComplete = {};
    ownerScene = nullptr;
    requestPopup = finished = accepted = childWasOpen = false;
}
}
