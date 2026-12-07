#include "stdafx.h"
#include "UISceneTabBar.h"
#include "../Kernel/UI_LevelMain.h"
#include "UISceneFileDialog.h"

xr_vector<SceneTab> UISceneTabBar::s_tabs;
int UISceneTabBar::s_activeIdx = -1;
unsigned UISceneTabBar::s_nextTabId = 1;
unsigned UISceneTabBar::s_selectTabId = 0;
unsigned UISceneTabBar::s_activateTabId = 0;
unsigned UISceneTabBar::s_closeTabId = 0;
extern bool IsTransformInProgress();

namespace
{
    bool exitReview = false;
    int exitCursor = 0, exitPrevious = -1;

    xr_string NormalizeScenePath(const char* path)
    {
        xr_string result = path ? path : "";
        for (char& ch : result)
        {
            if (ch == '/') ch = '\\';
            ch = (char)tolower((unsigned char)ch);
        }
        return result;
    }
}

xr_string UISceneTabBar::NameFromPath(const char* path)
{
    xr_string name = path ? path : "";
    const size_t slash = name.find_last_of("/\\");
    if (slash != xr_string::npos) name.erase(0, slash + 1);
    const size_t dot = name.rfind('.');
    if (dot != xr_string::npos) name.erase(dot);
    return name.empty() ? xr_string("Untitled") : name;
}

bool UISceneTabBar::CanSwitch()
{
    return Scene && !UISceneFileDialog::IsOpen() && !Scene->locked() && !LUI->IsInGame() &&
        LUI->GetEState() == esEditScene && !UI->IsMouseCaptured() &&
        !UI->IsMouseInUse() && !LTools->GizmoDragging() && !IsTransformInProgress();
}

void UISceneTabBar::RememberActive()
{
    LTools->CommitSceneProperties();
    if (s_activeIdx < 0) OnSceneLoaded(LTools->m_LastFileName.c_str(), nullptr);
    SceneTab& tab = s_tabs[s_activeIdx];
    tab.camera = EDevice.m_Camera;
    tab.filePath = LTools->m_LastFileName;
    tab.selectionName = LTools->m_LastSelectionName;
    tab.target = LTools->GetTarget();
    tab.subTarget = LTools->GetSubTarget();
    // The first target change may still be queued during initialization.
    if (tab.target >= OBJCLASS_COUNT)
    {
        tab.target = OBJCLASS_SCENEOBJECT;
        tab.subTarget = estDefault;
    }
    tab.isModified = Scene->IsUnsaved();
}

void UISceneTabBar::OnSceneLoaded(const char* path, const char* name)
{
    if (s_activeIdx < 0)
    {
        SceneTab tab;
        tab.id = s_nextTabId++;
        tab.scene = Scene;
        s_tabs.push_back(tab);
        s_activeIdx = (int)s_tabs.size() - 1;
    }
    ReplaceActiveScene(path, name);
    s_selectTabId = s_tabs[s_activeIdx].id;
}

void UISceneTabBar::ReplaceActiveScene(const char* path, const char* name)
{
    if (s_activeIdx < 0) { OnSceneLoaded(path, name); return; }
    SceneTab& tab = s_tabs[s_activeIdx];
    tab.filePath = path ? path : "";
    tab.displayName = name && name[0] ? xr_string(name) : NameFromPath(path);
    tab.isModified = Scene->IsUnsaved();
}

void UISceneTabBar::OnSceneSaved(const char* path)
{
    OnSceneLoaded(path, nullptr);
}

void UISceneTabBar::OnSceneModified(bool modified)
{
    if (s_activeIdx >= 0) s_tabs[s_activeIdx].isModified = modified;
}

void UISceneTabBar::SwitchToTab(int idx)
{
    if (idx < 0 || idx >= (int)s_tabs.size() || idx == s_activeIdx || !CanSwitch()) return;
    RememberActive();
    // Physics and inspector callbacks refer to the active scene globally.
    g_scene_physics.DestroyAll();
    g_scene_physics.UpdateLevelCollision();
    LTools->DetachScene();
    s_activeIdx = idx;
    SceneTab& tab = s_tabs[idx];
    s_selectTabId = tab.id;
    Scene = tab.scene;
    LTools->m_LastFileName = tab.filePath;
    LTools->m_LastSelectionName = tab.selectionName;
    EDevice.m_Camera = tab.camera;
    LTools->AttachScene(tab.target, tab.subTarget);
    Tools->ClearDebugDraw();
    LSndLib->RefreshEnvGeometry();
    ExecCommand(COMMAND_UPDATE_CAPTION);
    UI->RedrawScene();
}

bool UISceneTabBar::ActivateTab(int idx)
{
    if (!CanSwitch() || idx < 0 || idx >= (int)s_tabs.size()) return false;
    SwitchToTab(idx);
    return s_activeIdx == idx;
}

