#include "stdafx.h"
#pragma hdrstop

#include "UI_Camera.h"
#include "ui_main.h"
#include "ui_toolscustom.h"

CUI_Camera::CUI_Camera()
{
    m_Style = csPlaneMove;

    m_Znear = 0.2f;
    m_Zfar = 1500.f;
    m_HPB.set(0, 0, 0);
    m_Position.set(0, 0, 0);
    m_Target.set(0, 0, 0);
    m_CamMat.identity();

    m_FlySpeed = 5.f;
    m_FlyAltitude = 1.8f;

    m_bMoving = false;
    m_bMiddleMoving = false;
    m_FlyTime = 1.f;
    m_ViewHPB.set(0, 0, 0);
    m_ViewPosition.set(0, 0, 0);
    m_ViewTarget.set(0, 0, 0);
    m_ViewDistance = 0.f;
    m_Glide = false;
}

CUI_Camera::~CUI_Camera()
{
}

void CUI_Camera::SetStyle(ECameraStyle new_style)
{
    if (new_style == cs3DArcBall)
    {
        Fvector dir;
        dir.sub(m_Target, m_Position);
        // parse heading
        Fvector DYaw;
        DYaw.set(dir.x, 0.f, dir.z);
        DYaw.normalize_safe();
        if (DYaw.x < 0)
            m_HPB.x = acosf(DYaw.z);
        else
            m_HPB.x = 2 * PI - acosf(DYaw.z);
        // parse pitch
        dir.normalize_safe();
        m_HPB.y = asinf(dir.y);

        BuildCamera();
    }
    m_Style = new_style;
    UI->RedrawScene();
}

void CUI_Camera::FlyTo(const Fvector &hpb, const Fvector &pos)
{
    if (!ImGui::GetCurrentContext() || ImGui::GetStyle().MotionSpeed <= 0.f)
    {
        Set(hpb, pos);
        return;
    }
    m_FlyHPB[0].set(m_HPB);
    m_FlyHPB[1].set(hpb);
    // The shortest way round
    float *from = &m_FlyHPB[0].x, *to = &m_FlyHPB[1].x;
    for (int i = 0; i < 3; ++i)
    {
        while (to[i] - from[i] > PI)
            from[i] += PI_MUL_2;
        while (to[i] - from[i] < -PI)
            from[i] -= PI_MUL_2;
    }
    m_FlyPosition[0].set(m_Position);
    m_FlyPosition[1].set(pos);
    m_FlyTime = 0.f;
}

void CUI_Camera::FlyAround(const Fvector &point, const Fvector &direction, float distance)
{
    Fvector position, angles = {0, 0, 0};
    position.mad(point, direction, -distance);
    direction.getHP(angles.x, angles.y);
    // Orbit camera turns around its target
    m_Target.set(point);
    FlyTo(angles, position);
}

void CUI_Camera::Reset()
{
    StopFly();
    m_HPB.set(0, 0, 0);
    m_Position.set(0, 3, -10);
    SetStyle(m_Style);
    BuildCamera();
}

void CUI_Camera::Set(float h, float p, float b, float x, float y, float z)
{
    StopFly();
    m_HPB.set(h, p, b);
    m_Position.set(x, y, z);
    BuildCamera();
}

void CUI_Camera::Set(const Fvector &hpb, const Fvector &pos)
{
    StopFly();
    m_HPB.set(hpb);
    m_Position.set(pos);
    BuildCamera();
}

void CUI_Camera::BuildCamera()
{
    if (m_HPB.x > PI_MUL_2)
        m_HPB.x -= PI_MUL_2;
    if (m_HPB.x < -PI_MUL_2)
        m_HPB.x += PI_MUL_2;
    if (m_HPB.y > PI_MUL_2)
        m_HPB.y -= PI_MUL_2;
    if (m_HPB.y < -PI_MUL_2)
        m_HPB.y += PI_MUL_2;
    if (m_HPB.z > PI_MUL_2)
        m_HPB.z -= PI_MUL_2;
    if (m_HPB.z < -PI_MUL_2)
        m_HPB.z += PI_MUL_2;

    if (m_Style == cs3DArcBall)
    {
        Fvector D;
        D.setHP(m_HPB.x, m_HPB.y);
        float dist = m_Position.distance_to(m_Target);
        m_Position.mul(D, -dist);
        m_Position.add(m_Target);
    }

    // Steps of the mouse are smoothed, everything else is shown at once
    if (!m_Glide || ImGui::GetStyle().MotionSpeed <= 0.f)
    {
        m_ViewHPB.set(m_HPB);
        m_ViewPosition.set(m_Position);
        m_ViewTarget.set(m_Target);
        m_ViewDistance = m_Position.distance_to(m_Target);
    }
    m_Glide = false;
    BuildView();
}

