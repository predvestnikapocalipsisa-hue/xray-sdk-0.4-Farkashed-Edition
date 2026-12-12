#include "stdafx.h"
#include "ViewportOptimization.h"
#include "../../XrECore/Editor/EditorInstancing.h"
#include "../../XrECore/Editor/ViewportEffects.h"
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
    float distance;
    bool batch, query, occluder, hidden;
    u8 drawn = 0;
};
struct InstanceBatch
{
    CEditableObject* reference;
    xr_vector<Candidate*> candidates;
    xr_vector<Fmatrix> transforms;
};
struct OccluderPlacement
{
    Fmatrix transform;
    CEditableObject* reference = nullptr;
    u32 frame = 0;
};
struct Context
{
    std::unordered_map<CSceneObject*, std::unique_ptr<Query>> queries;
    xr_vector<Candidate> candidates;
    std::unordered_map<CSceneObject*, size_t> lookup;
    Fmatrix camera = {};
    u64 epoch = 1;
    u32 frame = 0, cursor = 0, settings = 0, width = 0, height = 0, stableFrames = 0;
    bool cameraValid = false, queryFailed = false;
    std::unordered_map<CEditableObject*, u8> cullable;
    std::unordered_map<CEditableObject*, InstanceBatch> batches;
    xr_vector<InstanceBatch*> orderedBatches;
    xr_vector<InstanceBatch*> readyBatches;
    bool batchesReady = false;
    xr_vector<IDirect3DQuery9*> freeQueries;
    xr_vector<Candidate*> queryWork;
    xr_vector<Candidate*> occluders;
    std::unordered_map<CSceneObject*, OccluderPlacement> occluderPlacements;
    u32 allocatedQueries = 0;
    Statistics stats;
    ~Context() { for (auto* query : freeQueries) _RELEASE(query); }
};
std::map<EScene*, std::unique_ptr<Context>> contexts;
Context* active = nullptr;
bool instancing = true, occlusion = true;
constexpr u32 QueryBudget = 128, QueryPoolCapacity = 256, ResultLifetime = 60;

u8 ReferenceCulling(CEditableObject* reference)
{
    auto cached = active->cullable.find(reference);
    if (cached == active->cullable.end())
    {
        const u8 flags = reference->CanOcclusionCull() ? (reference->CanOcclusionCull(true) ? 3 : 1) : 0;
        cached = active->cullable.emplace(reference, flags).first;
    }
    return cached->second;
}

void RecycleQuery(Query& query)
{
    if (!query.gpu) return;
    active->freeQueries.push_back(query.gpu);
    query.gpu = nullptr;
}

void DisableQueries(const char* operation, HRESULT result)
{
    if (!active->queryFailed)
        Msg("! Viewport occlusion disabled: %s failed (0x%08x)", operation, u32(result));
    active->queryFailed = true;
}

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

