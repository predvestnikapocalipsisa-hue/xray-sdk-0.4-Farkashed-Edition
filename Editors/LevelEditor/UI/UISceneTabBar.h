#pragma once
#include "../../XrECore/Editor/UI_Camera.h"

class EScene;

// Each open level owns a live scene, including its tools and undo history.
struct SceneTab
{
    xr_string displayName, filePath, selectionName;
    EScene* scene = nullptr;
    CUI_Camera camera;
    ObjClassID target = OBJCLASS_SCENEOBJECT;
    int subTarget = estDefault;
    bool isModified = false;
    unsigned id = 0;
};

class UISceneTabBar
{
public:
    static xr_vector<SceneTab> s_tabs;
    static int s_activeIdx;
    static void OnSceneLoaded(const char* path, const char* name);
    static void ReplaceActiveScene(const char* path, const char* name);
    static void OnSceneSaved(const char* path);
    static void OnSceneModified(bool modified);
    static bool CanSwitch();
    static bool ActivateTab(int idx);
    static bool ActivatePath(const char* path);
    static bool NewScene();
    static bool CloseTab(int idx);
    static bool IfModified();
    static void Shutdown();
    // Apply tab actions between frames, before drawing any scene panels.
    static void Update();
    static void RequestClose(int idx);
    // Closes the tabs one by one between frames; a cancelled prompt stops the rest.
    static void RequestCloseMany(const xr_vector<unsigned>& ids);
    static void RequestNew();
    static float Draw(const ImVec2& min, const ImVec2& max);
    static xr_string NameFromPath(const char* path);
private:
    static unsigned s_nextTabId;
    static unsigned s_selectTabId;
    static unsigned s_activateTabId;
    static unsigned s_closeTabId;
    static void RememberActive();
    static void SwitchToTab(int idx);
    static void MoveTab(int from, int to);
};
