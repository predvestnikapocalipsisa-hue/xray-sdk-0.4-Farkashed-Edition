#include "stdafx.h"
#include "../XrECore/Editor/EditorChooseEvents.h"
#include "UISceneTabBar.h"
#include "UIWorkspace.h"
#include "UIStatusBar.h"
#include "UICommandPalette.h"
#include "UIWelcome.h"
#include "UIMarkerInfo.h"
#include "UISceneFileDialog.h"
#include "../UIContentBrowser.h"
#include <vector>
#include "../../XrSE_Factory/xrSE_Factory_import_export.h"

UIMainForm* MainForm = nullptr;

namespace GamedataHotReload
{
namespace { bool enabled = true, requested = false; xr_string status = "Watching gamedata for changes."; }
bool Enabled() { return enabled; }
void SetEnabled(bool value) { enabled = value; if (value) requested = true; }
void Request() { requested = true; }
LPCSTR Status() { return status.c_str(); }
}

namespace
{
// Notifications are drained every frame, including while a build/preview is active.
// The batch runs on the UI thread after a quiet period and outside scene mutations.
class AssetHotReload
{
    struct Watch { HANDLE handle; unsigned category; xr_string alias; };
    std::vector<Watch> watches;
    unsigned pending = 0, runtimePending = 0;
    ULONGLONG lastChange = 0, lastAttempt = 0;
    enum : unsigned { Textures = 1, Objects = 2, Sounds = 4, Configs = 8, Scripts = 16 };

    void Add(const char* alias, unsigned category)
    {
        const auto* path = FS.get_path(alias);
        if (!path || !path->m_Path[0]) return;
        HANDLE handle = FindFirstChangeNotificationA(path->m_Path, TRUE,
            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
            FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE);
        if (handle != INVALID_HANDLE_VALUE) watches.push_back({handle, category, alias});
        else Msg("! [Hot Reload] Cannot watch %s (Windows error %lu)", path->m_Path, GetLastError());
    }

    void Report(LPCSTR message)
    {
        if (GamedataHotReload::status != message)
        {
            GamedataHotReload::status = message;
            Msg("[Hot Reload] %s", message);
        }
    }

public:
    AssetHotReload()
    {
        Add(_textures_, Textures);
        Add(_game_textures_, Textures);
        Add(_objects_, Objects);
        Add(_sounds_, Sounds);
        Add(_game_sounds_, Sounds);
        Add("$game_config$", Configs);
        Add("$game_scripts$", Scripts);
    }
    ~AssetHotReload()
    {
        for (const Watch& watch : watches) FindCloseChangeNotification(watch.handle);
    }
    void Poll(bool canReload)
    {
        for (const Watch& watch : watches)
            if (WaitForSingleObject(watch.handle, 0) == WAIT_OBJECT_0)
            {
                if (GamedataHotReload::Enabled()) pending |= watch.category;
                lastChange = GetTickCount64();
                if (auto* path = FS.get_path(watch.alias.c_str())) path->rescan_path_cb();
                if (!FindNextChangeNotification(watch.handle))
                    Msg("! [Hot Reload] Failed to rearm watch %s", watch.alias.c_str());
            }
        if (!canReload) return;
        const bool manual = GamedataHotReload::requested;
        if (manual)
        {
            pending |= Textures | Objects | Sounds | Configs | Scripts;
            GamedataHotReload::requested = false;
            lastChange = 0;
        }
        if (!manual && !GamedataHotReload::Enabled() && !runtimePending) return;
        if (GetTickCount64() - lastChange < 750) return;
        const unsigned changed = pending;
        pending = 0;
        if (changed & Configs) runtimePending |= XrSE_Factory::Settings | XrSE_Factory::Profiles | XrSE_Factory::Scripts;
        if (changed & Scripts) runtimePending |= XrSE_Factory::Scripts;
        if (runtimePending && (changed || manual || GetTickCount64() - lastAttempt >= 1000))
        {
            lastAttempt = GetTickCount64();
            const unsigned applied = XrSE_Factory::ReloadGamedata(runtimePending);
            runtimePending &= ~applied;
            if (!XrSE_Factory::GamedataReloadDeferred()) runtimePending = 0; // Failed input retries on the next edit/request.
            if (applied & XrSE_Factory::Settings)
            {
                if (auto* spawn = dynamic_cast<ESceneSpawnTool*>(Scene->GetOTool(OBJCLASS_SPAWNPOINT))) spawn->ReloadSettings();
                ExecCommand(COMMAND_UPDATE_PROPERTIES);
            }
            Report(XrSE_Factory::GamedataReloadStatus());
        }
        if (changed & Textures)
        {
            ExecCommand(COMMAND_RELOAD_TEXTURES);
            if (MainForm && MainForm->GetMainMenu() && MainForm->GetMainMenu()->GetContentBrowser())
                MainForm->GetMainMenu()->GetContentBrowser()->Refresh();
        }
        if (changed & Objects)
        {
            if (MainForm && MainForm->GetMainMenu() && MainForm->GetMainMenu()->GetContentBrowser())
                MainForm->GetMainMenu()->GetContentBrowser()->RefreshObjects();
            else ExecCommand(COMMAND_RELOAD_OBJECTS);
        }
        if ((changed & Sounds) && SndLib) SndLib->RefreshSounds(false);
    }
};

// The Level Editor as the host workspace: its frame is drawn by UIMainForm itself
class CLevelWorkspace : public CWorkspace
{
public:
    LPCSTR Name() const override { return "level"; }
    LPCSTR Title() const override { return "Level"; }
    LPCSTR Icon() const override { return "Scene"; }
    bool Create() override { return true; }
    void Destroy() override {}
    void DrawMenu() override {}
    void DrawToolbar() override {}
    void DrawPanels() override {}
    const char *const *Panels(int side) const override
    {
        static const char *left[] = {"Tools###LeftBar", "Object List", nullptr};
        static const char *right[] = {"Inspector###Properties", "Level###Level", nullptr};
        static const char *bottom[] = {"Content Browser", "Log", nullptr};
        return side == 0 ? left : side == 1 ? right : bottom;
    }
};
CLevelWorkspace levelWorkspace;
}
void PollOGSRPreview();
bool DrawOGSRPreviewViewport();
void RegisterSDKScriptScene();

