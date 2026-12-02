#include "stdafx.h"
#pragma hdrstop

#include "ObjectPreview.h"
#include "EditObject.h"
#include "EditMesh.h"
#include "Library.h"
#include "d3dutils.h"
#include "ui_main.h"
#include <algorithm>

namespace
{
const D3DFORMAT DepthFormat = (D3DFORMAT)MAKEFOURCC('I', 'N', 'T', 'Z');
const float FieldOfView = 0.6f;
// Objects are scaled to the same size, so the effects look alike on a bolt and on a factory
const float ObjectRadius = 5.f;

xr_vector<CObjectPreview *> &Previews()
{
    static xr_vector<CObjectPreview *> list;
    return list;
}

// Everything the preview changes in the device and in the editor
struct SStateGuard
{
    Fmatrix view, project, full;
    Flags32 deviceFlags, objectFlags;
    Fvector cameraPosition;

    SStateGuard()
        : view(EDevice.mView), project(EDevice.mProject), full(EDevice.mFullTransform), deviceFlags(psDeviceFlags),
          objectFlags(EPrefs->object_flags), cameraPosition(EDevice.vCameraPosition)
    {
    }
    ~SStateGuard()
    {
        psDeviceFlags = deviceFlags;
        EPrefs->object_flags = objectFlags;
        EDevice.mView = view;
        EDevice.mProject = project;
        EDevice.mFullTransform = full;
        EDevice.vCameraPosition = cameraPosition;
        RCache.set_xform_view(view);
        RCache.set_xform_project(project);
        RCache.set_xform_world(Fidentity);
        ::Render->ViewBase.CreateFromMatrix(full, FRUSTUM_P_ALL);
        RCache.set_RT(HW.pBaseRT);
        RCache.set_ZB(HW.pBaseZB);
    }
};
}

bool CPreviewObject::Set(LPCSTR name)
{
    if (Is(name))
        return !!m_Object;
    Clear();
    if (!name || !name[0])
        return false;
    m_Name = name;
    m_WasLoaded = Lib.IsObjectLoaded(name);
    try
    {
        xrEditorOperationScope recovery;
        m_Object = Lib.CreateEditObject(name);
    }
    catch (const xrEditorOperationError &error)
    {
        Msg("! Preview: object '%s' can't be loaded: %s", name, error.details);
        m_Object = nullptr;
    }
    return !!m_Object;
}

void CPreviewObject::Clear()
{
    if (m_Object)
    {
        Lib.RemoveEditObject(m_Object);
        if (!m_WasLoaded)
            Lib.UnloadUnused(m_Name.c_str());
    }
    m_Object = nullptr;
    m_Name.clear();
}

CObjectPreview::CObjectPreview() : m_Color(nullptr), m_Depth(nullptr), m_Width(0), m_Height(0)
{
    CViewportEffects::SSettings &s = m_Effects.Settings;
    s.shadows = false;
    s.sky = false;
    s.haze = 0.f;
    s.sunIntensity = 0.85f;
    s.ambientIntensity = 1.35f;
    s.exposure = 1.35f;
    s.aoRadius = 1.1f;
    s.sharpness = 0.2f;
    Previews().push_back(this);
}

CObjectPreview::~CObjectPreview()
{
    Destroy();
    xr_vector<CObjectPreview *> &list = Previews();
    list.erase(std::remove(list.begin(), list.end(), this), list.end());
}

void CObjectPreview::DestroyDeviceObjects()
{
    for (CObjectPreview *preview : Previews())
        preview->Destroy();
}

void CObjectPreview::Destroy()
{
    m_Effects.DestroyDevice();
    _RELEASE(m_Color);
    _RELEASE(m_Depth);
    m_Width = m_Height = 0;
}

bool CObjectPreview::CreateTargets(u32 width, u32 height)
{
    if (m_Color && m_Depth && m_Width == width && m_Height == height)
        return true;
    _RELEASE(m_Color);
    _RELEASE(m_Depth);
    m_Width = width;
    m_Height = height;
    if (FAILED(HW.pDevice->CreateTexture(width, height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &m_Color, nullptr)) ||
        FAILED(HW.pDevice->CreateTexture(width, height, 1, D3DUSAGE_DEPTHSTENCIL, DepthFormat, D3DPOOL_DEFAULT, &m_Depth, nullptr)))
    {
        _RELEASE(m_Color);
        _RELEASE(m_Depth);
        m_Width = m_Height = 0;
        return false;
    }
    return true;
}

