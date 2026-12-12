//---------------------------------------------------------------------------

#include "stdafx.h"
#pragma hdrstop
#include "EditorFileDialog.h"
#include <mmsystem.h>

#include "xr_input.h"
#include "UI_ToolsCustom.h"

#include "UI_Main.h"
#include "d3dutils.h"
#include "SoundManager.h"

#include "UIEditLightAnim.h"
#include "UIImageEditorForm.h"
#include "UISoundEditorForm.h"
#include "UIMinimapEditorForm.h"
#include "..\XrETools\ETools.h"
#include "UILogForm.h"
#include "SDKScriptHost.h"
#include "ViewportEffects.h"
#include "EditorMarkers.h"
#include "ObjectPreview.h"
#include "gamefont.h"
#include <exception>
#include <new>
#include "../../XrEUI/SDKMessageBox.h"
TUI *UI = 0;

TUI::TUI()
{
    UI = this;
    m_AppClosed = false;
    m_RenderPaused = false;
    m_ViewportScale = 1.f;
    m_FrameLimit = 0;
    m_EffectsPending = false;
    m_ShowRenderError = false;
    m_bAppActive = false;
    m_bReady = false;
    bNeedAbort = false;

    m_CurrentRStart.set(0, 0, 0);
    m_CurrentRDir.set(0, 0, 0);

    m_Flags.assign(flResize);

    m_Pivot.set(0, 0, 0);

    m_MouseCaptured = false;
    m_MouseMultiClickCaptured = false;
    m_SelectionRect = false;
    bMouseInUse = false;

    m_bHintShowing = false;
    m_LastHint = "";
    m_Size.set(1280, 800);
}
//---------------------------------------------------------------------------
TUI::~TUI()
{
    VERIFY(m_ProgressItems.size() == 0);
    VERIFY(m_EditorState.size() == 0);
}

void TUI::OnDeviceCreate()
{
    DU_impl.OnDeviceCreate();
}

void TUI::OnDeviceDestroy()
{
    ViewportEffects.DestroyDevice();
    Markers.DestroyDevice();
    CObjectPreview::DestroyDeviceObjects();
    DU_impl.OnDeviceDestroy();
}

bool TUI::IsModified()
{
    return ExecCommand(COMMAND_CHECK_MODIFIED);
}
//---------------------------------------------------------------------------

void TUI::EnableSelectionRect(bool flag)
{
    m_SelectionRect = flag;
    m_SelEnd.x = m_SelStart.x = 0;
    m_SelEnd.y = m_SelStart.y = 0;
}

void TUI::UpdateSelectionRect(const Ivector2 &from, const Ivector2 &to)
{
    m_SelStart.set(from);
    m_SelEnd.set(to);
}

bool TUI::KeyDown(WORD Key, TShiftState Shift)
{
    if (!m_bReady)
        return false;
    //	m_ShiftState = Shift;
    //	Log("Dn  ",Shift.Contains(ssShift)?"1":"0");
    if (EDevice.m_Camera.KeyDown(Key, Shift))
        return true;
    return Tools->KeyDown(Key, Shift);
}

bool TUI::KeyUp(WORD Key, TShiftState Shift)
{
    if (!m_bReady)
        return false;
    //	m_ShiftState = Shift;
    if (EDevice.m_Camera.KeyUp(Key, Shift))
        return true;
    return Tools->KeyUp(Key, Shift);
}

bool TUI::KeyPress(WORD Key, TShiftState Shift)
{
    if (!m_bReady)
        return false;
    return Tools->KeyPress(Key, Shift);
}
//----------------------------------------------------

void TUI::MousePress(TShiftState Shift, int X, int Y)
{
    if (!m_bReady)
        return;
    if (m_MouseCaptured)
        return;

    bMouseInUse = true;

    m_ShiftState = Shift;

    // camera activate
    if (!EDevice.m_Camera.MoveStart(m_ShiftState))
    {
        if (Tools->Pick(Shift))
            return;
        if (!m_MouseCaptured)
        {
            if (Tools->HiddenMode())
            {
                IR_GetMousePosScreen(m_StartCpH);
                m_DeltaCpH.set(0, 0);
            }
            else
            {
                m_CurrentCp = GetRenderMousePosition();
                m_StartCp = m_CurrentCp;
                EDevice.m_Camera.MouseRayFromPoint(m_CurrentRStart, m_CurrentRDir, m_CurrentCp);
            }

            if (Tools->MouseStart(m_ShiftState))
            {
                if (Tools->HiddenMode())
                    ShowCursor(FALSE);
                m_MouseCaptured = true;
            }
        }
    }
    RedrawScene();
}

