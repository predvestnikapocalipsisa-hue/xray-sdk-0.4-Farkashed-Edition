#include "stdafx.h"
#include "../UI/UIGizmo.h"
#include "../UI/UISceneTabBar.h"

extern bool IsTransformInProgress();

#define DETACH_FRAME(a) \
    if (a)              \
    {                   \
        a = 0;          \
    }
#define ATTACH_FRAME(a, b) \
    if (a)                 \
    {                      \
        b = a;             \
    }

CLevelTool *LTools = (CLevelTool *)Tools;

TShiftState ssRBOnly;

CLevelTool::CLevelTool()
{
    fFogness = 0.9f;
    dwFogColor = 0xffffffff;
    m_Flags.zero();
    m_ToolForm = 0;
}

CLevelTool::~CLevelTool()
{
}

bool CLevelTool::OnCreate()
{
    inherited::OnCreate();
    target = OBJCLASS_DUMMY;
    sub_target = -1;
    pCurTool = 0;
    ssRBOnly = ssRight;
    m_Flags.set(flChangeAction, FALSE);
    m_Flags.set(flChangeTarget, FALSE);
    Scene->OnCreate();
    ExecCommand(COMMAND_CHANGE_TARGET, OBJCLASS_SCENEOBJECT);
    m_Props = xr_new<UIPropertiesForm>();
    m_Props->SetModifiedEvent(TOnCloseEvent(this, &CLevelTool::OnPropsModified));
    m_LevelProps = xr_new<UIPropertiesForm>();
    m_LevelProps->SetModifiedEvent(TOnCloseEvent(this, &CLevelTool::OnPropsModified));

    return true;
}

void CLevelTool::OnDestroy()
{
    DetachScene();
    inherited::OnDestroy();
    xr_delete(m_LevelProps);
    xr_delete(m_Props);
    /*TfrmObjectList::DestroyForm(pObjectListForm);
    TProperties::DestroyForm(m_Props);*/
    // scene destroing
    if (pCurTool)
        pCurTool->OnDeactivate();
    UISceneTabBar::Shutdown();
    Scene->OnDestroy();
}

void CLevelTool::OnDeviceDestroy()
{
    bool currentVisited = false;
    for (const SceneTab& tab : UISceneTabBar::s_tabs)
        if (tab.scene)
        {
            tab.scene->OnDeviceDestroy();
            currentVisited |= tab.scene == Scene;
        }
    if (Scene && !currentVisited) Scene->OnDeviceDestroy();
}

void CLevelTool::OnDeviceCreate()
{
    bool currentVisited = false;
    for (const SceneTab& tab : UISceneTabBar::s_tabs)
        if (tab.scene)
        {
            tab.scene->OnDeviceCreate();
            currentVisited |= tab.scene == Scene;
        }
    if (Scene && !currentVisited) Scene->OnDeviceCreate();
}

void CLevelTool::Reset()
{
    RealSetTarget(GetTarget(), estDefault, true);
}

bool CLevelTool::MouseStart(TShiftState Shift)
{
    inherited::MouseStart(Shift);
    if (pCurTool && pCurTool->pCurControl)
    {
        if ((pCurTool->pCurControl->Action() != etaSelect) &&
            (!pCurTool->IsEditable() || !pCurTool->AllowMouseStart() || (pCurTool->FClassID == OBJCLASS_DUMMY)))
            return false;

        return pCurTool->pCurControl->Start(Shift);
    }
    return false;
}

void CLevelTool::MouseMove(TShiftState Shift)
{
    inherited::MouseMove(Shift);
    if (pCurTool && pCurTool->pCurControl)
    {
        if (HiddenMode())
            ExecCommand(COMMAND_UPDATE_PROPERTIES);

        pCurTool->pCurControl->Move(Shift);
    }
}

bool CLevelTool::MouseEnd(TShiftState Shift)
{
    inherited::MouseEnd(Shift);
    if (pCurTool && pCurTool->pCurControl)
    {
        if (HiddenMode())
            ExecCommand(COMMAND_UPDATE_PROPERTIES);

        return pCurTool->pCurControl->End(Shift);
    }
    return false;
}

void CLevelTool::OnObjectsUpdate()
{
    UpdateProperties(false);
    if (pCurTool && pCurTool->pCurControl)
        return pCurTool->OnObjectsUpdate();
}

bool CLevelTool::HiddenMode()
{
    if (pCurTool && pCurTool->pCurControl)
        return pCurTool->pCurControl->HiddenMode();
    return false;
}

bool CLevelTool::KeyDown(WORD Key, TShiftState Shift)
{
    if (LUI->IsInGame()) return true;
    if (pCurTool && pCurTool->pCurControl)
        return pCurTool->pCurControl->KeyDown(Key, Shift);

    return false;
}

