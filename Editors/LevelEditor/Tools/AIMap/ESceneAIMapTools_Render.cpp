#include "stdafx.h"
#include "../../../XrECore/Editor/EditorMarkers.h"

typedef Fvector2 t_node_tc[4];
static const float dtc = 0.25f;

static t_node_tc node_tc[16] =
    {
        {{0.f + 0 * dtc, 0.25f + 0 * dtc}, {0.25f + 0 * dtc, 0.25f + 0 * dtc}, {0.25f + 0 * dtc, 0.f + 0 * dtc}, {0.f + 0 * dtc, 0.f + 0 * dtc}},
        {{0.f + 1 * dtc, 0.25f + 0 * dtc}, {0.25f + 1 * dtc, 0.25f + 0 * dtc}, {0.25f + 1 * dtc, 0.f + 0 * dtc}, {0.f + 1 * dtc, 0.f + 0 * dtc}},
        {{0.f + 2 * dtc, 0.25f + 0 * dtc}, {0.25f + 2 * dtc, 0.25f + 0 * dtc}, {0.25f + 2 * dtc, 0.f + 0 * dtc}, {0.f + 2 * dtc, 0.f + 0 * dtc}},
        {{0.f + 3 * dtc, 0.25f + 0 * dtc}, {0.25f + 3 * dtc, 0.25f + 0 * dtc}, {0.25f + 3 * dtc, 0.f + 0 * dtc}, {0.f + 3 * dtc, 0.f + 0 * dtc}},

        {{0.f + 0 * dtc, 0.25f + 1 * dtc}, {0.25f + 0 * dtc, 0.25f + 1 * dtc}, {0.25f + 0 * dtc, 0.f + 1 * dtc}, {0.f + 0 * dtc, 0.f + 1 * dtc}},
        {{0.f + 1 * dtc, 0.25f + 1 * dtc}, {0.25f + 1 * dtc, 0.25f + 1 * dtc}, {0.25f + 1 * dtc, 0.f + 1 * dtc}, {0.f + 1 * dtc, 0.f + 1 * dtc}},
        {{0.f + 2 * dtc, 0.25f + 1 * dtc}, {0.25f + 2 * dtc, 0.25f + 1 * dtc}, {0.25f + 2 * dtc, 0.f + 1 * dtc}, {0.f + 2 * dtc, 0.f + 1 * dtc}},
        {{0.f + 3 * dtc, 0.25f + 1 * dtc}, {0.25f + 3 * dtc, 0.25f + 1 * dtc}, {0.25f + 3 * dtc, 0.f + 1 * dtc}, {0.f + 3 * dtc, 0.f + 1 * dtc}},

        {{0.f + 0 * dtc, 0.25f + 2 * dtc}, {0.25f + 0 * dtc, 0.25f + 2 * dtc}, {0.25f + 0 * dtc, 0.f + 2 * dtc}, {0.f + 0 * dtc, 0.f + 2 * dtc}},
        {{0.f + 1 * dtc, 0.25f + 2 * dtc}, {0.25f + 1 * dtc, 0.25f + 2 * dtc}, {0.25f + 1 * dtc, 0.f + 2 * dtc}, {0.f + 1 * dtc, 0.f + 2 * dtc}},
        {{0.f + 2 * dtc, 0.25f + 2 * dtc}, {0.25f + 2 * dtc, 0.25f + 2 * dtc}, {0.25f + 2 * dtc, 0.f + 2 * dtc}, {0.f + 2 * dtc, 0.f + 2 * dtc}},
        {{0.f + 3 * dtc, 0.25f + 2 * dtc}, {0.25f + 3 * dtc, 0.25f + 2 * dtc}, {0.25f + 3 * dtc, 0.f + 2 * dtc}, {0.f + 3 * dtc, 0.f + 2 * dtc}},

        {{0.f + 0 * dtc, 0.25f + 3 * dtc}, {0.25f + 0 * dtc, 0.25f + 3 * dtc}, {0.25f + 0 * dtc, 0.f + 3 * dtc}, {0.f + 0 * dtc, 0.f + 3 * dtc}},
        {{0.f + 1 * dtc, 0.25f + 3 * dtc}, {0.25f + 1 * dtc, 0.25f + 3 * dtc}, {0.25f + 1 * dtc, 0.f + 3 * dtc}, {0.f + 1 * dtc, 0.f + 3 * dtc}},
        {{0.f + 2 * dtc, 0.25f + 3 * dtc}, {0.25f + 2 * dtc, 0.25f + 3 * dtc}, {0.25f + 2 * dtc, 0.f + 3 * dtc}, {0.f + 2 * dtc, 0.f + 3 * dtc}},
        {{0.f + 3 * dtc, 0.25f + 3 * dtc}, {0.25f + 3 * dtc, 0.25f + 3 * dtc}, {0.25f + 3 * dtc, 0.f + 3 * dtc}, {0.f + 3 * dtc, 0.f + 3 * dtc}},
};