void TUI::MouseRelease(TShiftState Shift, int X, int Y)
{
    if (!m_bReady)
        return;

    m_ShiftState = Shift;

    if (EDevice.m_Camera.IsMoving())
    {
        if (EDevice.m_Camera.MoveEnd(m_ShiftState))
            bMouseInUse = false;
    }
    else
    {
        bMouseInUse = false;
        if (m_MouseCaptured)
        {
            if (!Tools->HiddenMode())
            {
                m_CurrentCp = GetRenderMousePosition();
                EDevice.m_Camera.MouseRayFromPoint(m_CurrentRStart, m_CurrentRDir, m_CurrentCp);
            }
            if (Tools->MouseEnd(m_ShiftState))
            {
                if (Tools->HiddenMode())
                {
                    SetCursorPos(m_StartCpH.x, m_StartCpH.y);
                    ShowCursor(TRUE);
                }
                m_MouseCaptured = false;
            }
        }
    }
    // update tools (change action)
    Tools->OnFrame();
    RedrawScene();
}
//----------------------------------------------------
void TUI::MouseMove(TShiftState Shift, int X, int Y)
{
    if (!m_bReady)
        return;
    m_ShiftState = Shift;
}
//----------------------------------------------------
void TUI::IR_OnMouseMove(int x, int y)
{
    if (!m_bReady)
        return;
    bool bRayUpdated = false;

    if (!EDevice.m_Camera.Process(m_ShiftState, x, y))
    {
        if (m_MouseCaptured || m_MouseMultiClickCaptured)
        {
            if (Tools->HiddenMode())
            {
                m_DeltaCpH.set(x, y);
                if (m_DeltaCpH.x || m_DeltaCpH.y)
                {
                    Tools->MouseMove(m_ShiftState);
                }
            }
            else
            {
                m_CurrentCp = GetRenderMousePosition();
                EDevice.m_Camera.MouseRayFromPoint(m_CurrentRStart, m_CurrentRDir, m_CurrentCp);
                Tools->MouseMove(m_ShiftState);
            }
            RedrawScene();
            bRayUpdated = true;
        }
    }
    if (!bRayUpdated)
    {
        m_CurrentCp = GetRenderMousePosition();
        EDevice.m_Camera.MouseRayFromPoint(m_CurrentRStart, m_CurrentRDir, m_CurrentCp);
    }
    // Out cursor pos
    OutUICursorPos();
}
//---------------------------------------------------------------------------

void TUI::OnAppActivate()
{
    m_bAppActive = true;
    EDevice.b_is_Active = TRUE;
    if (!m_bReady)
        return;
    if (pInput)
    {
        m_ShiftState = ssNone;
        pInput->OnAppActivate();
        EDevice.seqAppActivate.Process(rp_AppActivate);
    }
}
//---------------------------------------------------------------------------

void TUI::OnAppDeactivate()
{
    m_bAppActive = false;
    EDevice.b_is_Active = FALSE;
    if (!m_bReady)
        return;
    if (pInput)
    {
        pInput->OnAppDeactivate();
        m_ShiftState = ssNone;
        EDevice.seqAppDeactivate.Process(rp_AppDeactivate);
    }
    HideHint();
}
//---------------------------------------------------------------------------

bool TUI::ShowHint(const AStringVec &SS)
{
    VERIFY(m_bReady);
    /*  if (SS.size()){
          xr_string S=_ListToSequence2(SS);
          if (m_bHintShowing&&(S==m_LastHint)) return true;
          m_LastHint = S;
          m_bHintShowing = true;
          if (!m_pHintWindow){
              m_pHintWindow = xr_new<THintWindow>((TComponent*)0);
              m_pHintWindow->Brush->Color = (TColor)0x0d9F2FF;
          }
          TRect rect = m_pHintWindow->CalcHintRect(320,S,0);
          rect.Left+=m_HintPoint.x;    rect.Top+=m_HintPoint.y;
          rect.Right+=m_HintPoint.x;   rect.Bottom+=m_HintPoint.y;
          m_pHintWindow->ActivateHint(rect,S);
      }else{
          m_bHintShowing = false;
          m_LastHint = "";
      }*/
    not_implemented();
    return m_bHintShowing;
}
//---------------------------------------------------------------------------

