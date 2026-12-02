#include "stdafx.h"
#include "../XrECore/Editor/EditorChooseEvents.h"
#include "UISceneTabBar.h"
#include "UIWorkspace.h"
#include "UIStatusBar.h"
#include "UICommandPalette.h"
#include "UIWelcome.h"
#include "UIMarkerInfo.h"

UIMainForm* MainForm = nullptr;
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

    if (dynamic_cast<CLevelPreferences*>(EPrefs)->OpenObjectList)
        UIObjectList::Show();

    if (!dynamic_cast<CLevelPreferences*>(EPrefs)->OpenProperties)
        m_Properties->Close();
}

UIMainForm::~UIMainForm()
{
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
    if (LUI->IsInGame())
    {
        XrUIManager::SetStatusBarVisible(false);
        LUI->DrawInGame();
        return;
    }
    UIWorkspace::ApplyLayout();
    // The drawers before any panel: a panel submitted before its drawer is undocked by ImGui
    UIDrawers::Draw();
    m_MainMenu->Draw(); 

    m_TopBar->Draw();
    if (LUI->IsInGame()) return;

    // The scene first: everything else floats over it
    if (!DrawOGSRPreviewViewport())
    {
        float left, right, bottom;
        UIDrawers::GetCovered(left, right, bottom);
        m_Render->SetSafeInsets(left, 0.f, right, bottom);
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