void ESceneAIMapTool::OnDeviceCreate()
{
    m_Shader.create("editor\\ai_node", "ed\\ed_ai_arrows_01");
    m_RGeom.create(FVF::F_LIT, RCache.Vertex.Buffer(), RCache.Index.Buffer());
}

void ESceneAIMapTool::OnDeviceDestroy()
{
    m_Shader.destroy();
    m_RGeom.destroy();
}

BOOL ai_map_shown = TRUE;

void ESceneAIMapTool::RenderCells()
{
    const Fvector eye = EDevice.m_Camera.GetPosition(), DUP = {0, 1, 0};
    const float st = m_Params.fPatchSize * 0.5f;
    const bool current = OBJCLASS_AIMAP == LTools->CurrentClassID();
    Irect rect;
    HashRect(eye, m_VisRadius, rect);
    for (int x = rect.x1; x <= rect.x2; x++)
        for (int z = rect.y1; z <= rect.y2; z++)
        {
            AINodeVec *nodes = HashMap(x, z);
            if (!nodes)
                continue;
            for (AINodeIt it = nodes->begin(); it != nodes->end(); it++)
            {
                SAINode &N = **it;
                const float distance = eye.distance_to(N.Pos);
                // The map dissolves at the border of the visible radius
                float fade = (m_VisRadius - distance) / (m_VisRadius * 0.3f);
                if (fade <= 0.f || !Render->ViewBase.testSphere_dirty(N.Pos, m_Params.fPatchSize * 1.5f))
                    continue;
                clamp(fade, 0.f, 1.f);
                Fvector corners[4] = {{N.Pos.x - st, N.Pos.y, N.Pos.z - st}, {N.Pos.x + st, N.Pos.y, N.Pos.z - st}, {N.Pos.x + st, N.Pos.y, N.Pos.z + st}, {N.Pos.x - st, N.Pos.y, N.Pos.z + st}};
                for (Fvector &corner : corners)
                {
                    Fvector p;
                    if (N.Plane.intersectRayPoint(corner, DUP, p))
                        corner = p;
                    corner.mad(N.Plane.n, 0.02f);
                }
                const u32 links = (N.n1 ? 1 : 0) | (N.n2 ? 2 : 0) | (N.n3 ? 4 : 0) | (N.n4 ? 8 : 0);
                u32 color = current ? color_rgba(66, 190, 214, 70) : color_rgba(120, 150, 168, 40);
                if (N.flags.is(SAINode::flSelected))
                    color = subst_alpha(Markers.Accent(), 255);
                else if (N.flags.is(SAINode::flHLSelected))
                    color = color_rgba(255, 225, 130, 170);
                Markers.Cell(corners[0], corners[1], corners[2], corners[3], links, color, fade);
            }
        }
}
static const u32 block_size = 0x2000;