UIMainForm::UIMainForm()
{
    RegisterSDKScriptScene();
    EnableReceiveCommands();
    if (!ExecCommand(COMMAND_INITIALIZE, (u32)0, (u32)0))
    {
        FlushLog();
        exit(-1);
    }
    ExecCommand(COMMAND_UPDATE_GRID);
    ExecCommand(COMMAND_RENDER_FOCUS);
    FillChooseEvents();

    m_TopBar = xr_new<UITopBarForm>();
    m_Render = xr_new<UIRenderForm>();
    m_MainMenu = xr_new<UIMainMenuForm>();
    m_LeftBar = xr_new<UILeftBarForm>();
    m_Properties = xr_new<UILPropertiesFrom>();
    m_StatusBar = xr_new<UIStatusBar>();
    m_Welcome = xr_new<UIWelcome>();
    m_MarkerInfo = xr_new<UIMarkerInfo>();

    m_Render->SetContextMenuEvent(TOnRenderContextMenu(this, &UIMainForm::DrawContextMenu));
    // The scene is the main window: it takes the whole workspace, the panels are drawers over it
    m_Render->SetFillWorkspace(true);
    XrUIManager::SetDockSpaceEnabled(false);
    // One window: panels stay in the editor window and never become windows of their own
    ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_ViewportsEnable;

    // Level is the first workspace, the other editors come from their modules
    Workspaces::Register(&levelWorkspace);
    Workspaces::LoadModules();
    Workspaces::ActivateFromCommandLine();
    XrUIManager::TitleWidgets = Workspaces::DrawTabs;

    if (dynamic_cast<CLevelPreferences*>(EPrefs)->OpenObjectList)
        UIObjectList::Show();

    if (!dynamic_cast<CLevelPreferences*>(EPrefs)->OpenProperties)
        m_Properties->Close();
}

UIMainForm::~UIMainForm()
{
    UISceneFileDialog::Shutdown();
    // Other workspaces go first, then the host is active again
    XrUIManager::TitleWidgets = nullptr;
    Workspaces::DestroyAll();
    LUI->StopInGame();
    dynamic_cast<CLevelPreferences*>(EPrefs)->OpenProperties = !m_Properties->IsClosed();
    dynamic_cast<CLevelPreferences*>(EPrefs)->OpenObjectList = UIObjectList::IsOpen();

    ClearChooseEvents();
    xr_delete(m_MarkerInfo);
    xr_delete(m_Welcome);
    xr_delete(m_StatusBar);
    xr_delete(m_Properties);
    xr_delete(m_LeftBar);
    xr_delete(m_MainMenu);
    xr_delete(m_Render);
    xr_delete(m_TopBar);

    ExecCommand(COMMAND_DESTROY, (u32)0, (u32)0);
}

