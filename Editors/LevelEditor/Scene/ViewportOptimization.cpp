#include "stdafx.h"
#include "ViewportOptimization.h"
#include "../../XrECore/Editor/EditorInstancing.h"
#include <map>
#include <memory>
#include <unordered_map>

namespace ViewportOptimization
{
namespace
{
struct Query
{
    IDirect3DQuery9* gpu = nullptr;
    u64 epoch = 0, resultEpoch = 0;
    u32 lastSeen = 0, resultFrame = 0;
    bool pending = false, hidden = false;
    Fbox bounds = {};
    ~Query() { _RELEASE(gpu); }
};
struct Candidate
{
    CSceneObject* object;
    Fmatrix transform;
    Fbox bounds;
    bool batch, query, hidden;
    u8 drawn = 0;
};
struct Context
{
    std::unordered_map<CSceneObject*, std::unique_ptr<Query>> queries;
    xr_vector<Candidate> candidates;
    std::unordered_map<CSceneObject*, size_t> lookup;
    Fmatrix camera = {};
    u64 epoch = 1;
    u32 frame = 0, cursor = 0, settings = 0, width = 0, height = 0, stableFrames = 0;
    bool cameraValid = false, queryFailed = false, moving = false;
    std::unordered_map<CEditableObject*, bool> cullable;
};
std::map<EScene*, std::unique_ptr<Context>> contexts;
Context* active = nullptr;
bool instancing = true, occlusion = true;

void ResetDeviceResources()
{
    active = nullptr;
    contexts.clear();
    EditorInstancing::SetDeviceResetCallback(nullptr);
}

bool CanQuery(const Fbox& box)
{
    if (!box.is_valid() || box.contains(EDevice.vCameraPosition)) return false;
    // A clipped box cannot conservatively bound its contents in screen space.
    for (int i = 0; i < 8; ++i)
    {
        Fvector p; box.getpoint(i, p);
        const Fmatrix& m = EDevice.mFullTransform;
        const float z = p.x*m._13 + p.y*m._23 + p.z*m._33 + m._43;
        const float w = p.x*m._14 + p.y*m._24 + p.z*m._34 + m._44;
        if (z <= 0.001f || w <= 0.001f) return false;
    }
    return true;
}

HRESULT DrawBounds(const Fbox& box)
{
    Fvector vertices[8];
    for (int i = 0; i < 8; ++i) box.getpoint(i, vertices[i]);
    // Fbox::getpoint enumerates a bottom ring followed by the top ring.
    const u16 indices[] = {0,1,2,0,2,3,4,6,5,4,7,6,0,4,5,0,5,1,
        1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0};
    return HW.pDevice->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, 8, 12,
        indices, D3DFMT_INDEX16, vertices, sizeof(Fvector));
}
}

bool& InstancingEnabled() { return instancing; }
bool& OcclusionEnabled() { return occlusion; }

void Begin(EScene* scene)
{
    EditorInstancing::SetDeviceResetCallback(&ResetDeviceResources);
    auto& context = contexts[scene];
    if (!context) context.reset(new Context);
    active = context.get();
    ++active->frame;
    active->candidates.clear(); active->lookup.clear(); active->moving = false;
    const u32 settings = psDeviceFlags.get() ^ (EPrefs->object_flags.get() * 31u) ^
        (EDevice.dwFillMode << 24) ^ (EDevice.dwShadeMode << 28) ^ (UI->IsViewportEffectsPending() ? 0x80000000u : 0u);
    if (settings != active->settings) { ++active->epoch; active->cullable.clear(); active->settings = settings; }
    if (!active->cameraValid || active->width != EDevice.m_RenderWidth || active->height != EDevice.m_RenderHeight ||
        memcmp(&active->camera, &EDevice.mFullTransform, sizeof(Fmatrix)))
    {
        ++active->epoch; active->camera = EDevice.mFullTransform; active->cameraValid = true; active->stableFrames = 0;
        active->width = EDevice.m_RenderWidth; active->height = EDevice.m_RenderHeight;
    }
    else if (active->stableFrames < 2) ++active->stableFrames;
    // Queries only help a stable view. Avoid spending the budget while navigating.
    if (occlusion && active->stableFrames < 2) UI->RedrawScene();
    if (!occlusion || EDevice.dwFillMode != D3DFILL_SOLID || psDeviceFlags.is(rsEdgedFaces)) ++active->epoch;
    for (auto it = active->queries.begin(); it != active->queries.end();)
        if (active->frame - it->second->lastSeen > 120) it = active->queries.erase(it);
        else ++it;
}