void CObjectPreview::DrawGrid(float floor, float unit)
{
    // Cells of 1 m, 10 m, 0.1 m..., whichever fits the object
    float cell = unit;
    while (cell < ObjectRadius * 0.12f)
        cell *= 10.f;
    while (cell > ObjectRadius * 1.2f)
        cell *= 0.1f;
    const int count = iFloor(ObjectRadius * 2.4f / cell);
    xr_vector<Fvector> lines;
    for (int i = -count; i <= count; ++i)
    {
        const float a = float(i) * cell, b = float(count) * cell;
        lines.push_back(Fvector().set(a, floor, -b));
        lines.push_back(Fvector().set(a, floor, b));
        lines.push_back(Fvector().set(-b, floor, a));
        lines.push_back(Fvector().set(b, floor, a));
    }
    if (lines.empty())
        return;
    RCache.set_xform_world(Fidentity);
    EDevice.SetShader(EDevice.m_WireShader);
    DU_impl.DrawPrimitiveL(D3DPT_LINELIST, u32(lines.size() / 2), &lines.front(), int(lines.size()), 0xFF6A6A6A, FALSE, FALSE);
}

bool CObjectPreview::Render(CEditableObject *object, u32 width, u32 height, const SCamera &camera, const SOptions &options)
{
    if (!object || !width || !height)
        return false;
    const Fbox box = object->GetBox();
    if (!box.is_valid() || !CreateTargets(width, height))
        return false;
    Fvector center, half;
    box.getcenter(center);
    box.getradius(half);
    const float radius = half.magnitude();
    if (!_valid(radius) || radius < EPS_S)
        return false;

    const float scale = ObjectRadius / radius;
    half.mul(scale);
    Fmatrix world;
    world.scale(scale, scale, scale);
    world.c.set(-center.x * scale, -center.y * scale, -center.z * scale);

    // The distance does not depend on yaw, otherwise a rotating object would pulse
    const float aspect = float(width) / float(height);
    const float tanY = tanf(FieldOfView * 0.5f), tanX = tanY * aspect;
    const float horizontal = _sqrt(half.x * half.x + half.z * half.z);
    const float sp = _abs(_sin(camera.pitch)), cp = _abs(_cos(camera.pitch));
    const float extentY = half.y * cp + horizontal * sp;
    const float extentZ = horizontal * cp + half.y * sp;
    const float fit = (_max(horizontal / tanX, extentY / tanY) * 1.04f + extentZ * 0.6f) * camera.zoom;

    Fvector back, position, direction, up, right, target;
    back.set(_sin(camera.yaw) * _cos(camera.pitch), _sin(camera.pitch), _cos(camera.yaw) * _cos(camera.pitch));
    direction.invert(back);
    up.set(0, 1, 0);
    right.crossproduct(up, direction).normalize_safe();
    up.crossproduct(direction, right);
    target.set(0, 0, 0);
    target.mad(right, camera.panX * fit * tanY);
    target.mad(up, camera.panY * fit * tanY);
    position.mad(target, back, fit);

    IDirect3DSurface9 *color = nullptr, *depth = nullptr;
    m_Color->GetSurfaceLevel(0, &color);
    m_Depth->GetSurfaceLevel(0, &depth);
    bool result = color && depth;
    if (result)
    {
        SStateGuard guard;
        EDevice.mView.build_camera_dir(position, direction, Fvector().set(0, 1, 0));
        const float nearPlane = _max(fit * 0.02f, 0.05f);
        EDevice.mProject.build_projection(FieldOfView, 1.f / aspect, nearPlane, fit + ObjectRadius * 8.f);
        EDevice.mFullTransform.mul(EDevice.mProject, EDevice.mView);
        EDevice.vCameraPosition = position;
        psDeviceFlags.set(rsEdgedFaces | rsLighting | rsFog, FALSE);
        EPrefs->object_flags.set(epoDrawLOD, FALSE);

        RCache.set_RT(color);
        RCache.set_ZB(depth);
        RCache.set_xform_view(EDevice.mView);
        RCache.set_xform_project(EDevice.mProject);
        ::Render->ViewBase.CreateFromMatrix(EDevice.mFullTransform, FRUSTUM_P_ALL);
        CHK_DX(HW.pDevice->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, options.background & 0x00FFFFFF, 1.f, 0));

        const float fogStart = 10000.f, fogEnd = 20000.f;
        EDevice.SetRS(D3DRS_FOGSTART, *(const DWORD *)&fogStart);
        EDevice.SetRS(D3DRS_FOGEND, *(const DWORD *)&fogEnd);
        EDevice.SetRS(D3DRS_FILLMODE, D3DFILL_SOLID);
        EDevice.SetRS(D3DRS_AMBIENT, 0xFFFFFFFF);
        EDevice.SetRS(D3DRS_TEXTUREFACTOR, 0xFFFFFFFF);
        EDevice.ResetMaterial();

        // Occluders are shown as ordinary geometry
        const Flags32 objectFlags = object->m_objectFlags;
        object->m_objectFlags.set(CEditableObject::eoHOM | CEditableObject::eoSoundOccluder, FALSE);
        try
        {
            xrEditorOperationScope recovery;
            for (int priority = 0; priority < 4; ++priority)
            {
                object->Render(world, priority, false);
                object->Render(world, priority, true);
            }

            m_Effects.Settings.sunAzimuth = rad2deg(camera.yaw + options.lightYaw);
            m_Effects.Settings.sunElevation = rad2deg(options.lightPitch);
            m_Effects.Settings.transparent = options.transparent;
            m_Effects.Settings.background = options.background;
            if (m_Effects.Begin(m_Depth, width, height, D3DFMT_A8R8G8B8))
                m_Effects.Apply(color, depth);

            if (options.wireframe)
                object->RenderEdge(world, 0, 0, 0xFFB0B0B0);
            if (options.grid)
                DrawGrid(-half.y, scale);
        }
        catch (const xrEditorOperationError &error)
        {
            Msg("! Preview: object '%s' can't be rendered: %s", object->GetName(), error.details);
            result = false;
        }
        object->m_objectFlags = objectFlags;
        EDevice.SetRS(D3DRS_FILLMODE, D3DFILL_SOLID);
    }
    _RELEASE(color);
    _RELEASE(depth);
    return result;
}