void CUI_Camera::BuildView()
{
    if (m_Style == cs3DArcBall)
    {
        // The orbit stays an orbit while it is smoothed
        Fvector D;
        D.setHP(m_ViewHPB.x, m_ViewHPB.y);
        m_ViewPosition.mad(m_ViewTarget, D, -m_ViewDistance);
    }
    m_CamMat.setHPB(m_ViewHPB.x, m_ViewHPB.y, m_ViewHPB.z);
    m_CamMat.translate_over(m_ViewPosition);
    UI->OutCameraPos();

    EDevice.vCameraPosition.set(m_CamMat.c);
    EDevice.vCameraDirection.set(m_CamMat.k);
    EDevice.vCameraTop.set(m_CamMat.j);
    EDevice.vCameraRight.set(m_CamMat.i);
}

void CUI_Camera::SetDepth(float _far, bool bForcedUpdate)
{
    if (m_Zfar != _far)
    {
        m_Zfar = _far;
        UI->Resize(bForcedUpdate);
    }
}

void CUI_Camera::SetViewport(float _near, float _far, float _fov)
{
    if (m_Znear != _near)
    {
        m_Znear = _near;
        UI->Resize();
    }
    if (m_Zfar != _far)
    {
        m_Zfar = _far;
        UI->Resize();
    }
    if (EDevice.fFOV != _fov)
    {
        EDevice.fFOV = _fov;
        UI->Resize();
    }
}

void CUI_Camera::SetSensitivity(float sm, float sr)
{
    m_SM = 0.2f * (sm * sm);
    m_SR = 0.02f * (sr * sr);
}

static const Fvector down_dir = {0.f, -1.f, 0.f};

void CUI_Camera::Update(float dt)
{
    // The shown camera catches up with the mouse
    {
        float *view = &m_ViewHPB.x;
        const float *goal = &m_HPB.x;
        float left = 0.f;
        for (int i = 0; i < 3; ++i)
        {
            float difference = goal[i] - view[i];
            while (difference > PI)
                difference -= PI_MUL_2;
            while (difference < -PI)
                difference += PI_MUL_2;
            view[i] = goal[i] - difference;
            left = _max(left, _abs(difference));
        }
        const float distance = m_Position.distance_to(m_Target);
        left = _max(left, _max(m_ViewPosition.distance_to(m_Position), m_ViewTarget.distance_to(m_Target)) * 0.05f);
        left = _max(left, _abs(m_ViewDistance - distance) * 0.05f);
        if (left > 0.f)
        {
            const float k = left < 0.0002f ? 1.f : 1.f - expf(-_min(dt, 0.1f) * 30.f);
            m_ViewHPB.lerp(Fvector(m_ViewHPB), m_HPB, k);
            m_ViewPosition.lerp(Fvector(m_ViewPosition), m_Position, k);
            m_ViewTarget.lerp(Fvector(m_ViewTarget), m_Target, k);
            m_ViewDistance += (distance - m_ViewDistance) * k;
            BuildView();
            UI->RedrawScene();
        }
    }
    if (m_FlyTime < 1.f)
    {
        m_FlyTime = _min(1.f, m_FlyTime + _min(dt, 0.05f) * ImGui::GetStyle().MotionSpeed / 0.38f);
        const float t = m_FlyTime < 0.5f ? 4.f * m_FlyTime * m_FlyTime * m_FlyTime : 1.f - powf(2.f - 2.f * m_FlyTime, 3.f) * 0.5f;
        m_HPB.lerp(m_FlyHPB[0], m_FlyHPB[1], t);
        m_Position.lerp(m_FlyPosition[0], m_FlyPosition[1], t);
        BuildCamera();
        UI->RedrawScene();
    }
    if (m_bMoving)
    {
        BOOL bLeftDn = m_Shift & ssLeft;
        BOOL bRightDn = m_Shift & ssRight;
        if (!m_bMiddleMoving && (m_Style == csFreeFly) && (bLeftDn || bRightDn) && !(bLeftDn && bRightDn))
        {
            Fvector vmove;
            vmove.set(m_CamMat.k);
            vmove.mul(m_FlySpeed * dt);
            if (bLeftDn)
                m_Position.add(vmove);
            else if (bRightDn)
                m_Position.sub(vmove);

            if (m_Shift & ssCtrl)
            {
                float dist = UI->ZFar();
                if (Tools->RayPick(m_Position, down_dir, dist)) // UI->R PickGround(pos,m_Position,dir,-1))
                    m_Position.y = m_Position.y + down_dir.y * dist + m_FlyAltitude;
                else
                    m_Position.y = m_FlyAltitude;
            }

            UI->RedrawScene();
        }
        m_Glide = true;
        BuildCamera();
    }
}