Fbox QueryBounds(const Fbox& bounds)
{
    Fbox expanded = bounds;
    float margin = 0.01f;
    if (ViewportEffects.IsTemporalActive())
    {
        Fvector center; bounds.getcenter(center);
        const float distance = center.distance_to(EDevice.vCameraPosition) + bounds.getradius();
        const float scale = _min(_abs(EDevice.mProject._11) * EDevice.m_RenderWidth,
            _abs(EDevice.mProject._22) * EDevice.m_RenderHeight);
        // Cover the full jitter footprint, not just the subpixel sample used
        // when this asynchronous visibility result happened to be generated.
        margin = _max(margin, 4.f * distance / _max(scale, 1.f));
    }
    expanded.grow(margin);
    return expanded;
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
Statistics GetStatistics(EScene* scene)
{
    auto found = contexts.find(scene);
    return found == contexts.end() ? Statistics{} : found->second->stats;
}

void Begin(EScene* scene)
{
    EditorInstancing::SetDeviceResetCallback(&ResetDeviceResources);
    auto& context = contexts[scene];
    if (!context) context.reset(new Context);
    active = context.get();
    ViewportEffects.SetScene(scene);
    ++active->frame;
    active->candidates.clear(); active->lookup.clear();
    active->stats = Statistics{};
    active->readyBatches.clear(); active->orderedBatches.clear();
    active->batches.clear(); active->batchesReady = false;
    const u32 settings = psDeviceFlags.get() ^ (EPrefs->object_flags.get() * 31u) ^
        (u32(ViewportEffects.Settings.antialiasing) * 0x9e3779b9u) ^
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
    active->stats.stable = active->stableFrames >= 2;
    // Poll even objects which left the frustum. A pending hardware query must
    // not occupy a pool slot for 120 frames just because its owner disappeared.
    for (auto it = active->queries.begin(); it != active->queries.end();)
    {
        Query& q = *it->second;
        if (q.pending)
        {
            DWORD pixels = 0;
            const HRESULT status = q.gpu->GetData(&pixels, sizeof(pixels), 0);
            if (status == S_OK)
            {
                q.pending = false; q.hidden = pixels == 0;
                q.resultEpoch = q.epoch; q.resultFrame = active->frame;
                RecycleQuery(q);
            }
            else if (FAILED(status))
            {
                q.pending = false; q.hidden = false; q.resultEpoch = 0;
                _RELEASE(q.gpu); --active->allocatedQueries;
                DisableQueries("GetData", status);
            }
        }
        if (active->frame - q.lastSeen > 120 && !q.pending)
            it = active->queries.erase(it);
        else
            ++it;
    }
}

void Offer(CCustomObject* object, bool ownerSelected, float ownerFade)
{
    if (!active) return;
    bool movingOwner = false;
    for (auto* owner = object->GetOwner(); owner; owner = owner->GetOwner())
    {
        ownerSelected = ownerSelected || owner->Selected();
        movingOwner = movingOwner || owner->HasMotion();
        if (!owner->Visible() || owner->Visibility() < 0.9999f || owner->FClassID != OBJCLASS_GROUP) ownerFade = 0.f;
    }
    const bool selected = ownerSelected || object->Selected();
    const float fade = ownerFade * object->Visibility();
    bool reactive = movingOwner || object->HasMotion();
    if (auto* spawn = dynamic_cast<CSpawnPoint*>(object))
        reactive = reactive || (spawn->m_SpawnData.m_Visual && spawn->m_SpawnData.m_Visual->visual);
    if (auto* particles = dynamic_cast<EParticlesObject*>(object))
        reactive = reactive || (particles->GetParticles() &&
            (particles->GetParticles()->IsPlaying() || particles->GetParticles()->ParticlesCount()));
    if (auto* instance = dynamic_cast<CSceneObject*>(object))
        reactive = reactive || instance->IsDynamic() || (instance->GetReference() && instance->GetReference()->IsSkeleton());
    if (reactive)
    {
        Fbox bounds;
        if (object->GetBox(bounds)) ViewportEffects.RejectHistory(bounds);
    }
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
    Candidate candidate = {};
    candidate.object = instance;
    if (!instance->GetBox(candidate.bounds) || !candidate.bounds.is_valid()) return;
    instance->GetFullTransformToWorld(candidate.transform);
    candidate.distance = candidate.transform.c.distance_to_sqr(EDevice.vCameraPosition);
    const bool ordinary = !selected && fade >= 0.9999f && !object->HasMotion() && !movingOwner &&
        (instance->IsStatic() || instance->IsMUStatic()) && !reference->IsSkeleton() &&
        !reference->m_objectFlags.is_any(CEditableObject::eoHOM | CEditableObject::eoSoundOccluder);
    candidate.batch = ordinary && !instance->HasSurfaceOverrides();
    const bool culling = ordinary && occlusion && !active->queryFailed && EDevice.dwFillMode == D3DFILL_SOLID &&
        !psDeviceFlags.is(rsEdgedFaces) && !instance->HasSurfaceOverrides();
    const u8 flags = culling ? ReferenceCulling(reference) : 0;
    candidate.occluder = (flags & 2) && (reference->RenderPasses() & (1 << CEditableObject::RenderPass(0, false)));
    const Fbox expanded = QueryBounds(candidate.bounds);
    candidate.query = (flags & 1) && CanQuery(expanded);
    auto old = active->queries.find(instance);
    if (old != active->queries.end())
    {
        Query& q = *old->second; q.lastSeen = active->frame;
        if (memcmp(&q.bounds, &candidate.bounds, sizeof(Fbox))) { q.hidden = false; q.resultEpoch = 0; q.epoch = 0; }
        candidate.hidden = candidate.query && q.hidden && q.resultEpoch == active->epoch &&
            active->frame - q.resultFrame <= ResultLifetime;
    }
    active->lookup[instance] = active->candidates.size();
    active->candidates.push_back(candidate);
}

void Prepare()
{
    if (!active) return;
    bool changed = false;
    // Detect entering/leaving the trusted static set (selection, motion,
    // overrides, group changes) as well as placement changes. Invalidate once
    // on a motion transition, not on every animation update thereafter.
    for (const auto& candidate : active->candidates)
    {
        if (!candidate.occluder) continue;
        auto& placement = active->occluderPlacements[candidate.object];
        auto* reference = candidate.object->GetReference();
        if (!placement.frame || placement.reference != reference ||
            memcmp(&placement.transform, &candidate.transform, sizeof(Fmatrix))) changed = true;
        placement.transform = candidate.transform;
        placement.reference = reference;
        placement.frame = active->frame;
    }
    for (auto it = active->occluderPlacements.begin(); it != active->occluderPlacements.end();)
        if (it->second.frame != active->frame) { changed = true; it = active->occluderPlacements.erase(it); }
        else ++it;
    if (changed)
    {
        ++active->epoch;
        for (auto& candidate : active->candidates) candidate.hidden = false;
    }
}

void DrawInstances(int priority, bool occludersOnly)
{
    if (!active) return;
    if (occludersOnly && (!occlusion || active->queryFailed || active->stableFrames < 2)) return;
    if (!instancing || !EditorInstancing::Supported()) return;
    // Visibility and transforms are shared by all four render priorities.
    // Build/sort transform lists once instead of repeating the CPU work per pass.
    if (!active->batchesReady)
    {
        active->batchesReady = true;
        for (auto& candidate : active->candidates)
            if (candidate.batch && !candidate.hidden)
            {
                auto* reference = candidate.object->GetReference();
                auto& batch = active->batches[reference];
                batch.reference = reference;
                batch.candidates.push_back(&candidate);
            }
        for (auto& entry : active->batches)
        {
            auto& batch = entry.second;
            // Small groups don't amortize the extra shader/state/stream setup.
            if (batch.candidates.size() < 4) continue;
            std::sort(batch.candidates.begin(), batch.candidates.end(), [](const Candidate* a, const Candidate* b) {
                return a->distance < b->distance;
            });
            batch.transforms.reserve(batch.candidates.size());
            for (auto* candidate : batch.candidates) batch.transforms.push_back(candidate->transform);
            active->orderedBatches.push_back(&batch);
        }
        std::sort(active->orderedBatches.begin(), active->orderedBatches.end(), [](const InstanceBatch* a, const InstanceBatch* b) {
            return a->candidates.front()->distance < b->candidates.front()->distance;
        });
    }
    active->readyBatches.clear();
    for (auto* batch : active->orderedBatches)
    {
        if ((occludersOnly && !batch->candidates.front()->occluder) ||
            (batch->candidates.front()->drawn & (1 << priority))) continue;
        if (!(batch->reference->RenderPasses() & (1 << CEditableObject::RenderPass(priority, false))) ||
            !batch->reference->CanRenderInstanced(priority)) continue;
        active->readyBatches.push_back(batch);
    }
    if (active->readyBatches.empty()) return;
    // No individual rendering runs until this function returns. Keep the
    // instancing bindings across all groups and restore the device only once.
    EditorInstancing::BatchScope saved;
    if (!saved.Ready()) return;
    for (auto* batch : active->readyBatches)
    {
        if (batch->reference->RenderInstanced(batch->transforms.data(), u32(batch->transforms.size()), priority))
            for (auto* candidate : batch->candidates) candidate->drawn |= 1 << priority;
    }
}

void DrawOccluders()
{
    if (!active || !occlusion || active->queryFailed || active->stableFrames < 2) return;
    // Instanced static geometry has already populated depth. Render the other
    // trusted opaque objects once, ahead of dynamic geometry. The normal scene
    // traversal will retain markers but skip this geometry via the drawn mask.
    const u32 pass = 1 << CEditableObject::RenderPass(0, false);
    active->occluders.clear();
    for (auto& candidate : active->candidates)
    {
        if (!candidate.occluder || candidate.hidden || (candidate.drawn & 1) ||
            !(candidate.object->GetReference()->RenderPasses() & pass)) continue;
        active->occluders.push_back(&candidate);
    }
    std::sort(active->occluders.begin(), active->occluders.end(), [](const Candidate* a, const Candidate* b) {
        return a->distance < b->distance;
    });
    for (auto* candidate : active->occluders)
    {
        candidate->object->RenderRoot(0, false);
        candidate->drawn |= 1;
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

void QueryVisibility()
{
    if (!active || !occlusion || active->queryFailed || active->stableFrames < 2 || active->candidates.empty()) return;
    // Select work before changing GPU state. A settled view needs no query
    // draw calls or state snapshots when all visibility results are current.
    const u32 size = u32(active->candidates.size());
    u32 visited = 0;
    active->queryWork.clear();
    for (; visited < size && active->queryWork.size() < QueryBudget; ++visited)
    {
        Candidate& candidate = active->candidates[(active->cursor + visited) % size];
        if (!candidate.query) continue;
        auto found = active->queries.find(candidate.object);
        if (found != active->queries.end())
        {
            const Query& q = *found->second;
            if (q.pending || (q.resultEpoch == active->epoch && active->frame - q.resultFrame <= ResultLifetime)) continue;
        }
        active->queryWork.push_back(&candidate);
    }
    active->cursor = (active->cursor + visited) % size;
    if (active->queryWork.empty()) return;
    auto* device = HW.pDevice;
    IDirect3DStateBlock9* saved = nullptr;
    if (FAILED(device->CreateStateBlock(D3DSBT_ALL, &saved))) return;
    device->SetVertexShader(nullptr); device->SetPixelShader(nullptr);
    device->SetFVF(D3DFVF_XYZ);
    device->SetTransform(D3DTS_WORLD, (D3DMATRIX*)&Fidentity);
    device->SetTransform(D3DTS_VIEW, (D3DMATRIX*)&EDevice.mView);
    const Fmatrix projection = ViewportEffects.RenderProjection();
    device->SetTransform(D3DTS_PROJECTION, (const D3DMATRIX*)&projection);
    device->SetRenderState(D3DRS_COLORWRITEENABLE, 0);
    device->SetRenderState(D3DRS_ZENABLE, TRUE); device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    device->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    device->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE); device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    device->SetRenderState(D3DRS_STENCILENABLE, FALSE); device->SetRenderState(D3DRS_LIGHTING, FALSE);
    device->SetRenderState(D3DRS_FOGENABLE, FALSE); device->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
    device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    device->SetRenderState(D3DRS_CLIPPING, TRUE);
    device->SetRenderState(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
    device->SetRenderState(D3DRS_INDEXEDVERTEXBLENDENABLE, FALSE);
    device->SetRenderState(D3DRS_MULTISAMPLEMASK, 0xFFFFFFFF);
    device->SetRenderState(D3DRS_DEPTHBIAS, 0); device->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS, 0);
    device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    for (auto* work : active->queryWork)
    {
        Candidate& candidate = *work;
        const Fbox expanded = QueryBounds(candidate.bounds);
        if (!CanQuery(expanded)) continue;
        auto& slot = active->queries[candidate.object];
        if (!slot) slot.reset(new Query);
        Query& q = *slot; q.lastSeen = active->frame;
        if (!active->freeQueries.empty())
        {
            q.gpu = active->freeQueries.back(); active->freeQueries.pop_back();
        }
        else
        {
            if (active->allocatedQueries >= QueryPoolCapacity) continue;
            const HRESULT created = device->CreateQuery(D3DQUERYTYPE_OCCLUSION, &q.gpu);
            if (FAILED(created)) { DisableQueries("CreateQuery", created); break; }
            ++active->allocatedQueries;
        }
        q.bounds = candidate.bounds;
        const HRESULT begun = q.gpu->Issue(D3DISSUE_BEGIN);
        if (FAILED(begun))
        {
            _RELEASE(q.gpu); --active->allocatedQueries;
            DisableQueries("Issue(BEGIN)", begun); break;
        }
        const HRESULT drawn = DrawBounds(expanded);
        const HRESULT ended = q.gpu->Issue(D3DISSUE_END);
        if (SUCCEEDED(ended))
        {
            q.pending = true; q.epoch = SUCCEEDED(drawn) ? active->epoch : 0;
            ++active->stats.issued;
            if (FAILED(drawn)) { DisableQueries("DrawBounds", drawn); break; }
        }
        else
        {
            q.hidden = false; q.resultEpoch = 0; q.epoch = 0;
            _RELEASE(q.gpu); --active->allocatedQueries;
            DisableQueries("Issue(END)", ended); break;
        }
    }
    saved->Apply(); saved->Release(); RCache.InvalidateEditorState();
}

void End()
{
    if (!active) return;
    for (const auto& candidate : active->candidates)
    {
        if (candidate.query) ++active->stats.candidates;
        if (candidate.hidden) ++active->stats.hidden;
    }
    for (const auto& slot : active->queries)
        if (slot.second->pending) ++active->stats.pending;
    active->stats.available = !active->queryFailed;
    // Keep polling even with real-time rendering off or a query owner culled
    // by the frustum. Stop requesting frames once the GPU work is drained.
    if (active->stats.pending) UI->RedrawScene();
    active = nullptr;
}
void Invalidate(EScene* scene)
{
    ViewportEffects.InvalidateScene();
    auto it = contexts.find(scene);
    if (it != contexts.end()) { ++it->second->epoch; it->second->cullable.clear(); }
}
void InvalidateTransform(EScene* scene, CCustomObject* object)
{
    // Only static scene geometry and its groups populate the query depth.
    // Updating a particle, spawn visual or dynamic model cannot invalidate it.
    // Prepare() detects the moment a moving object leaves/joins the static
    // depth set. Its subsequent animation updates cannot invalidate that depth.
    for (auto* owner = object; owner; owner = owner->GetOwner())
        if (owner->HasMotion()) return;
    if (auto* instance = dynamic_cast<CSceneObject*>(object))
    {
        if (instance->IsStatic() || instance->IsMUStatic()) Invalidate(scene);
    }
    else if (dynamic_cast<CGroupObject*>(object)) Invalidate(scene);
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