bool CLevelTool::KeyUp(WORD Key, TShiftState Shift)
{
    if (LUI->IsInGame()) return true;
    if (pCurTool && pCurTool->pCurControl)
        return pCurTool->pCurControl->KeyUp(Key, Shift);

    return false;
}

bool CLevelTool::KeyPress(WORD Key, TShiftState Shift)
{
    if (LUI->IsInGame()) return true;
    if (pCurTool && pCurTool->pCurControl)
        return pCurTool->pCurControl->KeyPress(Key, Shift);

    return false;
}

void CLevelTool::RealSetAction(ETAction act)
{
    // Commands of the old tools switch handles of the gizmo
    if (act >= etaMove && Gizmo.Active())
    {
        Gizmo.SetMode(act == etaMove ? CGizmo::gmMove : act == etaRotate ? CGizmo::gmRotate : CGizmo::gmScale);
        act = etaSelect;
    }
    inherited::SetAction(act);
    if (pCurTool)
        pCurTool->SetAction(act);

    ExecCommand(COMMAND_UPDATE_TOOLBAR);
    m_Flags.set(flChangeAction, FALSE);
}

void CLevelTool::SetAction(ETAction act)
{
    // ���� ���� ��������� - ������� action ����� ���� ��� ��� �����������
    if (UI->IsMouseCaptured() || UI->IsMouseInUse() || !false)
    {
        m_Flags.set(flChangeAction, TRUE);
        iNeedAction = act;
    }
    else
        RealSetAction(act);
}

void CLevelTool::RealSetTarget(ObjClassID tgt, int sub_tgt, bool bForced)
{
    if (bForced || (target != tgt) || (sub_target != sub_tgt))
    {
        target = tgt;
        sub_target = sub_tgt;
        if (pCurTool)
        {
            DETACH_FRAME(m_ToolForm);
            pCurTool->OnDeactivate();
        }
        pCurTool = Scene->GetTool(tgt);
        VERIFY(pCurTool);
        pCurTool->SetSubTarget(sub_target);

        pCurTool->OnActivate();

        pCurTool->SetAction(GetAction());

        if (pCurTool->IsEditable())
            ATTACH_FRAME(pCurTool->pForm, m_ToolForm);
    }

    UI->RedrawScene();
    ExecCommand(COMMAND_UPDATE_TOOLBAR);
    m_Flags.set(flChangeTarget, FALSE);
}

void CLevelTool::CommitSceneProperties()
{
    if (m_Props->IsModified() || m_LevelProps->IsModified()) Scene->UndoSave();
    m_Props->ResetModified();
    m_LevelProps->ResetModified();
}

void CLevelTool::DetachScene()
{
    CommitSceneProperties();
    m_Props->ClearProperties();
    m_LevelProps->ClearProperties();
    if (pCurTool) pCurTool->OnDeactivate();
    pCurTool = nullptr;
    m_ToolForm = nullptr;
    m_Flags.set(flChangeAction | flChangeTarget, FALSE);
    UIObjectList::ResetScene();
    for (CCustomObject* object : Scene->ListObj(OBJCLASS_SOUND_SRC))
    {
        auto* source = static_cast<ESoundSource*>(object);
        source->Stop();
        source->OnFrame();
    }
}

void CLevelTool::AttachScene(ObjClassID sceneTarget, int subTarget)
{
    // Dummy is a dispatch sentinel, not a selectable tool. Its ClassDesc()
    // deliberately throws, so it must never become the restored UI target.
    if (sceneTarget >= OBJCLASS_COUNT || !Scene->GetTool(sceneTarget) ||
        !Scene->GetTool(sceneTarget)->IsEnabled())
    {
        sceneTarget = OBJCLASS_SCENEOBJECT;
        subTarget = estDefault;
    }
    RealSetTarget(sceneTarget, subTarget, true);
    UpdateProperties(true);
}

void CLevelTool::ResetSubTarget()
{
    VERIFY(pCurTool);
    pCurTool->ResetSubTarget();
}

void CLevelTool::SetTarget(ObjClassID tgt, int sub_tgt)
{
    // ���� ���� ��������� - ������� target ����� ���� ��� ��� �����������
    if (UI->IsMouseCaptured() || UI->IsMouseInUse() || !false)
    {
        m_Flags.set(flChangeTarget, TRUE);
        if (tgt == OBJCLASS_WAY && sub_tgt == 2 && target == tgt)
        {
            iNeedTarget = tgt;
            iNeedSubTarget = (sub_target) ? 0 : 1;
        }
        else
        {
            iNeedTarget = tgt;
            iNeedSubTarget = sub_tgt;
        }
    }
    else
        RealSetTarget(tgt, sub_tgt, false);
}

