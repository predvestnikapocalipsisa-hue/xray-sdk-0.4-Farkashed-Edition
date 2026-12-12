#include "stdafx.h"
#include "ViewportOptimization.h"
#include "../../XrECore/Editor/EditorMarkers.h"
#include "../../XrECore/Editor/EditorInstancing.h"

#ifdef USE_ARENA_ALLOCATOR
static const u32 s_arena_size = 32 * 1024 * 1024;
char *s_fake_array = nullptr;
doug_lea_allocator g_render_lua_allocator(s_fake_array, s_arena_size, "render:lua");
#else  // #ifdef USE_ARENA_ALLOCATOR
doug_lea_allocator g_render_lua_allocator(0, 0, "render:lua");
#endif // #ifdef USE_ARENA_ALLOCATOR

namespace
{
// Geometry is lit, everything else is drawn over the result.
bool IsLitClass(ObjClassID cls)
{
    return cls == OBJCLASS_GROUP || cls == OBJCLASS_SCENEOBJECT || cls == OBJCLASS_DO || cls == OBJCLASS_WM;
}

bool IsToolInPhase(ObjClassID cls, EScene::ERenderPhase phase)
{
    return phase == EScene::rpAll || (IsLitClass(cls) == (phase == EScene::rpGeometry));
}

bool IsObjectInPhase(CCustomObject *object, EScene::ERenderPhase phase)
{
    if (IsToolInPhase(object->FClassID, phase))
        return true;
    // Models of spawn elements are lit, their marks are not
    if (phase == EScene::rpGeometry && object->FClassID == OBJCLASS_SPAWNPOINT)
        return true;
    // Selection of lit objects
    return phase == EScene::rpMarkers && object->Selected();
}

struct SRenderItem
{
    float distance;
    u32 passes;
    CCustomObject *object;
};

void RenderObject(CCustomObject *object, int priority, bool strictB2F)
{
    try
    {
        object->RenderRoot(priority, strictB2F);
    }
    catch (...)
    {
        RCache.editor_fade = 1.f;
        Markers.SetAlpha(1.f);
        Markers.SetOwner(nullptr);
        ELog.DlgMsg(mtError, "Please notify AlexMX!!! Critical error has occured in render routine!!! [Type B] - Tools: '%s' Object: '%s'", object->FParentTools->ClassName(), object->GetName());
    }
}

// opaque: front to back, blended: back to front
void RenderObjects(const xr_vector<SRenderItem> &items, int priority, EScene::ERenderPhase phase)
{
    const u32 normal = 1 << CEditableObject::RenderPass(priority, false);
    for (auto it = items.begin(); it != items.end(); ++it)
        if ((it->passes & normal) && IsObjectInPhase(it->object, phase))
            RenderObject(it->object, priority, false);
}

void RenderObjectsB2F(const xr_vector<SRenderItem> &items, int priority, EScene::ERenderPhase phase)
{
    const u32 strict = 1 << CEditableObject::RenderPass(priority, true);
    for (auto it = items.rbegin(); it != items.rend(); ++it)
        if ((it->passes & strict) && IsObjectInPhase(it->object, phase))
        {
            if (priority == 1 && phase != EScene::rpMarkers &&
                it->object->FClassID == OBJCLASS_SCENEOBJECT && !it->object->Selected())
                EditorInstancing::BeginLODBatch();
            else
                EditorInstancing::EndLODBatch();
            RenderObject(it->object, priority, true);
        }
    EditorInstancing::EndLODBatch();
}
}
//------------------------------------------------------------------------------

#define RENDER_SCENE_TOOLS(P, B)                                                                                                                              \
    {                                                                                                                                                         \
        SceneMToolsIt s_it = scene_tools.begin();                                                                                                             \
        SceneMToolsIt s_end = scene_tools.end();                                                                                                              \
        for (; s_it != s_end; s_it++)                                                                                                                         \
        {                                                                                                                                                     \
            EDevice.SetShader(B ? EDevice.m_SelectionShader : EDevice.m_WireShader);                                                                          \
            RCache.set_xform_world(Fidentity);                                                                                                                \
            try                                                                                                                                               \
            {                                                                                                                                                 \
                if (!LUI->IsInGame() || IsInGameVisual((*s_it)->FClassID)) if (IsToolInPhase((*s_it)->FClassID, m_RenderPhase)) (*s_it)->OnRenderRoot(P, B);                                                         \
            }                                                                                                                                                 \
            catch (...)                                                                                                                                       \
            {                                                                                                                                                 \
                ELog.DlgMsg(mtError, "Please notify AlexMX!!! Critical error has occured in render routine!!! [Type B] - Tools: '%s'", (*s_it)->ClassName()); \
            }                                                                                                                                                 \
        }                                                                                                                                                     \
    }

static bool IsInGameVisual(ObjClassID cls)
{
    return cls == OBJCLASS_GROUP || cls == OBJCLASS_SCENEOBJECT || cls == OBJCLASS_DO || cls == OBJCLASS_PS ||
        cls == OBJCLASS_GLOW || cls == OBJCLASS_WM;
}

void EScene::RenderShadowCasters()
{
    if (!valid())
        return;
    ESceneToolBase *tool = GetTool(OBJCLASS_SCENEOBJECT);
    ESceneCustomOTool *objects = dynamic_cast<ESceneCustomOTool *>(tool);
    if (!objects || !objects->IsVisible())
        return;
    ObjectList &list = objects->GetObjects();
    for (ObjectIt it = list.begin(); it != list.end(); ++it)
        if ((*it)->Visible() && (*it)->IsRender())
            static_cast<CSceneObject *>(*it)->RenderShadow();
}

