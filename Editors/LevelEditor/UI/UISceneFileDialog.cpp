#define _ENFORCE_MATCHING_ALLOCATORS 0
#include "stdafx.h"
#include "UISceneFileDialog.h"
#include "../../XrEUI/ModernUI.h"
#include "../../XrECore/Editor/EditorFileDialog.h"
#include <shlobj.h>
#include <filesystem>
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

struct Dialog
{
    bool saving = false, utf8Paths = false;
    fs::path result;
    std::unique_ptr<SDKFiles::Browser> browser;

    Dialog(bool save, const xr_string& initial, const char* directoryAlias = _maps_, const char* extension = "", bool utf8 = false)
        : saving(save), utf8Paths(utf8)
    {
        if (!directoryAlias || !directoryAlias[0]) directoryAlias = _game_data_;
        const fs::path folder = fs::absolute(directoryAlias[0] == '$' ? fs::path(FS.get_path(directoryAlias)->m_Path) :
            fs::u8path(directoryAlias)).lexically_normal();
        // "" is a level, "*" anything, ".ogf;.dm" those extensions
        const std::string filter = extension ? extension : "";
        std::wstring patterns = filter.empty() ? L"*.level" : filter == "*" ? L"*.*" : SDKFiles::Widen(filter.c_str(), CP_UTF8);
        std::wstring name = filter.empty() ? L"X-Ray level (*.level)" : filter == "*" ? L"All files" : L"Files (" + patterns + L")";
        const SDKFiles::Filter filters[] = { { name.c_str(), patterns.c_str() }, { L"All files", L"*.*" } };
        std::wstring file;
        if (!initial.empty())
        {
            fs::path input = utf8Paths ? fs::u8path(initial.c_str()) : fs::path(initial.c_str());
            if (input.is_relative()) input = folder / input;
            file = input.wstring();
        }
        const std::wstring start = folder.wstring();
        SDKFiles::Options options;
        options.flags = saving ? SDKFiles::Save : 0u;
        options.title = saving ? (filter.empty() ? L"Save level" : L"Save as") : (filter.empty() ? L"Open level" : L"Open");
        options.folder = start.c_str();
        if (!file.empty()) options.fileName = file.c_str();
        options.filters = filters;
        // A level is only a level; other requests may also look at everything
        options.filterCount = filter.empty() || filter == "*" ? 1 : 2;
        options.places = EditorFiles::Places(options.placeCount);
        browser = std::make_unique<SDKFiles::Browser>(options);
    }

    const char* Title() const { return browser->Title(); }

    int Draw()
    {
        switch (browser->Draw())
        {
        case SDKFiles::Browser::Cancelled: return IDCANCEL;
        case SDKFiles::Browser::Accepted:
            result = browser->Path(0);
            if (EditorPath(result, utf8Paths).empty())
            {
                ELog.DlgMsg(mtError, "The path is too long or contains characters unsupported by the editor.");
                return IDCANCEL;
            }
            return IDOK;
        default: return 0;
        }
    }
};

std::unique_ptr<Dialog> active;
std::function<void(bool)> continuation;
std::function<void(const std::string&)> fileComplete;
EScene* ownerScene = nullptr;
bool requestPopup = false, finished = false, accepted = false;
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
                finished = accepted = false;
            }
            catch (const std::exception&) { Workspaces::FinishFileDialog(); request.complete({}); }
        }
    }
    if (!active || finished) return;
    const std::string title = std::string(ModernUI::DisplayText(active->Title())) + "###SceneFileDialog";
    if (requestPopup)
    {
        ImGui::OpenPopup(title.c_str());
        requestPopup = false;
    }
    const auto* viewport = ImGui::GetMainViewport();
    const float scale = XrUIManager::GetUIScale();
    const ImVec2 available(viewport->WorkSize.x - 32.f * scale, viewport->WorkSize.y - 32.f * scale);
    ImGui::SetNextWindowSizeConstraints(ImVec2((std::min)(660.f * scale, available.x),
        (std::min)(420.f * scale, available.y)), available);
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(.5f, .5f));
    ImGui::SetNextWindowSize(ImVec2((std::min)(1000.f * scale, available.x),
        (std::min)(660.f * scale, available.y)), ImGuiCond_Appearing);
    bool open = true;
    // Resizing stays; the triangle in the corner is not drawn
    ImGui::PushStyleColor(ImGuiCol_ResizeGrip, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ResizeGripHovered, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ResizeGripActive, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.f * scale, 12.f * scale));
    if (ImGui::BeginPopupModal(title.c_str(), &open, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
    {
        ImGui::PopStyleVar();
        const int answer = active->Draw();
        if (answer || !open)
        {
            accepted = answer == IDOK;
            finished = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    else
    {
        ImGui::PopStyleVar();
        if (!open) finished = true;
    }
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
    requestPopup = finished = accepted = false;
}
}