ObjClassID CLevelTool::CurrentClassID()
{
    return GetTarget();
}

void CLevelTool::OnShowHint(AStringVec &ss)
{
    if (LUI->IsInGame()) return;
    Scene->OnShowHint(ss);
}

bool CLevelTool::Pick(TShiftState Shift)
{
    if (Scene->locked() && (esEditLibrary == UI->GetEState()))
    {
        UI->m_CurrentCp = MainForm->GetRenderForm()->GetMousePos();
        UI->m_StartCp = UI->m_CurrentCp;
        EDevice.m_Camera.MouseRayFromPoint(UI->m_CurrentRStart, UI->m_CurrentRDir, UI->m_CurrentCp);
        SRayPickInfo pinf;
        return true;
    }
    return false;
}

void CLevelTool::RefreshProperties()
{
}

void CLevelTool::ShowProperties(LPCSTR focus_to_item)
{
    RealUpdateProperties();

    if (MainForm)
        MainForm->GetPropertiesFrom()->Open();

    UI->RedrawScene();
}

void CLevelTool::RealUpdateProperties()
{
    CommitSceneProperties();
    m_Props->ClearProperties();
    m_LevelProps->ClearProperties();
    {
        // The selection and the level are in different windows: Inspector and Level
        PropItemVec items;
        Scene->FillToolProp("", items, CurrentClassID());
        m_Props->AssignItems(items);
        PropItemVec level;
        Scene->FillLevelProp("", level);
        m_LevelProps->AssignItems(level);
    }
    m_Flags.set(flUpdateProperties, FALSE);
}

void CLevelTool::OnPropsClose()
{
}

void CLevelTool::OnPropsModified()
{
    Scene->Modified();
    UI->RedrawScene();
}

bool CLevelTool::IfModified()
{
    return UISceneTabBar::IfModified();
}

void CLevelTool::ZoomObject(BOOL bSelectedOnly)
{
    if (!Scene->locked())
    {
        Scene->ZoomExtents(CurrentClassID(), bSelectedOnly);
    }
    else
    {
        if (UI->GetEState() == esEditLibrary)
        {
            //   TfrmEditLibrary::ZoomObject();
        }
    }
}

void CLevelTool::GetCurrentFog(u32 &fog_color, float &s_fog, float &e_fog)
{
    s_fog = psDeviceFlags.is(rsFog) ? (1.0f - fFogness) * 0.85f * UI->ZFar() : 0.99f * UI->ZFar();
    e_fog = psDeviceFlags.is(rsFog) ? 0.91f * UI->ZFar() : UI->ZFar();
    fog_color = dwFogColor;
}

LPCSTR CLevelTool::GetInfo()
{
    static xr_string sel;
    int cnt = Scene->SelectionCount(true, CurrentClassID());
    return sel.sprintf(" Sel: %d", cnt).c_str();
}

void CLevelTool::OnFrame()
{
    if (LUI->IsInGame() && !EDevice.b_is_Active) LUI->StopInGame();
    Scene->OnFrame(EDevice.fTimeDelta);
    EEditorState est = UI->GetEState();
    if ((est == esEditScene) || (est == esEditLibrary) || (est == esEditLightAnim))
    {
        if (true /*!UI->IsMouseCaptured()*/)
        {
            // ���� ����� �������� target ��������� ����� ���� ��� ���� �����������
            if (m_Flags.is(flChangeTarget))
                RealSetTarget(iNeedTarget, iNeedSubTarget, false);
            // ���� ����� �������� action ��������� ����� ���� ��� ���� �����������
            if (m_Flags.is(flChangeAction))
                RealSetAction(ETAction(iNeedAction));
        }
        if (m_Flags.is(flUpdateProperties) && !IsTransformInProgress())
            RealUpdateProperties();
        if (m_Flags.is(flUpdateObjectList) && !IsTransformInProgress())
            RealUpdateObjectList();
    }
}

void CLevelTool::RenderEnvironment()
{
    // draw sky
    EEditorState est = UI->GetEState();
    switch (est)
    {
    case esEditLightAnim:
    case esEditScene:
        if (psDeviceFlags.is(rsEnvironment))
        {
        }
    }
}

bool CLevelTool::SupportsViewportEffects()
{
    const EEditorState state = UI->GetEState();
    // Scene lighting and wireframe have their own look.
    return (state == esEditScene || state == esEditLightAnim) && Scene->valid() &&
        EDevice.dwFillMode == D3DFILL_SOLID && !psDeviceFlags.is(rsLighting);
}

void CLevelTool::RenderShadowCasters()
{
    Scene->RenderShadowCasters();
}