void UIMainForm::Draw()
{
    static AssetHotReload hotReload;
    hotReload.Poll(Workspaces::HostActive() && !LUI->IsInGame() && Scene && !Scene->locked() &&
        !ImGui::IsAnyItemActive() && ImGui::GetCurrentContext()->OpenPopupStack.Size == 0);
    UISceneFileDialog::Update();
    // A tab clicked during the last frame: the switch happens between frames
    Workspaces::Update();
    if (!Workspaces::HostActive())
    {
        DrawWorkspace();
        UISceneFileDialog::Draw();
        return;
    }
    if (LUI->IsInGame())
    {
        XrUIManager::SetStatusBarVisible(false);
        LUI->DrawInGame();
        UISceneFileDialog::Draw();
        return;
    }
    UISceneTabBar::Update();
    UIWorkspace::ApplyLayout();
    // The drawers before any panel: a panel submitted before its drawer is undocked by ImGui
    UIDrawers::Draw();
    m_MainMenu->Draw(); 

    m_TopBar->Draw();
    if (LUI->IsInGame()) return;

    float tabsHeight = 0.f;
    if (ImGuiWindow* area = ImGui::FindWindowByName("Master DockSpace"))
    {
        float left, right, bottom;
        UIDrawers::GetInsets(left, right, bottom);
        tabsHeight = UISceneTabBar::Draw(ImVec2(area->Pos.x + left, area->Pos.y),
            ImVec2(area->Pos.x + area->Size.x - right, area->Pos.y + area->Size.y - bottom));
    }
    // The scene first: everything else floats over it
    if (!DrawOGSRPreviewViewport())
    {
        float left, right, bottom;
        UIDrawers::GetCovered(left, right, bottom);
        m_Render->SetSafeInsets(left, tabsHeight, right, bottom);
        m_Render->Draw();
        m_MarkerInfo->Draw();
        m_Welcome->Draw();
    }
    m_LeftBar->Draw();
    m_Properties->Draw();
    m_StatusBar->Draw();
    UIDrawers::DrawTabs();
    UICommandPalette::Draw();

    // Ctrl+Shift+F12: ImGui metrics, they show which window takes the mouse
    static bool metrics = false;
    const ImGuiIO &io = ImGui::GetIO();
    if (io.KeyCtrl && io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_F12, false))
        metrics = !metrics;
    if (metrics)
        ImGui::ShowMetricsWindow(&metrics);
    UISceneFileDialog::Draw();
}

// Another editor is active: the host gives it the menus, the toolbar and the drawers, and keeps the scene view
void UIMainForm::DrawWorkspace()
{
    CWorkspace *workspace = Workspaces::Active();
    UIDrawers::Draw();
    workspace->DrawMenu();
    // One toolbar for the SDK: the editor adds its buttons to it
    m_TopBar->Draw();
    float left, right, bottom;
    UIDrawers::GetCovered(left, right, bottom);
    if (workspace->HasViewport())
    {
        m_Render->SetSafeInsets(left, 0.f, right, bottom);
        m_Render->Draw();
    }
    else if (ImGuiWindow *area = ImGui::FindWindowByName("Master DockSpace"))
    {
        // The place of the viewport, without what the drawers and their tabs cover
        UIDrawers::GetInsets(left, right, bottom);
        const ImVec2 min(area->Pos.x + left, area->Pos.y), max(area->Pos.x + area->Size.x - right, area->Pos.y + area->Size.y - bottom);
        workspace->DrawCentral(min, max);
    }
    workspace->DrawPanels();
    workspace->DrawOverlays();
    UIDrawers::DrawTabs();
    UICommandPalette::Draw();
}

bool UIMainForm::Frame()
{
    PollOGSRPreview();
    if (UI)
        return UI->Idle();
    return false;
}

void UIMainForm::DrawContextMenu()
{
    // The menu of the scene belongs to the Level
    if (!Workspaces::HostActive())
        return;
    if (ImGui::BeginMenu("Edit"))
    {
        if (ImGui::MenuItem("Copy"))    ExecCommand(COMMAND_COPY);
        if (ImGui::MenuItem("Paste"))   ExecCommand(COMMAND_PASTE);
        ImGui::Separator();
        if (ImGui::MenuItem("Cut"))     ExecCommand(COMMAND_CUT);
        ImGui::Separator();
        if (ImGui::MenuItem("Delete"))  ExecCommand(COMMAND_DELETE_SELECTION);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Visiblity"))
    {
        if (ImGui::MenuItem("Hide Selected"))   ExecCommand(COMMAND_HIDE_SEL, FALSE);
        if (ImGui::MenuItem("Hide Unselected")) ExecCommand(COMMAND_HIDE_UNSEL);
        if (ImGui::MenuItem("Hide All"))        ExecCommand(COMMAND_HIDE_ALL, FALSE);
        ImGui::Separator();
        if (ImGui::MenuItem("Unhide All"))      ExecCommand(COMMAND_HIDE_ALL, TRUE);
        ImGui::EndMenu();
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Properties"))
        ExecCommand(COMMAND_SHOW_PROPERTIES);
}
