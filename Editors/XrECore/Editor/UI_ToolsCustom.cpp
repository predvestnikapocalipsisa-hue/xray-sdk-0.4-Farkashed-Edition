//---------------------------------------------------------------------------

#include "stdafx.h"
#pragma hdrstop

#include "UI_ToolsCustom.h"
#include "EditObject.h"
#include "EditMesh.h"
#include "ui_main.h"
#include "library.h"
#include "d3dutils.h"

//------------------------------------------------------------------------------
CToolCustom *Tools = 0;
ECORE_API SGizmoService GizmoService;
//------------------------------------------------------------------------------
#define CHECK_SNAP(R, A, C)   \
    {                         \
        R += A;               \
        if (fabsf(R) >= C)    \
        {                     \
            A = snapto(R, C); \
            R = 0;            \
        }                     \
        else                  \
        {                     \
            A = 0;            \
        }                     \
    }

CToolCustom::CToolCustom()
{
    m_bReady = false;
    m_CtrlRotateSnapAngle = deg2rad(15.f);
    m_ShiftFineFactor = 0.1f;
    m_Action = etaSelect;
    m_Settings.assign(etfNormalAlign | etfGSnap | etfOSnap | etfMTSnap | etfVSnap | etfASnap | etfMSnap);
    m_Axis = etAxisZX;
    fFogness = 0.9f;
    dwFogColor = 0xffffffff;
}
//---------------------------------------------------------------------------

CToolCustom::~CToolCustom()
{
}
//---------------------------------------------------------------------------

bool CToolCustom::OnCreate()
{
    m_bReady = true;

    SetAction(etaSelect);

    return true;
}

void CToolCustom::OnDestroy()
{
    VERIFY(m_bReady);
    m_bReady = false;
    m_CtrlRotateSnapAngle = deg2rad(15.f);
    m_ShiftFineFactor = 0.1f;
}
//---------------------------------------------------------------------------

void CToolCustom::SetAction(ETAction action)
{
    switch (action)
    {
    case etaSelect:
        m_bHiddenMode = false;
        break;
    case etaAdd:
    case etaMove:
    case etaRotate:
    case etaScale:
        m_bHiddenMode = true;
        break;
    }
    m_Action = action;
    UI->RedrawScene();
    ExecCommand(COMMAND_REFRESH_UI_BAR);
}

void CToolCustom::SetAxis(ETAxis axis)
{
    m_Axis = axis;
    UI->RedrawScene();
    ExecCommand(COMMAND_REFRESH_UI_BAR);
}

void CToolCustom::SetSettings(u32 mask, BOOL val)
{
    m_Settings.set(mask, val);
    UI->RedrawScene();
    ExecCommand(COMMAND_REFRESH_UI_BAR);
}

bool CToolCustom::MouseStart(TShiftState Shift)
{
    switch (m_Action)
    {
    case etaSelect:
        break;
    case etaAdd:
        break;
    case etaMove:
        if (etAxisY == m_Axis)
        {
            m_MoveXVector.set(0, 0, 0);
            m_MoveYVector.set(0, 1, 0);
        }
        else
        {
            m_MoveXVector.set(EDevice.m_Camera.GetRight());
            m_MoveXVector.y = 0;
            m_MoveYVector.set(EDevice.m_Camera.GetDirection());
            m_MoveYVector.y = 0;
            m_MoveXVector.normalize_safe();
            m_MoveYVector.normalize_safe();
        }
        m_MoveReminder.set(0, 0, 0);
        m_MovedAmount.set(0, 0, 0);
        break;
    case etaRotate:
        m_RotateCenter.set(0, 0, 0);
        m_RotateVector.set(0, 0, 0);
        m_fRotateSnapValue = 0.0f;
        m_RotateAmount = 0.0f;

        if (etAxisX == m_Axis)
            m_RotateVector.set(1, 0, 0);
        else if (etAxisY == m_Axis)
            m_RotateVector.set(0, 1, 0);
        else if (etAxisZ == m_Axis)
            m_RotateVector.set(0, 0, 1);
        else if (etAxisCAM == m_Axis)
            m_RotateVector.set(EDevice.m_Camera.GetDirection());
        break;
    case etaScale:
        m_ScaleAmount.set(0, 0, 0);
        break;
    }

    return m_bHiddenMode;
}

