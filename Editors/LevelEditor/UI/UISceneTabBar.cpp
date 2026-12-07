#include "stdafx.h"
#include "UISceneTabBar.h"
#include "../Kernel/UI_LevelMain.h"

xr_vector<SceneTab> UISceneTabBar::s_tabs;
int UISceneTabBar::s_activeIdx = -1;
unsigned UISceneTabBar::s_nextTabId = 1;
extern bool IsTransformInProgress();

namespace
{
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
    return Scene && !Scene->locked() && !LUI->IsInGame() &&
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
    RememberActive();
    g_scene_physics.DestroyAll();
    g_scene_physics.UpdateLevelCollision();
    LTools->DetachScene();
    Scene = xr_new<EScene>();
    Scene->OnCreate();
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
        for (int i = 0; i < (int)s_tabs.size(); ++i)
            if (s_tabs[i].id == previous) { SwitchToTab(i); break; }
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
    const int previous = s_activeIdx;
    for (int i = 0; i < (int)s_tabs.size(); ++i)
    {
        SwitchToTab(i);
        LTools->CommitSceneProperties();
        const bool unsaved = Scene->IsUnsaved();
        s_tabs[i].isModified = unsaved;
        if (!Scene->IfModified()) { SwitchToTab(previous); return false; }
        // Discard is provisional until the entire exit check succeeds. Saving
        // clears the tab marker through OnSceneSaved; discard leaves it set.
        if (unsaved && s_tabs[i].isModified)
            Scene->m_RTFlags.set(EScene::flRT_Unsaved, TRUE);
    }
    SwitchToTab(previous);
    return true;
}

void UISceneTabBar::Shutdown()
{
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
}

bool UISceneTabBar::Draw()
{
    if (s_activeIdx < 0) OnSceneLoaded(LTools->m_LastFileName.c_str(), nullptr);
    s_tabs[s_activeIdx].isModified = Scene->IsUnsaved();
    const xr_string title = XrUIManager::ConvertCP1251ToUTF8(s_tabs[s_activeIdx].displayName.c_str());
    xr_string label;
    label.sprintf("%s%s (%u)", title.c_str(), Scene->IsUnsaved() ? " *" : "", (unsigned)s_tabs.size());
    int activate = -1, close = -1;
    bool create = false;
    ImGui::BeginDisabled(!CanSwitch());
    ImGui::SetNextItemWidth(220.f * XrUIManager::GetUIScale());
    if (ImGui::BeginCombo("##levels", label.c_str()))
    {
        for (int i = 0; i < (int)s_tabs.size(); ++i)
        {
            const SceneTab& tab = s_tabs[i];
            const xr_string name = XrUIManager::ConvertCP1251ToUTF8(tab.displayName.c_str());
            ImGui::PushID((int)tab.id);
            if (ImGui::Selectable((name + (tab.isModified ? " *" : "")).c_str(), i == s_activeIdx, ImGuiSelectableFlags_AllowItemOverlap, ImVec2(ImGui::GetContentRegionAvail().x - 32.f, 0))) activate = i;
            if (ImGui::IsItemHovered() && !tab.filePath.empty())
                ImGui::SetTooltip("%s", XrUIManager::ConvertCP1251ToUTF8(tab.filePath.c_str()).c_str());
            ImGui::SameLine();
            if (ImGui::SmallButton("x")) close = i;
            ImGui::PopID();
        }
        ImGui::Separator();
        create = ImGui::Selectable("+ New level");
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    if (close >= 0) return CloseTab(close);
    if (activate >= 0) { SwitchToTab(activate); return true; }
    return create && NewScene();
}