void CUI_Camera::Pan(float dx, float dz)
{
    m_Glide = true;
    Fvector vmove;
    vmove.set(m_CamMat.k);
    vmove.y = 0;
    vmove.normalize_safe();
    vmove.mul(dz * -m_SM);
    m_Position.add(vmove);

    vmove.set(m_CamMat.i);
    vmove.y = 0;
    vmove.normalize_safe();
    vmove.mul(dx * m_SM);
    m_Position.add(vmove);

    BuildCamera();
}

void CUI_Camera::Scale(float dy)
{
    m_Glide = true;
    Fvector vmove;
    vmove.set(0.f, dy, 0.f);
    vmove.y *= -m_SM;
    m_Position.add(vmove);

    BuildCamera();
}

void CUI_Camera::Rotate(float dx, float dy)
{
    m_Glide = true;
    m_HPB.x -= m_SR * dx;
    m_HPB.y -= m_SR * dy * EDevice.fASPECT;

    BuildCamera();
}

void CUI_Camera::PanScreen(float dx, float dy)
{
    m_Glide = true;
    Fvector movement;
    movement.mul(m_CamMat.i, -dx * m_SM);
    movement.mad(movement, m_CamMat.j, dy * m_SM);
    m_Position.add(movement);
    m_Target.add(movement);
    BuildCamera();
}

void CUI_Camera::Zoom(float steps)
{
    if (steps == 0.f)
        return;
    StopFly();

    if (m_Style == cs3DArcBall)
    {
        const float min_distance = _max(m_Znear, 0.01f);
        const float distance = _max(m_Position.distance_to(m_Target), min_distance);
        const float new_distance = _max(min_distance, distance * expf(-steps * 0.15f));
        m_Position.mad(m_Target, m_CamMat.k, -new_distance);
    }
    else
    {
        m_Position.mad(m_Position, m_CamMat.k, steps * m_SM * 10.f);
    }
    m_Glide = true;
    BuildCamera();
    UI->RedrawScene();
}

bool CUI_Camera::MoveStart(TShiftState Shift)
{
    if (Shift & (ssShift | ssMiddle))
    {
        if (!m_bMoving)
        {
            StopFly();
            ShowCursor(FALSE);
            UI->IR_GetMousePosScreen(m_StartPos);
            m_bMoving = true;
            m_bMiddleMoving = !!(Shift & ssMiddle);
        }
        m_Shift = Shift;
        return true;
    }
    m_Shift = Shift;
    return false;
}

bool CUI_Camera::MoveEnd(TShiftState Shift)
{
    m_Shift = Shift;
    if (m_bMoving && (m_bMiddleMoving ? !(Shift & ssMiddle) : (!(Shift & ssShift) || !(Shift & (ssLeft | ssRight)))))
    {
        SetCursorPos(m_StartPos.x, m_StartPos.y);
        ShowCursor(TRUE);
        m_bMoving = false;
        m_bMiddleMoving = false;
        return true;
    }
    return false;
}

bool CUI_Camera::Process(TShiftState Shift, int dx, int dy)
{
    if (m_bMoving)
    {
        m_Shift = Shift;
        // camera move
        if (dx || dy)
        {
            SetCursorPos(m_StartPos.x, m_StartPos.y);
            if (m_bMiddleMoving)
            {
                if (m_Shift & ssShift)
                    PanScreen(float(dx), float(dy));
                else
                    Rotate(float(dx), float(dy));
            }
            else switch (m_Style)
            {
            case csPlaneMove:
                if ((m_Shift & ssLeft) && (m_Shift & ssRight))
                {
                    Rotate(dx, dy);
                }
                else if (m_Shift & ssLeft)
                {
                    Pan(dx, dy);
                }
                else if (m_Shift & ssRight)
                {
                    Scale(dy);
                }
                break;
            case csFreeFly:
                if ((m_Shift & ssLeft) || (m_Shift & ssRight))
                    Rotate(dx, dy);
                //                if (Shift&ssLeft)) Rotate (d.x,d.y);
                //                else if (Shift&ssRight)) Scale(d.y);
                break;
            case cs3DArcBall:
                ArcBall(m_Shift, dx, dy);
                break;
            }
            UI->RedrawScene();
        }
        return true;
    }
    return false;
}