bool UISceneTabBar::ActivatePath(const char* path)
{
    const xr_string key = NormalizeScenePath(path);
    if (key.empty()) return false;
    for (int i = 0; i < (int)s_tabs.size(); ++i)
        if (NormalizeScenePath(s_tabs[i].filePath.c_str()) == key)
        {
            SwitchToTab(i);
            return true;
        }
    return false;
}

bool UISceneTabBar::NewScene()
{
    if (!CanSwitch()) return false;
    const bool initialScene = s_tabs.empty();
    if (!initialScene) RememberActive();
    g_scene_physics.DestroyAll();
    g_scene_physics.UpdateLevelCollision();
    LTools->DetachScene();
    // COMMAND_CLEAR also initializes the editor. Register that first scene
    // directly instead of retaining an extra scene with the Dummy target.
    if (!initialScene)
    {
        Scene = xr_new<EScene>();
        Scene->OnCreate();
    }
    Scene->Reset();
    LTools->m_LastFileName = "";
    LTools->m_LastSelectionName = "";
    EDevice.m_Camera.Reset();
    SceneTab tab;
    tab.id = s_nextTabId++;
    tab.scene = Scene;
    tab.displayName = "Untitled";
    s_tabs.push_back(tab);
    s_activeIdx = (int)s_tabs.size() - 1;
    s_selectTabId = tab.id;
    LTools->AttachScene(OBJCLASS_SCENEOBJECT, estDefault);
    Scene->UndoSave();
    Scene->m_RTFlags.zero();
    LSndLib->RefreshEnvGeometry();
    ExecCommand(COMMAND_UPDATE_CAPTION);
    return true;
}

bool UISceneTabBar::CloseTab(int idx)
{
    if (idx < 0 || idx >= (int)s_tabs.size() || !CanSwitch()) return false;
    const unsigned previous = s_activeIdx >= 0 ? s_tabs[s_activeIdx].id : 0;
    SwitchToTab(idx);
    LTools->CommitSceneProperties();
    if (!Scene->IfModified())
    {
        if (UISceneFileDialog::IsOpen())
        {
            const unsigned closing = s_tabs[idx].id;
            UISceneFileDialog::OnComplete([closing, previous](bool saved) {
                const unsigned target = saved ? closing : previous;
                for (int i = 0; i < (int)s_tabs.size(); ++i)
                    if (s_tabs[i].id == target)
                    {
                        if (saved) RequestClose(i);
                        else ActivateTab(i);
                        break;
                    }
            });
            return false;
        }
        for (int i = 0; i < (int)s_tabs.size(); ++i)
            if (s_tabs[i].id == previous) { SwitchToTab(i); break; }
        s_selectTabId = s_tabs[s_activeIdx].id;
        return false;
    }
    LTools->DetachScene();
    Scene->OnDestroy();
    xr_delete(Scene);
    s_tabs.erase(s_tabs.begin() + idx);
    s_activeIdx = -1;
    if (s_tabs.empty())
    {
        Scene = xr_new<EScene>();
        Scene->OnCreate();
        Scene->Reset();
        LTools->m_LastFileName = "";
        LTools->m_LastSelectionName = "";
        EDevice.m_Camera.Reset();
        LTools->AttachScene(OBJCLASS_SCENEOBJECT, estDefault);
        Scene->UndoSave();
        Scene->m_RTFlags.zero();
        OnSceneLoaded("", nullptr);
    }
    else
    {
        int next = _min(idx, (int)s_tabs.size() - 1);
        for (int i = 0; i < (int)s_tabs.size(); ++i)
            if (s_tabs[i].id == previous) next = i;
        // There is no outgoing scene after destruction.
        SceneTab& tab = s_tabs[next];
        s_activeIdx = next;
        Scene = tab.scene;
        LTools->m_LastFileName = tab.filePath;
        LTools->m_LastSelectionName = tab.selectionName;
        EDevice.m_Camera = tab.camera;
        LTools->AttachScene(tab.target, tab.subTarget);
    }
    s_selectTabId = s_tabs[s_activeIdx].id;
    g_scene_physics.UpdateLevelCollision();
    LSndLib->RefreshEnvGeometry();
    ExecCommand(COMMAND_UPDATE_CAPTION);
    UI->RedrawScene();
    return true;
}