void Offer(CCustomObject* object, bool ownerSelected, float ownerFade)
{
    if (!active) return;
    for (auto* owner = object->GetOwner(); owner; owner = owner->GetOwner())
    {
        ownerSelected = ownerSelected || owner->Selected();
        if (!owner->Visible() || owner->Visibility() < 0.9999f || owner->FClassID != OBJCLASS_GROUP) ownerFade = 0.f;
    }
    const bool selected = ownerSelected || object->Selected();
    const float fade = ownerFade * object->Visibility();
    if (object->HasMotion()) active->moving = true;
    if (auto* spawn = dynamic_cast<CSpawnPoint*>(object))
    {
        const auto& data = spawn->m_SpawnData;
        if ((data.m_Visual && data.m_Visual->visual && data.m_Visual->visual->dcast_PKinematics()) ||
            (data.m_Motion && data.m_Motion->animator && data.m_Motion->animator->IsPlaying()) ||
            (selected && !data.m_VisualHelpers.empty())) active->moving = true;
    }
    if (auto* particles = dynamic_cast<EParticlesObject*>(object))
        if (particles->GetParticles() && (particles->GetParticles()->IsPlaying() || particles->GetParticles()->ParticlesCount()))
            active->moving = true;
    if (auto* group = dynamic_cast<CGroupObject*>(object))
    {
        ObjectList children; group->GetObjects(children);
        for (auto* child : children)
            if ((!LUI->IsInGame() || child->Visible()) && child->IsRender()) Offer(child, selected, fade);
        return;
    }
    auto* instance = dynamic_cast<CSceneObject*>(object);
    if (!instance || active->lookup.count(instance)) return;
    auto* reference = instance->GetReference();
    if (!reference) return;
    if (reference->IsSMotionActive() || reference->IsDynamic()) active->moving = true;
    Candidate candidate = {};
    candidate.object = instance;
    if (!instance->GetBox(candidate.bounds) || !candidate.bounds.is_valid()) return;
    instance->GetFullTransformToWorld(candidate.transform);
    const bool ordinary = !selected && fade >= 0.9999f && !object->HasMotion() &&
        (instance->IsStatic() || instance->IsMUStatic()) && !reference->IsSkeleton() &&
        !reference->m_objectFlags.is_any(CEditableObject::eoHOM | CEditableObject::eoSoundOccluder);
    candidate.batch = ordinary && !instance->HasSurfaceOverrides();
    candidate.query = ordinary && occlusion && !active->queryFailed && EDevice.dwFillMode == D3DFILL_SOLID &&
        !psDeviceFlags.is(rsEdgedFaces) && !instance->HasSurfaceOverrides() && CanQuery(candidate.bounds);
    auto old = active->queries.find(instance);
    if (old != active->queries.end())
    {
        Query& q = *old->second; q.lastSeen = active->frame;
        if (memcmp(&q.bounds, &candidate.bounds, sizeof(Fbox))) { q.hidden = false; q.resultEpoch = 0; q.epoch = 0; }
        if (q.pending)
        {
            DWORD pixels = 0;
            // Never flush or wait: an unfinished query means the object stays visible.
            const HRESULT status = q.gpu->GetData(&pixels, sizeof(pixels), 0);
            if (status == S_OK)
            {
                q.pending = false; q.hidden = pixels == 0;
                q.resultEpoch = q.epoch; q.resultFrame = active->frame;
            }
            else if (FAILED(status)) { q.pending = false; q.resultEpoch = 0; q.hidden = false; }
        }
        candidate.hidden = candidate.query && q.hidden && q.resultEpoch == active->epoch &&
            active->frame - q.resultFrame <= 60;
    }
    active->lookup[instance] = active->candidates.size();
    active->candidates.push_back(candidate);
}

void DrawInstances(int priority)
{
    if (!active) return;
    // Moving occluders invalidate previous-frame visibility, including group motion.
    if (active->moving)
    {
        ++active->epoch;
        for (auto& candidate : active->candidates) candidate.hidden = false;
    }
    if (!instancing || !EditorInstancing::Supported()) return;
    std::map<CEditableObject*, xr_vector<Candidate*>> batches;
    for (auto& candidate : active->candidates)
        if (candidate.batch && !candidate.hidden)
            batches[candidate.object->GetReference()].push_back(&candidate);
    xr_vector<decltype(batches)::value_type*> ordered;
    for (auto& batch : batches)
    {
        std::sort(batch.second.begin(), batch.second.end(), [](const Candidate* a, const Candidate* b) {
            return a->transform.c.distance_to_sqr(EDevice.vCameraPosition) < b->transform.c.distance_to_sqr(EDevice.vCameraPosition);
        });
        ordered.push_back(&batch);
    }
    std::sort(ordered.begin(), ordered.end(), [](const decltype(batches)::value_type* a, const decltype(batches)::value_type* b) {
        return a->second.front()->transform.c.distance_to_sqr(EDevice.vCameraPosition) < b->second.front()->transform.c.distance_to_sqr(EDevice.vCameraPosition);
    });
    for (auto* entry : ordered)
    {
        auto& batch = *entry;
        if (batch.second.size() < 2 || !batch.first->CanRenderInstanced(priority)) continue;
        xr_vector<Fmatrix> transforms; transforms.reserve(batch.second.size());
        for (auto* candidate : batch.second) transforms.push_back(candidate->transform);
        if (batch.first->RenderInstanced(transforms.data(), u32(transforms.size()), priority))
            for (auto* candidate : batch.second) candidate->drawn |= 1 << priority;
    }
}