bool CUI_Camera::KeyDown(WORD Key, TShiftState Shift)
{
    if (m_bMoving)
    {
        switch (Key)
        {
        case VK_CONTROL:
            m_Shift = ssCtrl | m_Shift;
            break;
        default:
            return false;
        }
        return true;
    }
    return false;
}

bool CUI_Camera::KeyUp(WORD Key, TShiftState Shift)
{
    if (m_bMoving)
    {
        switch (Key)
        {
        case VK_SHIFT:
            m_Shift = ~ssShift & m_Shift;
            MoveEnd(m_Shift);
            break;
        case VK_CONTROL:
            m_Shift = ~ssCtrl & m_Shift;
            break;
        default:
            return false;
        }
        return true;
    }
    return false;
}

void CUI_Camera::MouseRayFromPoint(Fvector &start, Fvector &direction, const Ivector2 &point)
{
    int halfwidth = UI->GetRenderWidth() * 0.5f / EDevice.m_ScreenQuality;
    int halfheight = UI->GetRenderHeight() * 0.5f / EDevice.m_ScreenQuality;

    if (!halfwidth || !halfheight)
        return;

    Ivector2 point2;
    point2.set(point.x - halfwidth, halfheight - point.y);

    start.set(m_CamMat.c);

    float size_y = m_Znear * tan(deg2rad(EDevice.fFOV) * 0.5f);
    float size_x = size_y / EDevice.fASPECT;

    float r_pt = float(point2.x) * size_x / (float)halfwidth;
    float u_pt = float(point2.y) * size_y / (float)halfheight;

    direction.mul(m_CamMat.k, m_Znear);
    direction.mad(direction, m_CamMat.j, u_pt);
    direction.mad(direction, m_CamMat.i, r_pt);
    direction.normalize();
}

void CUI_Camera::ZoomExtents(const Fbox &bb)
{
    const Fvector start = m_Position;
    Fvector C, D;
    float R, H1, H2;
    bb.getsphere(C, R);
    D.mul(m_CamMat.k, -1);
    H1 = R / sinf(deg2rad(EDevice.fFOV) * 0.5f);
    H2 = R / sinf(deg2rad(EDevice.fFOV) * 0.5f / EDevice.fASPECT);
    m_Position.mad(C, D, _max(H1, H2));
    m_Target.set(C);

    BuildCamera();
    const Fvector end = m_Position;
    m_Position.set(start);
    FlyTo(m_HPB, end);
    /*
        eye_k - фокусное расстояние, eye_k=eye_width/2
        camera.alfa:=0;
         camera.beta:=-30*pi/180;
         camera.gama:=0;
         s:=(maxx-minx)*eye_k/eye_width*0.5*0.5;
         camera.posx:=(maxx+minx)/2;
         camera.posy:=maxy+s*tan(30*pi/180);
         camera.posz:=minz-s;
    */
}

void CUI_Camera::ArcBall(TShiftState Shift, float dx, float dy)
{
    m_Glide = true;
    float dist = m_Position.distance_to(m_Target);
    if (Shift & ssAlt)
    {
        if (Shift & ssLeft)
        {
            Fvector vmove;
            vmove.set(m_CamMat.k);
            vmove.y = 0;
            vmove.normalize_safe();
            vmove.mul(dy * -m_SM);
            m_Target.add(vmove);

            vmove.set(m_CamMat.i);
            vmove.y = 0;
            vmove.normalize_safe();
            vmove.mul(dx * m_SM);
            m_Target.add(vmove);
        }
        else if (Shift & ssRight)
        {
            Fvector vmove;
            vmove.set(0.f, dy, 0.f);
            vmove.y *= -m_SM;
            m_Target.add(vmove);
        }
    }
    else
    {
        if (Shift & ssRight)
        {
            dist -= dx * m_SM;
        }
        else if (Shift & ssLeft)
        {
            m_HPB.x -= m_SR * dx;
            m_HPB.y -= m_SR * dy * EDevice.fASPECT;
        }
    }

    Fvector D;
    D.setHP(m_HPB.x, m_HPB.y);

    m_Position.mul(D, -dist);
    m_Position.add(m_Target);

    BuildCamera();
}