bool UISceneTabBar::IfModified()
{
    if (s_tabs.empty()) return Scene->IfModified();
    if (!CanSwitch()) return false;
    if (!exitReview)
    {
        exitReview = true;
        exitCursor = 0;
        exitPrevious = s_activeIdx;
    }
    for (; exitCursor < (int)s_tabs.size(); ++exitCursor)
    {
        const int i = exitCursor;
        SwitchToTab(i);
        LTools->CommitSceneProperties();
        const bool unsaved = Scene->IsUnsaved();
        s_tabs[i].isModified = unsaved;
        if (!Scene->IfModified())
        {
            if (UISceneFileDialog::IsOpen())
            {
                UISceneFileDialog::OnComplete([](bool saved) {
                    if (saved)
                    {
                        ++exitCursor;
                        ExecCommand(COMMAND_QUIT);
                    }
                    else
                    {
                        exitReview = false;
                        ActivateTab(exitPrevious);
                    }
                });
            }
            else
            {
                exitReview = false;
                SwitchToTab(exitPrevious);
            }
            return false;
        }
        // Discard is provisional until the entire exit check succeeds. Saving
        // clears the tab marker through OnSceneSaved; discard leaves it set.
        if (unsaved && s_tabs[i].isModified)
            Scene->m_RTFlags.set(EScene::flRT_Unsaved, TRUE);
    }
    SwitchToTab(exitPrevious);
    exitReview = false;
    return true;
}

void UISceneTabBar::Shutdown()
{
    exitReview = false;
    // The tool's normal shutdown destroys the active scene afterwards.
    EScene* active = Scene;
    g_scene_physics.DestroyAll();
    for (SceneTab& tab : s_tabs)
        if (tab.scene != active)
        {
            Scene = tab.scene;
            Scene->OnDestroy();
            xr_delete(tab.scene);
        }
    Scene = active;
    s_tabs.clear();
    s_activeIdx = -1;
    s_selectTabId = s_activateTabId = s_closeTabId = 0;
}

void UISceneTabBar::RequestClose(int idx)
{
    if (idx >= 0 && idx < (int)s_tabs.size()) s_closeTabId = s_tabs[idx].id;
}

void UISceneTabBar::Update()
{
    if (!CanSwitch()) return;
    const unsigned close = s_closeTabId, activate = s_activateTabId;
    s_closeTabId = s_activateTabId = 0;
    for (int i = 0; i < (int)s_tabs.size(); ++i)
        if (close && s_tabs[i].id == close) { CloseTab(i); return; }
    for (int i = 0; i < (int)s_tabs.size(); ++i)
        if (activate && s_tabs[i].id == activate) { SwitchToTab(i); return; }
}

float UISceneTabBar::Draw(const ImVec2& min, const ImVec2& max)
{
    if (max.x - min.x < 50.f) return 0.f;
    if (s_activeIdx < 0) OnSceneLoaded(LTools->m_LastFileName.c_str(), nullptr);
    s_tabs[s_activeIdx].isModified = Scene->IsUnsaved();
    // Same central origin, tab padding and scrolling/reordering as the text
    // editors. Keep a separate window so the viewport stays behind the tabs.
    const float height = ImGui::GetFontSize() + 12.f + 4.f + ImGui::GetStyle().ItemSpacing.y;
    ImGui::SetNextWindowPos(min);
    ImGui::SetNextWindowSize(ImVec2(max.x - min.x, height));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.f * XrUIManager::GetUIScale());
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.086f, 0.09f, 0.106f, 1.f));
    ImGui::Begin("###LevelDocuments", nullptr, flags);
    ImGui::PopStyleVar(3);
    ImGui::SetCursorPos(ImVec2(6, 4));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 6));
    ImGui::BeginDisabled(!CanSwitch());
    if (ImGui::BeginTabBar("##levels", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll))
    {
        for (int i = 0; i < (int)s_tabs.size(); ++i)
        {
            const SceneTab& tab = s_tabs[i];
            const xr_string name = XrUIManager::ConvertCP1251ToUTF8(tab.displayName.c_str());
            xr_string label;
            label.sprintf("%s###level%u", name.c_str(), tab.id);
            bool open = true;
            ImGuiTabItemFlags tabFlags = tab.isModified ? ImGuiTabItemFlags_UnsavedDocument : 0;
            if (s_selectTabId == tab.id) tabFlags |= ImGuiTabItemFlags_SetSelected;
            const bool selected = ImGui::BeginTabItem(label.c_str(), &open, tabFlags);
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s", tab.filePath.empty() ? "Not saved yet" :
                    XrUIManager::ConvertCP1251ToUTF8(tab.filePath.c_str()).c_str());
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) RequestClose(i);
            }
            if (selected)
            {
                if (!s_selectTabId && i != s_activeIdx) s_activateTabId = tab.id;
                ImGui::EndTabItem();
            }
            if (!open) RequestClose(i);
        }
        ImGui::EndTabBar();
    }
    s_selectTabId = 0;
    ImGui::EndDisabled();
    ImGui::PopStyleVar();
    ImGui::End();
    ImGui::PopStyleColor();
    return height;
}