bool CObjectPreview::Read(u32 size, xr_vector<u32> &pixels)
{
    if (!m_Color || !size || m_Width != m_Height || m_Width % size)
        return false;
    const u32 factor = m_Width / size;
    IDirect3DSurface9 *source = nullptr, *memory = nullptr;
    D3DLOCKED_RECT rect;
    bool result = SUCCEEDED(m_Color->GetSurfaceLevel(0, &source)) &&
        SUCCEEDED(HW.pDevice->CreateOffscreenPlainSurface(m_Width, m_Height, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &memory, nullptr)) &&
        SUCCEEDED(HW.pDevice->GetRenderTargetData(source, memory)) && SUCCEEDED(memory->LockRect(&rect, nullptr, D3DLOCK_READONLY));
    if (result)
    {
        pixels.resize(size * size);
        for (u32 y = 0; y < size; ++y)
            for (u32 x = 0; x < size; ++x)
            {
                // Background must not leak into the edges
                u32 r = 0, g = 0, b = 0, a = 0;
                for (u32 j = 0; j < factor; ++j)
                {
                    const u32 *row = (const u32 *)((const u8 *)rect.pBits + size_t(rect.Pitch) * (y * factor + j)) + x * factor;
                    for (u32 i = 0; i < factor; ++i)
                    {
                        const u32 c = row[i], w = c >> 24;
                        r += ((c >> 16) & 0xFF) * w;
                        g += ((c >> 8) & 0xFF) * w;
                        b += (c & 0xFF) * w;
                        a += w;
                    }
                }
                pixels[y * size + x] = a ? D3DCOLOR_ARGB(a / (factor * factor), r / a, g / a, b / a) : 0;
            }
        memory->UnlockRect();
    }
    _RELEASE(memory);
    _RELEASE(source);
    return result;
}

IDirect3DTexture9 *CObjectPreview::CreatePicture(u32 size, const xr_vector<u32> &pixels)
{
    IDirect3DTexture9 *texture = nullptr;
    D3DLOCKED_RECT rect;
    if (pixels.size() != size * size ||
        FAILED(HW.pDevice->CreateTexture(size, size, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr)))
        return nullptr;
    if (FAILED(texture->LockRect(0, &rect, nullptr, 0)))
    {
        _RELEASE(texture);
        return nullptr;
    }
    for (u32 y = 0; y < size; ++y)
        CopyMemory((u8 *)rect.pBits + size_t(rect.Pitch) * y, &pixels[y * size], size * sizeof(u32));
    texture->UnlockRect(0);
    return texture;
}

IDirect3DTexture9 *CObjectPreview::LoadPicture(LPCSTR path, u32 size)
{
    IDirect3DTexture9 *texture = nullptr;
    if (!path[0] || GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
        return nullptr;
    if (FAILED(D3DXCreateTextureFromFileExA(HW.pDevice, path, size, size, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, D3DX_FILTER_NONE,
            D3DX_FILTER_NONE, 0, nullptr, nullptr, &texture)))
        return nullptr;
    return texture;
}

void CObjectPreview::SavePicture(LPCSTR path, IDirect3DTexture9 *texture)
{
    if (path[0] && texture)
        D3DXSaveTextureToFileA(path, D3DXIFF_PNG, texture, nullptr);
}