void ESceneAIMapTool::OnRender(int priority, bool strictB2F)
{
    if (m_Flags.is(flHideNodes) || !ai_map_shown)
        return;
    if (1 == priority)
    {
        if (false == strictB2F)
        {
            RCache.set_xform_world(Fidentity);
            if (OBJCLASS_AIMAP == LTools->CurrentClassID())
            {
                u32 clr = 0xffffc000;
                EDevice.SetShader(EDevice.m_WireShader);
                DU_impl.DrawSelectionBoxB(m_AIBBox, &clr);
            }
            if (Valid())
            {
                if (Markers.IsActive())
                {
                    RenderCells();
                    return;
                }
                // render nodes
                EDevice.SetShader(m_Shader);
                EDevice.SetRS(D3DRS_CULLMODE, D3DCULL_NONE);
                Irect rect;
                HashRect(EDevice.m_Camera.GetPosition(), m_VisRadius, rect);

                u32 vBase;
                _VertexStream *Stream = &RCache.Vertex;
                FVF::LIT *pv = (FVF::LIT *)Stream->Lock(block_size, m_RGeom->vb_stride, vBase);
                u32 cnt = 0;
                //				EDevice.Statistic.TEST0.Begin();
                //				EDevice.Statistic.TEST2.Begin();
                for (int x = rect.x1; x <= rect.x2; x++)
                {
                    for (int z = rect.y1; z <= rect.y2; z++)
                    {
                        AINodeVec *nodes = HashMap(x, z);
                        if (nodes)
                        {
                            const Fvector DUP = {0, 1, 0};
                            const float st = (m_Params.fPatchSize * 0.9f) * 0.5f;
                            for (AINodeIt it = nodes->begin(); it != nodes->end(); it++)
                            {
                                SAINode &N = **it;

                                Fvector v;
                                v.set(N.Pos.x - st, N.Pos.y, N.Pos.z - st);
                                float p_denom = N.Plane.n.dotproduct(DUP);
                                float b = (_abs(p_denom) < EPS_S) ? m_Params.fPatchSize : _abs(N.Plane.classify(v) / p_denom);

                                if (Render->ViewBase.testSphere_dirty(N.Pos, _max(b, st)))
                                {
                                    u32 clr;
                                    if (N.flags.is(SAINode::flSelected))
                                        clr = 0xffffffff;
                                    else
                                        clr = N.flags.is(SAINode::flHLSelected) ? 0xff909090 : 0xff606060;
                                    int k = 0;
                                    if (N.n1)
                                        k |= 1 << 0;
                                    if (N.n2)
                                        k |= 1 << 1;
                                    if (N.n3)
                                        k |= 1 << 2;
                                    if (N.n4)
                                        k |= 1 << 3;
                                    Fvector v;
                                    FVF::LIT v1, v2, v3, v4;
                                    float tt = 0.01f;
                                    v.set(N.Pos.x - st, N.Pos.y, N.Pos.z - st);
                                    N.Plane.intersectRayPoint(v, DUP, v1.p);
                                    v1.p.mad(v1.p, N.Plane.n, tt);
                                    v1.t.set(node_tc[k][0]);
                                    v1.color = clr; // minX,minZ
                                    v.set(N.Pos.x + st, N.Pos.y, N.Pos.z - st);
                                    N.Plane.intersectRayPoint(v, DUP, v2.p);
                                    v2.p.mad(v2.p, N.Plane.n, tt);
                                    v2.t.set(node_tc[k][1]);
                                    v2.color = clr; // maxX,minZ
                                    v.set(N.Pos.x + st, N.Pos.y, N.Pos.z + st);
                                    N.Plane.intersectRayPoint(v, DUP, v3.p);
                                    v3.p.mad(v3.p, N.Plane.n, tt);
                                    v3.t.set(node_tc[k][2]);
                                    v3.color = clr; // maxX,maxZ
                                    v.set(N.Pos.x - st, N.Pos.y, N.Pos.z + st);
                                    N.Plane.intersectRayPoint(v, DUP, v4.p);
                                    v4.p.mad(v4.p, N.Plane.n, tt);
                                    v4.t.set(node_tc[k][3]);
                                    v4.color = clr; // minX,maxZ
                                    pv->set(v3);
                                    pv++;
                                    pv->set(v2);
                                    pv++;
                                    pv->set(v1);
                                    pv++;
                                    pv->set(v1);
                                    pv++;
                                    pv->set(v4);
                                    pv++;
                                    pv->set(v3);
                                    pv++;
                                    cnt += 6;
                                    if (cnt >= block_size - 6)
                                    {
                                        Stream->Unlock(cnt, m_RGeom->vb_stride);
                                        EDevice.DP(D3DPT_TRIANGLELIST, m_RGeom, vBase, cnt / 3);
                                        pv = (FVF::LIT *)Stream->Lock(block_size, m_RGeom->vb_stride, vBase);
                                        cnt = 0;
                                    }
                                }
                            }
                        }
                    }
                }
                //                EDevice.Statistic.TEST2.End();
                //                EDevice.Statistic.TEST0.End();
                Stream->Unlock(cnt, m_RGeom->vb_stride);
                if (cnt)
                    EDevice.DP(D3DPT_TRIANGLELIST, m_RGeom, vBase, cnt / 3);
                EDevice.SetRS(D3DRS_CULLMODE, D3DCULL_CCW);
            }
        }
        else
        {
/*            // render snap
            if (m_Flags.is(flDrawSnapObjects))
                for(ObjectIt _F=m_SnapObjects.begin();_F!=m_SnapObjects.end();_F++) 
                    if((*_F)->Visible()) ((CSceneObject*)(*_F))->RenderSelection(0x4046B646);
*/        }
    }
}
//----------------------------------------------------
