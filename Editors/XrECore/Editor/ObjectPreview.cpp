#include "stdafx.h"
#pragma hdrstop

#include "ObjectPreview.h"
#include "EditObject.h"
#include "EditMesh.h"
#include "Library.h"
#include "d3dutils.h"
#include "ui_main.h"
#include "../../../XrRender/Public/RenderVisual.h"
#include "../../../XrRender/Public/ParticleCustom.h"
#include "../../../XrRender/Public/Kinematics.h"
#include "SkeletonAnimated.h"
#include "../../../XrEngine/vis_common.h"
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

// A library object as a drawable: occluders are shown as ordinary geometry
struct SEditableDrawable : public CPreviewDrawable
{
    CEditableObject *object;
    explicit SEditableDrawable(CEditableObject *o) : object(o) {}
    virtual bool GetBox(Fbox &box)
    {
        box = object->GetBox();
        return box.is_valid();
    }
    virtual void Draw(const Fmatrix &world, int priority, bool strict)
    {
        const Flags32 flags = object->m_objectFlags;
        object->m_objectFlags.set(CEditableObject::eoHOM | CEditableObject::eoSoundOccluder, FALSE);
        object->Render(world, priority, strict);
        object->m_objectFlags = flags;
    }
    virtual void DrawEdges(const Fmatrix &world) { object->RenderEdge(world, 0, 0, 0xFFB0B0B0); }
};