void TUI::HideHint()
{
    VERIFY(m_bReady);
    m_bHintShowing = false;
}
//---------------------------------------------------------------------------

void TUI::ShowHint(const xr_string &s)
{
    VERIFY(m_bReady);
    GetCursorPos(&m_HintPoint);
    AStringVec SS;
    SS.push_back(s);
    Tools->OnShowHint(SS);
    if (!ShowHint(SS))
        HideHint();
}
//---------------------------------------------------------------------------

void TUI::ShowObjectHint()
{
    /*VERIFY(m_bReady);
    if (!EPrefs->object_flags.is(epoShowHint)){
//    	if (m_bHintShowing) HideHint();
        return;
    }
    if (EDevice.m_Camera.IsMoving()||m_MouseCaptured) return;
    if (!m_bAppActive) return;

    GetCursorPos(&m_HintPoint);
    TWinControl* ctr = FindVCLWindow(m_HintPoint);
    if (ctr!=m_D3DWindow) return;

    AStringVec SS;
    Tools->OnShowHint(SS);
    if (!ShowHint(SS)&&m_pHintWindow) HideHint();*/
}
//---------------------------------------------------------------------------
void TUI::CheckWindowPos(HWND *form)
{
    /*if (form->Left+form->Width>Screen->Width) 	form->Left	= Screen->Width-form->Width;
    if (form->Top+form->Height>Screen->Height)	form->Top 	= Screen->Height-form->Height;
    if (form->Left<0) 							form->Left	= 0;
    if (form->Top<0) 							form->Top 	= 0;*/
}
//---------------------------------------------------------------------------
#ifndef _EDITOR
#include "environment.h"
#endif
bool TUI::PrepareRedraw()
{
    VERIFY(m_bReady);
    if (m_Flags.is(flResize))
        RealResize();
    // Do not set states or allocate render targets while Reset is pending.
    if (!EDevice.EnsureReady())
        return false;
    // set render state
    EDevice.SetRS(D3DRS_TEXTUREFACTOR, 0xffffffff);
    // fog
    u32 fog_color;
    float fog_start, fog_end;
    Tools->GetCurrentFog(fog_color, fog_start, fog_end);
    /*
        if (0==g_pGamePersistent->Environment().GetWeather().size())
        {
            g_pGamePersistent->Environment().CurrentEnv->fog_color.set	(color_get_R(fog_color),color_get_G(fog_color),color_get_B(fog_color));
            g_pGamePersistent->Environment().CurrentEnv->fog_far		= fog_end;
            g_pGamePersistent->Environment().CurrentEnv->fog_near		= fog_start;
        }
    */
    EDevice.SetRS(D3DRS_FOGCOLOR, fog_color);
    EDevice.SetRS(D3DRS_RANGEFOGENABLE, FALSE);
    if (HW.Caps.bTableFog)
    {
        EDevice.SetRS(D3DRS_FOGTABLEMODE, D3DFOG_LINEAR);
        EDevice.SetRS(D3DRS_FOGVERTEXMODE, D3DFOG_NONE);
    }
    else
    {
        EDevice.SetRS(D3DRS_FOGTABLEMODE, D3DFOG_NONE);
        EDevice.SetRS(D3DRS_FOGVERTEXMODE, D3DFOG_LINEAR);
    }
    EDevice.SetRS(D3DRS_FOGSTART, *(DWORD *)(&fog_start));
    EDevice.SetRS(D3DRS_FOGEND, *(DWORD *)(&fog_end));
    // filter
    for (u32 k = 0; k < HW.Caps.raster.dwStages; k++)
    {
        if (psDeviceFlags.is(rsFilterLinear))
        {
            EDevice.SetSS(k, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
            EDevice.SetSS(k, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
            EDevice.SetSS(k, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
        }
        else
        {
            EDevice.SetSS(k, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
            EDevice.SetSS(k, D3DSAMP_MINFILTER, D3DTEXF_POINT);
            EDevice.SetSS(k, D3DSAMP_MIPFILTER, D3DTEXF_POINT);
        }
    }
    // ligthing
    if (psDeviceFlags.is(rsLighting))
        EDevice.SetRS(D3DRS_AMBIENT, 0x00000000);
    else
        EDevice.SetRS(D3DRS_AMBIENT, 0xFFFFFFFF);

    EDevice.SetRS(D3DRS_FILLMODE, EDevice.dwFillMode);
    EDevice.SetRS(D3DRS_SHADEMODE, EDevice.dwShadeMode);

    RCache.set_xform_world(Fidentity);
    return true;
}
extern ENGINE_API BOOL g_bRendering;
void TUI::CreateViewportTargets()
{
    const u32 width = RTSize.x * EDevice.m_ScreenQuality;
    const u32 height = RTSize.y * EDevice.m_ScreenQuality;
    RT.create("rt_color", width, height, HW.Caps.fTarget);
    // Effects need a depth that can be sampled
    ZB.create("rt_depth", width, height, (D3DFORMAT)MAKEFOURCC('I', 'N', 'T', 'Z'));
    if (!ZB->pRT)
    {
        ZB.destroy();
        ZB.create("rt_depth_surface", width, height, HW.Caps.fDepth);
    }
}

void TUI::DrawGridAndPivot()
{
    if (psDeviceFlags.is(rsDrawGrid))
    {
        DU_impl.DrawGrid();
        DU_impl.DrawPivot(m_Pivot);
    }
}

void TUI::BeginMarkers()
{
    if (RT->pRT && ZB->pRT)
        Markers.Begin(ZB->pSurface, RT->dwWidth, RT->dwHeight);
}

void TUI::ApplyViewportEffects()
{
    if (!m_EffectsPending)
        return;
    m_EffectsPending = false;
    ViewportEffects.Apply(RT->pRT, ZB->pRT, RT->pSurface);
    // The grid is neither lit nor antialiased
    RCache.set_xform_world(Fidentity);
    DrawGridAndPivot();
}

void TUI::Redraw()
{
    if (!PrepareRedraw())
        return;
    try
    {

        // Clamp supersampling to the device's texture limits before allocating targets.
        D3DCAPS9 viewportCaps = {};
        HW.pDevice->GetDeviceCaps(&viewportCaps);
        EDevice.m_ScreenQuality = m_ViewportScale;
        if (RTSize.x && RTSize.y)
        {
            const float maxX = float(viewportCaps.MaxTextureWidth) / RTSize.x;
            const float maxY = float(viewportCaps.MaxTextureHeight) / RTSize.y;
            if (maxX > 0.f && EDevice.m_ScreenQuality > maxX) EDevice.m_ScreenQuality = maxX;
            if (maxY > 0.f && EDevice.m_ScreenQuality > maxY) EDevice.m_ScreenQuality = maxY;
        }
        if (u32(RTSize.x * EDevice.m_ScreenQuality) != RT->dwWidth || u32(RTSize.y * EDevice.m_ScreenQuality) != RT->dwHeight || !RT->pSurface || !ZB->pRT)
        {
            GetRenderWidth() = RTSize.x * EDevice.m_ScreenQuality;
            GetRenderHeight() = RTSize.y * EDevice.m_ScreenQuality;
            RT.destroy();
            ZB.destroy();
            CreateViewportTargets();
            m_Flags.set(flRedraw, TRUE);
            EDevice.fASPECT = ((float)RTSize.y) / ((float)RTSize.x);
            EDevice.mProject.build_projection(deg2rad(EDevice.fFOV), EDevice.fASPECT, EDevice.m_Camera.m_Znear, EDevice.m_Camera.m_Zfar);
            EDevice.m_fNearer = EDevice.mProject._43;

            RCache.set_xform_project(EDevice.mProject);
            RCache.set_xform_world(Fidentity);
        }

        if (EDevice.Begin())
        {
            if (psDeviceFlags.is(rsRenderRealTime))
                m_Flags.set(flRedraw, TRUE);
            if (m_Flags.is(flRedraw) && RT->pRT && ZB->pRT)
            {

                m_Flags.set(flRedraw, FALSE);
                m_EffectsPending = !m_RenderPaused && Tools->SupportsViewportEffects() &&
                    ViewportEffects.Begin(ZB->pSurface, RT->dwWidth, RT->dwHeight);
                if (m_EffectsPending)
                    ViewportEffects.UpdateShadows();
                RCache.set_RT(RT->pRT);
                RCache.set_ZB(ZB->pRT);
                EDevice.Statistic->RenderDUMP_RT.Begin();
                {
                    CHK_DX(HW.pDevice->Clear(0, 0, D3DCLEAR_ZBUFFER | D3DCLEAR_TARGET, (EPrefs ? EPrefs->scene_clear_color : 0x0) | 0xFF000000, 1, 0));
                }
                EDevice.UpdateView();
                EDevice.ResetMaterial();
                if (m_EffectsPending) ViewportEffects.PrepareTemporalFrame();

                if (m_EffectsPending)
                    ViewportEffects.RenderSky(RT->pRT, ZB->pRT);

                RenderScene(true);

                //. temporary reset filter (      )
                for (u32 k = 0; k < HW.Caps.raster.dwStages; k++)
                {
                    if (psDeviceFlags.is(rsFilterLinear))
                    {
                        EDevice.SetSS(k, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
                        EDevice.SetSS(k, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
                        EDevice.SetSS(k, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
                    }
                    else
                    {
                        EDevice.SetSS(k, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
                        EDevice.SetSS(k, D3DSAMP_MINFILTER, D3DTEXF_POINT);
                        EDevice.SetSS(k, D3DSAMP_MIPFILTER, D3DTEXF_POINT);
                    }
                }

                // draw grid
                if (!m_EffectsPending)
                    DrawGridAndPivot();

                RenderScene(false);
                ApplyViewportEffects();

                // draw selection rect
                if (m_SelectionRect)
                    DU_impl.DrawSelectionRect(m_SelStart, m_SelEnd);


                EDevice.Statistic->RenderDUMP_RT.End();
                if (EDevice.pSystemFont)
                    EDevice.Statistic->Show(EDevice.pSystemFont);
                EDevice.SetRS(D3DRS_FILLMODE, D3DFILL_SOLID);
                if (EDevice.pSystemFont)
                    EDevice.pSystemFont->OnRender();
                EDevice.SetRS(D3DRS_FILLMODE, EDevice.dwFillMode);
                EDevice.seqRender.Process(rp_Render);
                RCache.set_RT(HW.pBaseRT);
                RCache.set_ZB(HW.pBaseZB);
            }

            try
            {
                EDevice.SetRS(D3DRS_FILLMODE, D3DFILL_SOLID);
                g_bRendering = FALSE;
                Draw();
                EDevice.SetRS(D3DRS_FILLMODE, EDevice.dwFillMode);
                // end draw
                EDevice.End();
            }
            catch (const std::bad_alloc&)
            {
                throw;
            }
            catch (...)
            {
                ELog.DlgMsg(mtError, "Please notify AlexMX!!! Critical error has occured in render routine!!! [Type C]");
            }
        }
    }
    catch (const std::bad_alloc&)
    {
        throw;
    }
    catch (...)
    {
        ELog.DlgMsg(mtError, "Please notify AlexMX!!! Critical error has occured in render routine!!! [Type A]");
        //		_clear87();
        //		FPU::m24r();
        //    	ELog.DlgMsg(mtError, "Critical error has occured in render routine.\nEditor may work incorrectly.");
        EDevice.End();
        //		EDevice.Resize(m_D3DWindow->Width,m_D3DWindow->Height);
    }

    OutInfo();
}
//---------------------------------------------------------------------------
void TUI::RealResize()
{
    m_Flags.set(flResize, FALSE);
    if (m_Size.x && m_Size.y)
        EDevice.Resize(m_Size.x, m_Size.y, m_Size_Maximize);
    ExecCommand(COMMAND_UPDATE_PROPERTIES);
}
void TUI::RealUpdateScene()
{
    Tools->UpdateProperties(false);
    m_Flags.set(flUpdateScene, FALSE);
}
void TUI::RealRedrawScene()
{

    Redraw();
}
void TUI::OnFrame()
{
    EDevice.FrameMove();
    SndLib->OnFrame();
    // tools on frame
    if (m_Flags.is(flUpdateScene))
        RealUpdateScene();
    Tools->OnFrame();
    SDKScript::Tick();
    // show hint
    ShowObjectHint();
    ResetBreak();
#if 0
	// check mail
    CheckMailslot		();
#endif
    // Progress
    ProgressDraw();
}
void TUI::LimitFrameRate()
{
    // Focus controls input only. Keep the update loop running on every monitor.
    const u32 frameLimit = m_FrameLimit ? m_FrameLimit : (::IsIconic(EDevice.m_hWnd) ? 60u : 0u);
    if (!frameLimit) return;

    static const s64 frequency = [] { LARGE_INTEGER v; QueryPerformanceFrequency(&v); return s64(v.QuadPart); }();
    static s64 next = 0;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    const s64 period = frequency / frameLimit;
    if (next > now.QuadPart)
    {
        // Default timer granularity is 15.6 ms: sleep with 1 ms granularity, spin the remainder.
        const s64 ms = (next - now.QuadPart) * 1000 / frequency;
        if (ms > 2)
        {
            timeBeginPeriod(1);
            Sleep(DWORD(ms - 2));
            timeEndPeriod(1);
        }
        do
        {
            YieldProcessor();
            QueryPerformanceCounter(&now);
        } while (next > now.QuadPart);
    }
    next = _max(next + period, s64(now.QuadPart));
}

bool TUI::Idle()
{
    VERIFY(m_bReady);
    // input
    MSG msg;
    do
    {
        ZeroMemory(&msg, sizeof(msg));
        if (::PeekMessage(&msg, NULL, 0U, 0U, PM_REMOVE))
        {
            ::TranslateMessage(&msg);
            ::DispatchMessage(&msg);
            if (msg.message == WM_QUIT)
            {
                UI->Quit();
            }
            continue;
        }

    } while (msg.message);

    // Reconcile focus after all window messages: detached ImGui viewports can
    // receive focus on restore without activating the main editor window.
    const HWND foreground = ::GetForegroundWindow();
    const HWND foregroundRoot = foreground ? ::GetAncestor(foreground, GA_ROOT) : NULL;
    const bool appActive = !::IsIconic(EDevice.m_hWnd) && foregroundRoot &&
        (foregroundRoot == EDevice.m_hWnd ||
            (ImGui::GetCurrentContext() && ImGui::FindViewportByPlatformHandle(foregroundRoot)));
    if (appActive != m_bAppActive)
    {
        if (appActive)
            OnAppActivate();
        else
            OnAppDeactivate();
    }

    if (m_Flags.is(flResetUI))
        RealResetUI();

    pInput->OnFrame();
    LimitFrameRate();
    // Strings for the presence are rebuilt on every call; Discord polls them 4 times per second.
    static u32 nextPresenceUpdate = 0;
    const u32 presenceTime = ::GetTickCount();
    if (int(presenceTime - nextPresenceUpdate) >= 0)
    {
        nextPresenceUpdate = presenceTime + 250;
        UpdateDiscordPresence();
    }

    // Tools may also use renderer resources; keep them paused until a pending
    // reset succeeds, while continuing to dispatch window messages above.
    // Apply restored dimensions even if the previous reset has not succeeded.
    const bool minimized = ::IsIconic(EDevice.m_hWnd) != FALSE;
    if (!minimized && m_Flags.is(flResize))
        RealResize();
    const bool frameReady = minimized ? !EDevice.m_ResetPending : EDevice.EnsureReady();
    if (frameReady)
        OnFrame();
    if (frameReady && !minimized && !m_Flags.is(flNeedQuit) && !m_AppClosed)
        RealRedrawScene();

    // test quit
    if (m_Flags.is(flNeedQuit))
        RealQuit();
    return !m_AppClosed;
}
//---------------------------------------------------------------------------
void ResetActionToSelect()
{
    ExecCommand(COMMAND_CHANGE_ACTION, etaSelect);
}
//---------------------------------------------------------------------------

#define MIN_PANEL_HEIGHT 15

bool TUI::OnCreate()
{
    // create base class
    EDevice.InitTimer();

    //  m_D3DWindow 	= w;
    //  m_D3DPanel		= p;
    EDevice.Initialize();
    // Creation
    ETOOLS::ray_options(CDB::OPT_ONLYNEAREST | CDB::OPT_CULL);

    EditorFiles::Install();
    pInput = xr_new<CInput>(FALSE, mouse_device_key);
    UI->IR_Capture();

    m_bReady = true;

#if 0
    if (!CreateMailslot()) {
        ELog.DlgMsg(mtError, "Can't create mail slot.\nIt's possible two Editors started.");
        return 		false;
    }
#endif
    string_path log_path;
    if (!FS.exist(log_path, _temp_, ""))
    {
        VerifyPath(log_path);
    }
    if (!FS.path_exist(_local_root_))
    {
        ELog.DlgMsg(mtError, "Undefined Editor local directory.");
        return false;
    }

    BeginEState(esEditScene);
    GetRenderWidth() = 128;
    GetRenderHeight() = 128;
    RTSize.set(GetRenderWidth(), GetRenderHeight());
    EDevice.fASPECT = (float)RTSize.x / (float)RTSize.y;
    EDevice.mProject.build_projection(deg2rad(EDevice.fFOV), EDevice.fASPECT, EDevice.m_Camera.m_Znear, EDevice.m_Camera.m_Zfar);
    EDevice.m_fNearer = EDevice.mProject._43;

    RCache.set_xform_project(EDevice.mProject);
    RCache.set_xform_world(Fidentity);
    CreateViewportTargets();

    return true;
}

void TUI::OnDestroy()
{
    EditorFiles::Uninstall();
    RT.destroy();
    ZB.destroy();
    ViewportEffects.DestroyDevice();
    Markers.DestroyDevice();
    CObjectPreview::DestroyDeviceObjects();

    VERIFY(m_bReady);
    m_bReady = false;
    UI->IR_Release();
    xr_delete(pInput);
    EndEState();

    EDevice.ShutDown();
}

SPBItem *TUI::ProgressStart(float max_val, LPCSTR text)
{
    VERIFY(m_bReady);
    SPBItem *item = xr_new<SPBItem>(text, "", max_val);
    m_ProgressItems.push_back(item);
    m_LastProgressItem = nullptr;
    ELog.Msg(mtInformation, "%s", text);
    if (m_ProgressItems.size() == 1)
        SDKDialogs::BeginProgress(EDevice.m_hWnd);
    ProgressDraw();
    return item;
}
void TUI::ProgressEnd(SPBItem *&pbi)
{
    VERIFY(m_bReady);
    if (pbi)
    {
        PBVecIt it = std::find(m_ProgressItems.begin(), m_ProgressItems.end(), pbi);
        VERIFY(it != m_ProgressItems.end());
        m_ProgressItems.erase(it);
        m_LastProgressItem = nullptr;
        xr_delete(pbi);
        if (m_ProgressItems.empty()) SDKDialogs::EndProgress();
        else ProgressDraw();
    }
}

void TUI::ProgressDraw()
{
    SPBItem *pbi = UI->ProgressLast();
    if (pbi)
    {
        // Object counters may advance thousands of times per second. Keep their
        // exact values, but publish UI updates at most 30 times per second.
        const DWORD now = GetTickCount();
        if (pbi == m_LastProgressItem && pbi->progress < pbi->max && now - m_LastProgressDraw < 33)
            return;
        m_LastProgressItem = pbi;
        m_LastProgressDraw = now;
        xr_string txt;
        float p, m;
        pbi->GetInfo(txt, p, m);
        // Parent counters count completed stages; the active child supplies the
        // fractional part of the current stage. Percentages measure work units,
        // not estimated time, and never restart at zero between scene parts.
        float fraction = 0.f;
        for (auto it = m_ProgressItems.rbegin(); it != m_ProgressItems.rend(); ++it)
        {
            const SPBItem* item = *it;
            fraction = item->max > 0.f ? (item->progress + fraction) / item->max : 0.f;
            clamp(fraction, 0.f, 1.f);
        }
        SDKDialogs::UpdateProgress(txt.c_str(), p, m, fraction, fraction >= 1.f);
    }
}

void TUI::RenderScene(bool environment)
{
    if (m_RenderPaused)
        return;
    try
    {
        xrEditorOperationScope recovery;
        if (environment)
            Tools->RenderEnvironment();
        else
            Tools->Render();
    }
    catch (const xrEditorOperationError& error)
    {
        ReportRenderError(error.details);
    }
    catch (const std::bad_alloc&)
    {
        throw;
    }
    catch (const std::exception& error)
    {
        ReportRenderError(error.what());
    }
    catch (...)
    {
        ReportRenderError("Unknown C++ exception in scene rendering.");
    }
}

void TUI::ReportRenderError(LPCSTR details)
{
    ViewportEffects.AbortTemporalFrame();
    RCache.InvalidateEditorState();
    m_RenderPaused = true;
    m_ShowRenderError = true;
    m_RenderError = details ? details : "Unknown render error";
    Msg("! [Editor recovery] Scene rendering paused: %s", m_RenderError.c_str());
    FlushLog();
}

void TUI::OnDrawUI()
{
    if (m_RenderPaused)
    {
        if (m_ShowRenderError)
        {
            ImGui::SetNextWindowSize(ImVec2(650, 300), ImGuiCond_FirstUseEver);
            // A non-modal window leaves editing and saving available for repair.
            if (ImGui::Begin("Scene render error", &m_ShowRenderError))
            {
                ImGui::TextWrapped("Scene rendering is paused. You can edit or remove the problematic object and save your work. Retry after fixing it, or skip rendering for now.");
                ImGui::Separator();
                ImGui::TextWrapped("%s", m_RenderError.c_str());
                if (ImGui::Button("Retry rendering"))
                {
                    m_RenderPaused = false;
                    m_ShowRenderError = false;
                    m_Flags.set(flRedraw, TRUE);
                }
                ImGui::SameLine();
                if (ImGui::Button("Skip rendering"))
                    m_ShowRenderError = false;
            }
            ImGui::End();
        }
        else
        {
            ImGui::Begin("Scene rendering paused");
            if (ImGui::Button("Show error / retry"))
                m_ShowRenderError = true;
            ImGui::End();
        }
    }
    UIKeyPressForm::Update(EDevice.fTimeGlobal);
    UIEditLightAnim::Update();
    UIImageEditorForm::Update();
    UISoundEditorForm::Update();
    UIMinimapEditorForm::Update();
    UILogForm::Update();
    EDevice.seqDrawUI.Process(rp_DrawUI);
    SDKScript::Draw();
}

void TUI::RealResetUI()
{
    m_Flags.set(flResetUI, FALSE);
    string_path ini_path;

    const char* rootPath;

    if (Core.SocSdk)
        rootPath = "$sdk_root_raw$";
    else
        rootPath = "$server_data_root$";

    if (FS.exist(ini_path, rootPath, UI->EditorName(), "_imgui_default.ini"))
    {
        UI->Resize(1280, 800);
        ImGui::LoadIniSettingsFromDisk(ini_path);
    }
}

void SPBItem::GetInfo(xr_string &txt, float &p, float &m)
{
    if (info.size())
        txt.sprintf("%s (%s)", text.c_str(), info.c_str());
    else
        txt.sprintf("%s", text.c_str());
    p = progress;
    m = max;
}
void SPBItem::Inc(LPCSTR info, bool bWarn)
{
    Info(info, bWarn);
    Update(progress + 1.f);
}
void SPBItem::Update(float val)
{
    progress = val;
    UI->ProgressDraw();
}
void SPBItem::Info(LPCSTR text, bool bWarn)
{
    if (text && text[0])
    {
        info = text;
        xr_string txt;
        float p, m;
        GetInfo(txt, p, m);
        ELog.Msg(bWarn ? mtError : mtInformation, "%s", txt.c_str());
        UI->ProgressDraw();
    }
}

xr_string TUI::DiscordEnvironment()
{
    if (!xr_strcmp(EditorName(), "level")) return "In Level Editor";
    if (!xr_strcmp(EditorName(), "actor")) return "In Actor Editor";
    if (!xr_strcmp(EditorName(), "particle")) return "In Particle Editor";
    if (!xr_strcmp(EditorName(), "shader")) return "In Shader Editor";
    return "In Editor";
}

bool TUI::IsDocumentModified()
{
    return Tools && Tools->IsModified();
}

xr_string TUI::DiscordDocument()
{
    const xr_string name = Tools ? Tools->DiscordDocument() : xr_string();
    if (!name.empty()) return name;
    if (!xr_strcmp(EditorName(), "level")) return "Untitled level";
    if (!xr_strcmp(EditorName(), "actor")) return "Untitled object";
    if (!xr_strcmp(EditorName(), "particle")) return "No particle selected";
    if (!xr_strcmp(EditorName(), "shader")) return "No item selected";
    return "";
}