bool SkipGeometry(CSceneObject* object, int priority, bool strict)
{
    if (!active) return false;
    auto it = active->lookup.find(object);
    if (it == active->lookup.end()) return false;
    const Candidate& candidate = active->candidates[it->second];
    return candidate.hidden || (!strict && (candidate.drawn & (1 << priority)));
}

void FinishGeometry()
{
    if (!active || !occlusion || active->queryFailed || active->moving || active->stableFrames < 2 || active->candidates.empty()) return;
    auto* device = HW.pDevice;
    IDirect3DStateBlock9* saved = nullptr;
    if (FAILED(device->CreateStateBlock(D3DSBT_ALL, &saved))) return;
    saved->Capture();
    device->SetVertexShader(nullptr); device->SetPixelShader(nullptr);
    device->SetFVF(D3DFVF_XYZ);
    device->SetTransform(D3DTS_WORLD, (D3DMATRIX*)&Fidentity);
    device->SetTransform(D3DTS_VIEW, (D3DMATRIX*)&EDevice.mView);
    device->SetTransform(D3DTS_PROJECTION, (D3DMATRIX*)&EDevice.mProject);
    device->SetRenderState(D3DRS_COLORWRITEENABLE, 0);
    device->SetRenderState(D3DRS_ZENABLE, TRUE); device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    device->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    device->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE); device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    device->SetRenderState(D3DRS_STENCILENABLE, FALSE); device->SetRenderState(D3DRS_LIGHTING, FALSE);
    device->SetRenderState(D3DRS_FOGENABLE, FALSE); device->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
    device->SetRenderState(D3DRS_DEPTHBIAS, 0); device->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS, 0);
    device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    const u32 size = u32(active->candidates.size());
    u32 issued = 0, visited = 0;
    for (; visited < size && issued < 128; ++visited)
    {
        Candidate& candidate = active->candidates[(active->cursor + visited) % size];
        if (!candidate.query) continue;
        auto cached = active->cullable.find(candidate.object->GetReference());
        if (cached == active->cullable.end())
            cached = active->cullable.emplace(candidate.object->GetReference(), candidate.object->GetReference()->CanOcclusionCull()).first;
        if (!cached->second) continue;
        auto found = active->queries.find(candidate.object);
        if (found == active->queries.end() && active->queries.size() >= 2048) continue;
        auto& slot = active->queries[candidate.object];
        if (!slot) slot.reset(new Query);
        Query& q = *slot; q.lastSeen = active->frame;
        if (q.pending || (q.resultEpoch == active->epoch && active->frame - q.resultFrame <= 60)) continue;
        if (!q.gpu && FAILED(device->CreateQuery(D3DQUERYTYPE_OCCLUSION, &q.gpu)))
        { active->queryFailed = true; break; }
        q.bounds = candidate.bounds;
        Fbox expanded = q.bounds; expanded.grow(0.01f);
        if (!CanQuery(expanded)) continue;
        if (FAILED(q.gpu->Issue(D3DISSUE_BEGIN))) continue;
        const HRESULT drawn = DrawBounds(expanded);
        const HRESULT ended = q.gpu->Issue(D3DISSUE_END);
        if (SUCCEEDED(drawn) && SUCCEEDED(ended)) { q.pending = true; q.epoch = active->epoch; ++issued; }
        else { q.hidden = false; q.resultEpoch = 0; q.epoch = 0; }
    }
    active->cursor = (active->cursor + visited) % size;
    saved->Apply(); saved->Release(); RCache.InvalidateEditorState();
    bool pending = issued != 0;
    for (const auto& slot : active->queries) pending = pending || slot.second->pending;
    // Poll outstanding work in subsequent frames, then stop redrawing in non-real-time mode.
    if (pending) UI->RedrawScene();
}

void End() { active = nullptr; }
void Invalidate(EScene* scene)
{
    auto it = contexts.find(scene);
    if (it != contexts.end()) { ++it->second->epoch; it->second->cullable.clear(); }
}
void Destroy(EScene* scene)
{
    auto it = contexts.find(scene);
    if (it == contexts.end()) return;
    if (active == it->second.get()) active = nullptr;
    contexts.erase(it);
    if (contexts.empty()) EditorInstancing::SetDeviceResetCallback(nullptr);
}
}