namespace
{
// A model of the game is created and posed under a structured exception guard: a broken file must not take
// the editor down. No C++ objects live here, __try can't unwind them.
IRenderVisual *CreateModelGuarded(LPCSTR name)
{
    IRenderVisual *visual = nullptr;
    __try
    {
        visual = ::Render->model_Create(name);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        visual = nullptr;
    }
    return visual;
}

// Runs a piece of work that touches a model of the game; false when it crashed
bool RunGuarded(void (*work)(void *), void *context)
{
    __try
    {
        work(context);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

struct SPoseWork
{
    IRenderVisual *visual;
    LPCSTR motion; // null: the static pose
    float dt;
    bool restart;
};

// The first cycle whose name looks like standing still, or the first cycle at all
MotionID RestMotion(CKinematicsAnimated *animated)
{
    static const char *names[] = {"idle", "stand_idle_0", "norm_idle_0", "idle_0", "stand_idle", "norm_torso_0_idle_1", "bind_pose"};
    for (const char *name : names)
    {
        const MotionID id = animated->ID_Cycle_Safe(name);
        if (id.valid())
            return id;
    }
    MotionID any;
    for (u16 slot = 0; slot < animated->LL_MotionsSlotCount() && !any.valid(); ++slot)
        if (accel_map *motions = animated->LL_Motions(slot))
            for (auto it = motions->begin(); it != motions->end() && !any.valid(); ++it)
                any = animated->ID_Cycle_Safe(it->first);
    return any;
}

void PoseWork(void *context)
{
    SPoseWork &work = *(SPoseWork *)context;
    IKinematics *kinematics = PKinematics(work.visual);
    if (!kinematics)
        return;
    if (CKinematicsAnimated *animated = PKinematicsAnimated(work.visual))
    {
        if (work.restart)
        {
            const MotionID id = work.motion ? animated->ID_Cycle_Safe(work.motion) : RestMotion(animated);
            if (id.valid())
                animated->PlayCycle(id, FALSE);
            animated->LL_UpdateTracks(0.f, true, false);
        }
        else if (work.dt > 0.f)
            animated->LL_UpdateTracks(work.dt, false, false);
    }
    // Skeletons are drawn with their bones: without them the matrices are garbage
    kinematics->CalculateBones(TRUE);
}

bool RenderModelGuarded(IRenderVisual *visual, const Fmatrix &world, int priority, bool strict)
{
    __try
    {
        ::Render->model_Render(visual, world, priority, strict, 1.f);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}
}

bool CPreviewVisual::Set(EKind kind, LPCSTR name)
{
    if (Is(kind, name))
        return !!m_Visual;
    Clear();
    if (!name || !name[0])
        return false;
    m_Name = name;
    m_Kind = kind;
    try
    {
        xrEditorOperationScope recovery;
        if (kind == vkModel)
        {
            // A missing model is a fatal error of the render: look for the file first
            string_path file;
            xr_strcpy(file, name);
            if (!strext(file) || _stricmp(strext(file), ".ogf"))
                xr_strcat(file, ".ogf");
            if (FS.exist(_game_meshes_, file))
                m_Visual = CreateModelGuarded(name);
            // A skeleton stands in the first frame of its idle
            if (m_Visual && !Pose(nullptr, 0.f))
            {
                ::Render->model_Delete(m_Visual, TRUE);
                m_Visual = nullptr;
            }
            if (!m_Visual)
                Msg("! Preview: model [%s] can't be loaded", name);
        }
        else
        {
            m_Visual = ::Render->model_CreateParticles(name);
            if (IParticleCustom *particles = m_Visual ? dynamic_cast<IParticleCustom *>(m_Visual) : nullptr)
            {
                particles->UpdateParent(Fidentity, Fvector().set(0, 0, 0), FALSE);
                particles->Play();
                // A moment when the effect is well under way
                for (int i = 0; i < 40; ++i)
                    particles->OnFrame(33);
            }
        }
    }
    catch (const xrEditorOperationError &error)
    {
        Msg("! Preview: [%s] is not loaded: %s", name, error.details);
        m_Visual = nullptr;
    }
    return !!m_Visual;
}

void CPreviewVisual::Clear()
{
    if (m_Visual)
        ::Render->model_Delete(m_Visual, TRUE);
    m_Visual = nullptr;
    m_Name.clear();
    m_Motion.clear();
    m_HasBox = false;
}

bool CPreviewVisual::Pose(LPCSTR motion, float dt)
{
    SPoseWork work = {m_Visual, motion, dt, dt <= 0.f};
    if (!m_Visual || RunGuarded(PoseWork, &work))
        return true;
    Msg("! Preview: skeleton of [%s] can't be posed", m_Name.c_str());
    return false;
}

void CPreviewVisual::Motions(xr_vector<shared_str> &names) const
{
    names.clear();
    CKinematicsAnimated *animated = m_Visual ? PKinematicsAnimated(m_Visual) : nullptr;
    if (!animated)
        return;
    for (u16 slot = 0; slot < animated->LL_MotionsSlotCount(); ++slot)
        if (accel_map *motions = animated->LL_Motions(slot))
            for (auto it = motions->begin(); it != motions->end(); ++it)
                if (animated->ID_Cycle_Safe(it->first).valid() && std::find(names.begin(), names.end(), it->first) == names.end())
                    names.push_back(it->first);
    std::sort(names.begin(), names.end(), [](const shared_str &a, const shared_str &b) { return xr_strcmp(a, b) < 0; });
}

bool CPreviewVisual::PlayMotion(LPCSTR name)
{
    m_Motion = name ? name : "";
    if (!Pose(name, 0.f))
    {
        m_Visual = nullptr;
        return false;
    }
    return true;
}

void CPreviewVisual::Update(float dt)
{
    // A chosen motion plays on
    if (m_Visual && m_Kind == vkModel && !m_Motion.empty() && !Pose(m_Motion.c_str(), _max(dt, 0.0001f)))
        m_Visual = nullptr;
    IParticleCustom *particles = m_Visual && m_Kind == vkParticles ? dynamic_cast<IParticleCustom *>(m_Visual) : nullptr;
    if (!particles)
        return;
    if (!particles->IsPlaying())
        particles->Play();
    particles->OnFrame(u32(_max(1.f, dt * 1000.f)));
}

bool CPreviewVisual::GetBox(Fbox &box)
{
    if (!m_Visual)
        return false;
    if (!m_HasBox || m_Kind == vkParticles)
    {
        Fbox current;
        current.set(m_Visual->getVisData().box);
        if (current.is_valid())
        {
            if (m_HasBox)
                m_Box.merge(current);
            else
                m_Box.set(current);
            m_HasBox = true;
        }
    }
    if (m_HasBox)
        box.set(m_Box);
    else
        box.set(-.5f, -.5f, -.5f, .5f, .5f, .5f); // an effect without particles yet: a small box around its place
    return true;
}

void CPreviewVisual::Draw(const Fmatrix &world, int priority, bool strict)
{
    if (m_Visual && !RenderModelGuarded(m_Visual, world, priority, strict))
    {
        // It crashed once, it will crash again: the preview shows nothing from now on
        Msg("! Preview: [%s] can't be drawn", m_Name.c_str());
        m_Visual = nullptr;
    }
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
    // The same look as the grid of the viewport: thin lines fading away from the object, colored axes
    const int count = iFloor(ObjectRadius * 2.4f / cell);
    const float radius = float(count) * cell;
    if (count <= 0 || radius <= EPS_L)
        return;
    const int segments = 12;
    xr_vector<FVF::L> vertices;
    const auto alphaAt = [&](float x, float z) {
        const float f = 1.f - clampr(_sqrt(x * x + z * z) / radius, 0.f, 1.f);
        return f * f * (3.f - 2.f * f);
    };
    const auto add = [&](bool alongZ, float offset, u32 rgb, float alpha) {
        for (int k = 0; k < segments; ++k)
        {
            const float a = -radius + 2.f * radius * float(k) / float(segments), b = -radius + 2.f * radius * float(k + 1) / float(segments);
            FVF::L p0, p1;
            p0.p.set(alongZ ? offset : a, floor, alongZ ? a : offset);
            p1.p.set(alongZ ? offset : b, floor, alongZ ? b : offset);
            p0.color = (u32(alpha * alphaAt(p0.p.x, p0.p.z) * 255.f) << 24) | rgb;
            p1.color = (u32(alpha * alphaAt(p1.p.x, p1.p.z) * 255.f) << 24) | rgb;
            vertices.push_back(p0);
            vertices.push_back(p1);
        }
    };
    for (int i = -count; i <= count; ++i)
    {
        if (!i)
            continue;
        const float alpha = i % 5 ? 0.22f : 0.42f;
        add(true, float(i) * cell, 0xFFFFFF, alpha);
        add(false, float(i) * cell, 0xFFFFFF, alpha);
    }
    add(false, 0.f, 0xF0505C, 0.8f);
    add(true, 0.f, 0x4592FC, 0.8f);
    _VertexStream *stream = &RCache.Vertex;
    u32 base;
    FVF::L *pv = (FVF::L *)stream->Lock(u32(vertices.size()), DU_impl.vs_L->vb_stride, base);
    for (const FVF::L &v : vertices)
        (pv++)->set(v);
    stream->Unlock(u32(vertices.size()), DU_impl.vs_L->vb_stride);
    RCache.set_xform_world(Fidentity);
    EDevice.SetShader(EDevice.m_SelectionShader);
    EDevice.SetRS(D3DRS_TEXTUREFACTOR, 0xFFFFFFFF);
    EDevice.SetRS(D3DRS_CULLMODE, D3DCULL_NONE);
    EDevice.DP(D3DPT_LINELIST, DU_impl.vs_L, base, u32(vertices.size() / 2));
    EDevice.SetRS(D3DRS_CULLMODE, D3DCULL_CCW);
}

bool CObjectPreview::Render(CEditableObject *object, u32 width, u32 height, const SCamera &camera, const SOptions &options)
{
    if (!object)
        return false;
    SEditableDrawable drawable(object);
    return Render(&drawable, width, height, camera, options);
}

bool CObjectPreview::Render(CPreviewDrawable *drawable, u32 width, u32 height, const SCamera &camera, const SOptions &options)
{
    if (!drawable || !width || !height)
        return false;
    Fbox box;
    if (!drawable->GetBox(box) || !box.is_valid() || !CreateTargets(width, height))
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

        try
        {
            xrEditorOperationScope recovery;
            for (int priority = 0; priority < 4; ++priority)
            {
                drawable->Draw(world, priority, false);
                drawable->Draw(world, priority, true);
            }

            m_Effects.Settings.sunAzimuth = rad2deg(camera.yaw + options.lightYaw);
            m_Effects.Settings.sunElevation = rad2deg(options.lightPitch);
            m_Effects.Settings.transparent = options.transparent;
            m_Effects.Settings.background = options.background;
            if (m_Effects.Begin(m_Depth, width, height, D3DFMT_A8R8G8B8))
                m_Effects.Apply(color, depth, m_Color);

            if (options.wireframe)
                drawable->DrawEdges(world);
            if (options.grid)
                DrawGrid(-half.y, scale);
        }
        catch (const xrEditorOperationError &error)
        {
            Msg("! Preview: can't be rendered: %s", error.details);
            result = false;
        }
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

IDirect3DTexture9 *CObjectPreview::LoadImage(LPCSTR path, u32 &width, u32 &height)
{
    IDirect3DTexture9 *texture = nullptr;
    D3DXIMAGE_INFO info;
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES ||
        FAILED(D3DXCreateTextureFromFileExA(HW.pDevice, path, D3DX_DEFAULT_NONPOW2, D3DX_DEFAULT_NONPOW2, 1, 0, D3DFMT_A8R8G8B8,
            D3DPOOL_MANAGED, D3DX_DEFAULT, D3DX_DEFAULT, 0, &info, nullptr, &texture)))
        return nullptr;
    width = info.Width;
    height = info.Height;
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