void EScene::RenderSky(const Fmatrix &camera)
{
    if (!valid())
        return;

    //	draw sky
    /*
    //.
        if (m_SkyDome&&fraBottomBar->miDrawSky->Checked){
            st_Environment& E = m_LevelOp.m_Envs[m_LevelOp.m_CurEnv];
            m_SkyDome->GetPosition() = camera.c;
            m_SkyDome->UpdateTransform(true);
            EDevice.SetRS(D3DRS_TEXTUREFACTOR, E.m_SkyColor.get());
            m_SkyDome->RenderSingle();
            EDevice.SetRS(D3DRS_TEXTUREFACTOR,	0xffffffff);
        }
    */
}
//------------------------------------------------------------------------------

struct tools_rp_pred
{
    IC bool operator()(ESceneToolBase *x, ESceneToolBase *y) const
    {
        return x->RenderPriority() < y->RenderPriority();
    }
};

#define DEFINE_MSET_PRED(T, N, I, P) \
    typedef xr_multiset<T, P> N;     \
    typedef N::iterator I;

DEFINE_MSET_PRED(ESceneToolBase *, SceneMToolsSet, SceneMToolsIt, tools_rp_pred);
DEFINE_MSET_PRED(ESceneCustomOTool *, SceneOToolsSet, SceneOToolsIt, tools_rp_pred);

void EScene::Render(const Fmatrix &camera)
{
    if (!valid())
        return;

    //	if( locked() )	return;

    // extract and sort object tools
    SceneOToolsSet object_tools;
    SceneMToolsSet scene_tools;
    {
        SceneToolsMapPairIt t_it = m_SceneTools.begin();
        SceneToolsMapPairIt t_end = m_SceneTools.end();
        for (; t_it != t_end; t_it++)
            if (t_it->second)
            {
                // Classes are shown and hidden smoothly
                float &appear = t_it->second->m_Appear;
                const float wanted = t_it->second->IsVisible() ? 1.f : 0.f;
                const float motion = ImGui::GetCurrentContext() ? ImGui::GetStyle().MotionSpeed : 0.f;
                if (appear != wanted)
                {
                    ViewportOptimization::Invalidate(this);
                    const float step = motion > 0.f ? _min(EDevice.fTimeDelta, 0.05f) * 4.f * motion : 1.f;
                    appear = wanted > appear ? _min(wanted, appear + step) : _max(wanted, appear - step);
                    UI->RedrawScene();
                }
                // before render
                t_it->second->BeforeRender();
                // sort tools
                ESceneCustomOTool *mt = dynamic_cast<ESceneCustomOTool *>(t_it->second);
                // Preview only scene visuals; editor markers and volumes stay hidden.
                if (mt && (!LUI->IsInGame() || IsInGameVisual(t_it->first)))
                    object_tools.insert(mt);
                scene_tools.insert(t_it->second);
            }
    }

    ViewportOptimization::Begin(this);
    // insert objects
    static xr_vector<SRenderItem> items;
    items.clear();
    {
        SceneOToolsIt t_it = object_tools.begin();
        SceneOToolsIt t_end = object_tools.end();
        for (; t_it != t_end; t_it++)
        {
            ObjectList &lst = (*t_it)->GetObjects();
            ObjectIt o_it = lst.begin();
            ObjectIt o_end = lst.end();
            for (; o_it != o_end; o_it++)
            {
                if ((*o_it)->Visible() && (*o_it)->IsRender())
                {
                    float distSQ = EDevice.vCameraPosition.distance_to_sqr((*o_it)->FPosition);
                    items.push_back({ distSQ, (*o_it)->RenderPasses(), *o_it });
                    ViewportOptimization::Offer(*o_it);
                }
            }
        }
    }

    std::stable_sort(items.begin(), items.end(), [](const SRenderItem &a, const SRenderItem &b) { return a.distance < b.distance; });
    ViewportOptimization::Prepare();

    const bool effects = UI->IsViewportEffectsPending();
    UI->BeginMarkers();
    const ERenderPhase phases[] = { effects ? rpGeometry : rpAll, rpMarkers };
    for (int phase = 0; phase < (effects ? 2 : 1); ++phase)
    {
        m_RenderPhase = phases[phase];
        for (int priority = 0; priority < 4; ++priority)
        {
            // normal
            if (m_RenderPhase != rpMarkers && priority == 0)
            {
                ViewportOptimization::DrawInstances(0, true);
                ViewportOptimization::DrawOccluders();
                ViewportOptimization::QueryVisibility();
            }
            if (m_RenderPhase != rpMarkers) ViewportOptimization::DrawInstances(priority);
            RenderObjects(items, priority, m_RenderPhase);
            RENDER_SCENE_TOOLS(priority, false);
            // alpha
            RenderObjectsB2F(items, priority, m_RenderPhase);
            RENDER_SCENE_TOOLS(priority, true);
        }
        if (m_RenderPhase == rpGeometry)
            UI->ApplyViewportEffects();
    }
    m_RenderPhase = rpAll;
    ViewportOptimization::End();

    Markers.Flush();

    // render snap
    if (!LUI->IsInGame()) RenderSnapList();

    // clear
    items.clear();

    SceneMToolsIt s_it = scene_tools.begin();
    SceneMToolsIt s_end = scene_tools.end();
    for (; s_it != s_end; s_it++)
        (*s_it)->AfterRender();
}
//------------------------------------------------------------------------------