bool CToolCustom::MouseEnd(TShiftState Shift)
{
    switch (m_Action)
    {
    case etaSelect:
        break;
    case etaAdd:
        break;
    case etaMove:
        break;
    case etaRotate:
        break;
    case etaScale:
        break;
    }
    return true;
}

void CToolCustom::MouseMove(TShiftState Shift)
{
    switch (m_Action)
    {
    case etaSelect:
        break;
    case etaAdd:
        break;
    case etaMove:
    {
        float mouseSM = UI->m_MouseSM;
        float moveSnap = m_MoveSnap;
        if (Shift & ssShift)
        {
            mouseSM *= m_ShiftFineFactor;
            moveSnap *= m_ShiftFineFactor;
        }

        m_MovedAmount.mul(m_MoveXVector, mouseSM * UI->m_DeltaCpH.x);
        m_MovedAmount.mad(m_MoveYVector, -mouseSM * UI->m_DeltaCpH.y);

        if (m_Settings.is(etfMSnap))
        {
            CHECK_SNAP(m_MoveReminder.x, m_MovedAmount.x, moveSnap);
            CHECK_SNAP(m_MoveReminder.y, m_MovedAmount.y, moveSnap);
            CHECK_SNAP(m_MoveReminder.z, m_MovedAmount.z, moveSnap);
        }

        if (!(etAxisX == m_Axis) && !(etAxisZX == m_Axis) && !(etAxisXY == m_Axis) && !(etAxisCAM == m_Axis))
            m_MovedAmount.x = 0.f;
        if (!(etAxisZ == m_Axis) && !(etAxisZX == m_Axis) && !(etAxisYZ == m_Axis) && !(etAxisCAM == m_Axis))
            m_MovedAmount.z = 0.f;
        if (!(etAxisY == m_Axis) && !(etAxisXY == m_Axis) && !(etAxisYZ == m_Axis) && !(etAxisCAM == m_Axis))
            m_MovedAmount.y = 0.f;
    }
    break;
    case etaRotate:
    {
        float mouseSR = UI->m_MouseSR;
        if (Shift & ssShift)
            mouseSR *= m_ShiftFineFactor;

        m_RotateAmount = -UI->m_DeltaCpH.x * mouseSR;

        bool bSnap = m_Settings.is(etfASnap) || (Shift & ssCtrl);
        if (bSnap)
        {
            float snapAngle = (Shift & ssCtrl) ? m_CtrlRotateSnapAngle : m_RotateSnapAngle;
            if (Shift & ssShift)
                snapAngle *= m_ShiftFineFactor;
            CHECK_SNAP(m_fRotateSnapValue, m_RotateAmount, snapAngle);
        }
    }
    break;
    case etaScale:
    {
        float mouseSS = UI->m_MouseSS;
        if (Shift & ssShift)
            mouseSS *= m_ShiftFineFactor;

        float dy = UI->m_DeltaCpH.x * mouseSS;
        if (dy > 1.f)
            dy = 1.f;
        else if (dy < -1.f)
            dy = -1.f;

        m_ScaleAmount.set(dy, dy, dy);

        if (m_Settings.is(etfNUScale) && m_Axis != etAxisCAM)
        {
            if (!(etAxisX == m_Axis) && !(etAxisZX == m_Axis) && !(etAxisXY == m_Axis))
                m_ScaleAmount.x = 0.f;
            if (!(etAxisZ == m_Axis) && !(etAxisZX == m_Axis) && !(etAxisYZ == m_Axis))
                m_ScaleAmount.z = 0.f;
            if (!(etAxisY == m_Axis) && !(etAxisXY == m_Axis) && !(etAxisYZ == m_Axis))
                m_ScaleAmount.y = 0.f;
        }
    }
    break;
    }
}

void CToolCustom::GetCurrentFog(u32 &fog_color, float &s_fog, float &e_fog)
{
    s_fog = psDeviceFlags.is(rsFog) ? (1.0f - fFogness) * 0.85f * UI->ZFar() : 0.99f * UI->ZFar();
    e_fog = psDeviceFlags.is(rsFog) ? 0.91f * UI->ZFar() : UI->ZFar();
    fog_color = dwFogColor;
}