void CLevelTool::Render()
{
    // Render update
    ::Render->Calculate();
    ::Render->Render();

    EEditorState est = UI->GetEState();
    // draw scene
    switch (est)
    {
    case esEditLibrary:
        UIEditLibrary::OnRender();
        break;
    case esEditLightAnim:
    case esEditScene:
        Scene->Render(EDevice.m_Camera.GetTransform());
        //.	    if (psDeviceFlags.is(rsEnvironment)) g_pGamePersistent->Environment().RenderLast	();
        break;
    case esBuildLevel:
        Builder.OnRender();
        break;
    }
    // draw cursor
    if (!LUI->IsInGame()) LUI->m_Cursor->Render();

    if (!LUI->IsInGame()) inherited::Render();
}

void CLevelTool::ShowObjectList()
{
    if (UIObjectList::IsOpen())
        UIObjectList::Close();
    else
        UIObjectList::Show();
}

void CLevelTool::MoveToCursor()
{
    UI->m_CurrentCp = UI->GetRenderMousePosition();
    EDevice.m_Camera.MouseRayFromPoint(UI->m_CurrentRStart, UI->m_CurrentRDir, UI->m_CurrentCp);

    Fvector p, n;
    if (!LUI->PickGround(p, UI->m_CurrentRStart, UI->m_CurrentRDir, 1, &n))
    {
        p.mad(UI->m_CurrentRStart, UI->m_CurrentRDir, 10.0f);
        n.set(0, 1, 0);
    }

    ObjectList lst;
    if (Scene->GetQueryObjects(lst, CurrentClassID(), 1, 1, 0))
    {
        for (ObjectIt _F = lst.begin(); _F != lst.end(); _F++)
            (*_F)->MoveTo(p, n);
        Scene->UndoSave();
        UI->RedrawScene();
    }
}

void CLevelTool::RealUpdateObjectList()
{
    m_Flags.set(flUpdateObjectList, FALSE);
}

bool CLevelTool::IsModified()
{
    return Scene->IsUnsaved();
}

bool CLevelTool::RayPick(const Fvector &start, const Fvector &dir, float &dist, Fvector *pt, Fvector *n)
{
    if (Scene->ObjCount() && (UI->GetEState() == esEditScene))
    {
        SRayPickInfo pinf;
        pinf.inf.range = dist;
        if (Scene->RayPickObject(dist, start, dir, OBJCLASS_SCENEOBJECT, &pinf, 0))
        {
            dist = pinf.inf.range;
            if (pt)
                pt->set(pinf.pt);
            if (n)
            {
                const Fvector *PT[3];
                pinf.e_mesh->GetFacePT(pinf.inf.id, PT);
                n->mknormal(*PT[0], *PT[1], *PT[2]);
            }
            return true;
        }
    }
    Fvector N = {0.f, -1.f, 0.f};
    Fvector P = {0.f, 0.f, 0.f};
    Fplane PL;
    PL.build(P, N);
    float d;
    if (PL.intersectRayDist(start, dir, d) && (d <= dist))
    {
        dist = d;
        if (pt)
            pt->mad(start, dir, dist);
        if (n)
            n->set(N);
        return true;
    }
    else
        return false;
}

void CLevelTool::Simulate()
{
    if (!g_scene_physics.Simulating())
        g_scene_physics.CreateShellsSelected();
    else
        g_scene_physics.DestroyAll();
    UI->RedrawScene();
    ExecCommand(COMMAND_REFRESH_UI_BAR);
}
void CLevelTool::UseSimulatePositions()
{
    g_scene_physics.UseSimulatePoses();
}

bool CLevelTool::GizmoEnabled() { return Gizmo.Enabled(); }
bool CLevelTool::GizmoUpdate(const ImVec2 &min, const ImVec2 &max, bool hovered) { return Gizmo.Update(min, max, hovered); }
bool CLevelTool::GizmoDragging() { return Gizmo.Dragging(); }
void CLevelTool::GizmoDraw(ImDrawList *draw) { Gizmo.Draw(draw); }

void CLevelTool::GizmoEnable(bool on)
{
    // Without the gizmo its mode continues in the old tools
    const bool was = Gizmo.Active();
    Gizmo.Enable(on);
    if (was && !on && GetAction() == etaSelect && Gizmo.Mode() >= CGizmo::gmMove && Gizmo.Mode() <= CGizmo::gmScale)
        SetAction(ETAction(etaMove + Gizmo.Mode() - CGizmo::gmMove));
}

void CLevelTool::DrawViewportControls(SViewportHud &hud, const ImVec2 &min, const ImVec2 &max, bool busy)
{
    if (!LUI->IsInGame())
        Gizmo.DrawShelf(hud, min, max, busy);
}