void CToolCustom::RenderEnvironment()
{
}

void CToolCustom::Clear()
{
    ClearDebugDraw();
}

void CToolCustom::Render()
{
    // render errors
    EDevice.SetShader(EDevice.m_SelectionShader);
    RCache.set_xform_world(Fidentity);
    EDevice.RenderNearer(0.0003f);
    EDevice.SetRS(D3DRS_CULLMODE, D3DCULL_NONE);
    xr_string temp;
    int cnt = 0;
    const u32 maxDebugPoints = 2000, maxDebugLines = 2000, maxDebugFaces = 2000, maxDebugSolidFaces = 2000;
    const u32 pointStride = (u32)std::max<size_t>(1, (m_DebugDraw.m_Points.size() + maxDebugPoints - 1) / maxDebugPoints);
    const u32 lineStride = (u32)std::max<size_t>(1, (m_DebugDraw.m_Lines.size() + maxDebugLines - 1) / maxDebugLines);
    const u32 faceStride = (u32)std::max<size_t>(1, (m_DebugDraw.m_WireFaces.size() + maxDebugFaces - 1) / maxDebugFaces);
    const u32 solidFaceStride = (u32)std::max<size_t>(1, (m_DebugDraw.m_SolidFaces.size() + maxDebugSolidFaces - 1) / maxDebugSolidFaces);
    int debugLabelBudget = 64;
    int debugPointLabels = 0;
    u32 debugPointIndex = 0;
    for (SDebugDraw::PointIt vit = m_DebugDraw.m_Points.begin(); vit != m_DebugDraw.m_Points.end(); ++vit)
    {
        if (debugPointIndex++ % pointStride != 0) continue;
        LPCSTR s = NULL;
        if (vit->i)
        {
            temp.sprintf("P: %d", cnt++);
            s = temp.c_str();
        }
        if (vit->descr.size())
            s = vit->descr.c_str();
        if (s && debugLabelBudget > 0 && debugPointLabels < 8)
        {
            DU_impl.dbgDrawPlacement(vit->p[0], 1, vit->c, s);
            --debugLabelBudget;
            ++debugPointLabels;
        }
    }
    if (!m_DebugDraw.m_Points.empty())
    {
    DU_impl.DD_DrawLine_begin();
    debugPointIndex = 0;
    for (SDebugDraw::PointIt vit = m_DebugDraw.m_Points.begin(); vit != m_DebugDraw.m_Points.end(); ++vit)
    {
        if (debugPointIndex++ % pointStride != 0) continue;
        const Fvector &p = vit->p[0];
        Fvector a, b;
        a.set(p.x - 0.01f, p.y, p.z); b.set(p.x + 0.01f, p.y, p.z); DU_impl.DD_DrawLine_push(a, b, vit->c);
        a.set(p.x, p.y - 0.01f, p.z); b.set(p.x, p.y + 0.01f, p.z); DU_impl.DD_DrawLine_push(a, b, vit->c);
        a.set(p.x, p.y, p.z - 0.01f); b.set(p.x, p.y, p.z + 0.01f); DU_impl.DD_DrawLine_push(a, b, vit->c);
    }
    DU_impl.DD_DrawLine_end();
    }
    EDevice.SetShader(EDevice.m_SelectionShader);
    cnt = 0;
    int debugLineLabels = 0;
    u32 debugLineIndex = 0;
    for (SDebugDraw::LineIt eit = m_DebugDraw.m_Lines.begin(); eit != m_DebugDraw.m_Lines.end(); eit++)
    {
        if (debugLineIndex++ % lineStride != 0) continue;
        if (eit->i)
            temp.sprintf("L: %d", cnt++);
        if (eit->i && debugLabelBudget > 0 && debugLineLabels < 8)
        {
            DU_impl.dbgDrawPlacement(eit->p[0], 1, eit->c, temp.c_str());
            --debugLabelBudget;
            ++debugLineLabels;
        }
    }
    if (!m_DebugDraw.m_Lines.empty())
    {
    DU_impl.DD_DrawLine_begin();
    debugLineIndex = 0;
    for (SDebugDraw::LineIt eit = m_DebugDraw.m_Lines.begin(); eit != m_DebugDraw.m_Lines.end(); eit++)
    {
        if (debugLineIndex++ % lineStride != 0) continue;
        const Fvector &p0 = eit->p[0], &p1 = eit->p[1];
        Fvector a, b;
        a.set(p0.x - 0.01f, p0.y, p0.z); b.set(p0.x + 0.01f, p0.y, p0.z); DU_impl.DD_DrawLine_push(a, b, eit->c);
        a.set(p0.x, p0.y - 0.01f, p0.z); b.set(p0.x, p0.y + 0.01f, p0.z); DU_impl.DD_DrawLine_push(a, b, eit->c);
        a.set(p0.x, p0.y, p0.z - 0.01f); b.set(p0.x, p0.y, p0.z + 0.01f); DU_impl.DD_DrawLine_push(a, b, eit->c);
        a.set(p1.x - 0.01f, p1.y, p1.z); b.set(p1.x + 0.01f, p1.y, p1.z); DU_impl.DD_DrawLine_push(a, b, eit->c);
        a.set(p1.x, p1.y - 0.01f, p1.z); b.set(p1.x, p1.y + 0.01f, p1.z); DU_impl.DD_DrawLine_push(a, b, eit->c);
        a.set(p1.x, p1.y, p1.z - 0.01f); b.set(p1.x, p1.y, p1.z + 0.01f); DU_impl.DD_DrawLine_push(a, b, eit->c);
        DU_impl.DD_DrawLine_push(p0, p1, eit->c);
    }
    DU_impl.DD_DrawLine_end();
    }
    EDevice.SetShader(EDevice.m_SelectionShader);
    cnt = 0;
    int debugFaceLabels = 0;
    u32 debugFaceIndex = 0;
    for (SDebugDraw::FaceIt fwit = m_DebugDraw.m_WireFaces.begin(); fwit != m_DebugDraw.m_WireFaces.end(); fwit++)
    {
        if (debugFaceIndex++ % faceStride != 0) continue;
        if (fwit->i)
            temp.sprintf("F: %d", cnt++);
        if (fwit->i && debugLabelBudget > 0 && debugFaceLabels < 48)
        {
            DU_impl.dbgDrawPlacement(fwit->p[0], 1, fwit->c, temp.c_str());
            --debugLabelBudget;
            ++debugFaceLabels;
        }
    }
    if (!m_DebugDraw.m_WireFaces.empty())
    {
        DU_impl.DD_DrawFace_begin(TRUE);
        debugFaceIndex = 0;
        for (SDebugDraw::FaceIt fwit = m_DebugDraw.m_WireFaces.begin(); fwit != m_DebugDraw.m_WireFaces.end(); fwit++)
        {
            if (debugFaceIndex++ % faceStride != 0) continue;
            DU_impl.DD_DrawFace_push(fwit->p[0], fwit->p[1], fwit->p[2], fwit->c);
        }
        DU_impl.DD_DrawFace_end();
    }
    cnt = 0;
    if (!m_DebugDraw.m_SolidFaces.empty())
    {
        EDevice.SetShader(EDevice.m_SelectionShader);
        DU_impl.DD_DrawFace_begin(FALSE);
        u32 solidFaceIndex = 0;
        for (SDebugDraw::FaceIt fsit = m_DebugDraw.m_SolidFaces.begin(); fsit != m_DebugDraw.m_SolidFaces.end(); fsit++)
        {
            if (solidFaceIndex++ % solidFaceStride != 0) continue;
            DU_impl.DD_DrawFace_push(fsit->p[0], fsit->p[1], fsit->p[2], fsit->c);
        }
        DU_impl.DD_DrawFace_end();
    }
    EDevice.SetShader(EDevice.m_SelectionShader);
    cnt = 0;
    for (SDebugDraw::OBBVecIt oit = m_DebugDraw.m_OBB.begin(); oit != m_DebugDraw.m_OBB.end(); oit++)
    {
        temp.sprintf("OBB: %d", cnt++);
        DU_impl.DrawOBB(Fidentity, *oit, 0x2F00FF00, 0xFF00FF00);
        DU_impl.OutText(oit->m_translate, temp.c_str(), 0xffff0000, 0x0000000);
    }
    EDevice.SetRS(D3DRS_CULLMODE, D3DCULL_CCW);
    EDevice.ResetNearer();
}
//------------------------------------------------------------------------------
