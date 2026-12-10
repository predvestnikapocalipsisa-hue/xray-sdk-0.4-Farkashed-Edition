#include "stdafx.h"
#include <set>
#include <algorithm>
#include "../../Entry/Group/GroupObject.h"

ESceneObjectTool::ESceneObjectTool() : ESceneCustomOTool(OBJCLASS_SCENEOBJECT)
{
    m_AppendRandomMinScale.set(1.f, 1.f, 1.f);
    m_AppendRandomMaxScale.set(1.f, 1.f, 1.f);
    m_AppendRandomMinRotation.set(0.f, 0.f, 0.f);
    m_AppendRandomMaxRotation.set(0.f, 0.f, 0.f);
    m_Flags.zero();
}

void ESceneObjectTool::ReloadReferences()
{
    for (ObjectIt it = m_Objects.begin(); it != m_Objects.end(); ++it)
    {
        CSceneObject* object = dynamic_cast<CSceneObject*>(*it);
        if (object)
            object->UpdateReference();
    }
}
void ESceneObjectTool::CreateControls()
{
    inherited::CreateDefaultControls(estDefault);
    AddControl(xr_new<TUI_ControlObjectAdd>(estDefault, etaAdd, this));
    // frame
    pForm = xr_new<UIObjectTool>();
    ((UIObjectTool *)pForm)->ParentTools = this;
}

void ESceneObjectTool::RemoveControls()
{
    inherited::RemoveControls();
}

bool& ESceneObjectTool::AutoRepairGroupDuplicates()
{
    static bool enabled = true;
    return enabled;
}

unsigned ESceneObjectTool::RepairGroupDuplicates()
{
    if (Scene->locked() || !IsEditable() || UI->GetEState() != esEditScene) return 0;
    // Only group/standalone duplicates are repaired automatically. Independent groups stay independent.
    xr_map<CEditableObject*, xr_vector<CSceneObject*>> grouped;
    for (auto* item : m_Objects)
    {
        auto* object = static_cast<CSceneObject*>(item);
        if (dynamic_cast<CGroupObject*>(object->GetOwner()) && !object->IsDeleted() &&
            object->GetReference() && (object->IsStatic() || object->IsMUStatic()))
            grouped[object->GetReference()].push_back(object);
    }
    xr_vector<std::pair<CSceneObject*, CSceneObject*>> repairs;
    xr_set<CSceneObject*> used;
    for (auto* item : m_Objects)
    {
        auto* keep = static_cast<CSceneObject*>(item);
        if (keep->GetOwner() || keep->IsDeleted()) continue;
        const auto found = grouped.find(keep->GetReference());
        if (found == grouped.end()) continue;
        CSceneObject* duplicate = nullptr;
        bool ambiguous = false;
        for (auto* candidate : found->second)
            if (!used.count(candidate) && keep->IsIdenticalPlacement(*candidate))
            {
                if (duplicate) { ambiguous = true; break; }
                duplicate = candidate;
            }
        if (!duplicate || ambiguous) continue;
        // A pair assigned to different sectors requires a choice, rather than silently moving geometry.
        bool conflict = false;
        for (auto* mesh : *keep->Meshes())
        {
            auto* oldSector = PortalUtils.FindSector(duplicate, mesh);
            auto* newSector = PortalUtils.FindSector(keep, mesh);
            if (oldSector && newSector && oldSector != newSector) { conflict = true; break; }
        }
        if (conflict) continue;
        used.insert(duplicate);
        repairs.emplace_back(keep, duplicate);
    }
    if (repairs.empty()) return 0;
    Scene->UndoSave();
    unsigned repaired = 0;
    for (const auto& repair : repairs)
    {
        auto* keep = repair.first;
        auto* duplicate = repair.second;
        auto* group = dynamic_cast<CGroupObject*>(duplicate->GetOwner());
        if (!group || !group->ReplaceDuplicateMember(duplicate, keep)) continue;
        for (auto* item : Scene->ListObj(OBJCLASS_SECTOR))
            static_cast<CSector*>(item)->ReplaceDuplicateObject(duplicate, keep);
        if (Scene->FindObjectInSnapList(duplicate)) Scene->AddToSnapList(keep, false);
        if (duplicate->Selected()) keep->Select(TRUE);
        ELog.Msg(mtInformation, "Auto-fixed duplicate group object '%s': kept '%s' in group '%s'.", duplicate->GetName(), keep->GetName(), group->GetName());
        Scene->RemoveObject(duplicate, false, true);
        xr_delete(duplicate);
        ++repaired;
    }
    if (repaired)
    {
        Scene->Modified();
        Scene->UndoSave();
        UI->UpdateScene(true);
        ExecCommand(COMMAND_UPDATE_PROPERTIES);
        ELog.Msg(mtInformation, "Auto-fixed %u duplicate group object(s). Undo is available.", repaired);
    }
    return repaired;
}

bool ESceneObjectTool::Validate(bool full_test)
{
    bool bRes = inherited::Validate(full_test);
    // Also runs for Make Game's abbreviated validation. An unmapped recovery
    // surface must not silently become a default solid collider.
    std::set<CEditableObject*> recoveryChecked;
    bool unresolvedRecovery=false;
    for (auto* item : m_Objects)
    {
        auto* object = static_cast<CSceneObject*>(item)->GetReference();
        if (!object || !recoveryChecked.insert(object).second) continue;
        const bool recoveredPreview = object->GetClassScript().find("xray_recovery_materials_unresolved") != xr_string::npos;
        for (auto* surface : object->Surfaces())
        {
            if (surface->m_ShaderXRLCName == "__recovery_unmapped__" || surface->m_GameMtlName == "__recovery_unmapped__" ||
                (recoveredPreview && (surface->m_ShaderName == "editor\\wire" ||
                    surface->m_ShaderName == "editor\\recovery_preview" || surface->m_ShaderName == "editor\\recovery_cutout")))
            {
                ELog.Msg(mtError, "Recovered object '%s': map its render shader, compiler shader and physical material before Build or Make Game.", object->GetName());
                bRes = false;
                unresolvedRecovery=true;
                break;
            }
        }
    }
    // Large recovery previews can contain thousands of candidates. Their known
    // unresolved materials already prohibit compilation; skip the quadratic
    // duplicate-placement scan until the material mapping is complete.
    if (unresolvedRecovery) return false;
    // verify position & refs duplicate
    CSceneObject *A, *B;
    for (ObjectIt a_it = m_Objects.begin(); a_it != m_Objects.end(); a_it++)
    {
        A = (CSceneObject *)(*a_it);
        for (ObjectIt b_it = std::next(a_it); b_it != m_Objects.end(); b_it++)
        {
            B = (CSceneObject *)(*b_it);
            if (A == B)
                continue;
            if (A->RefCompare(B->GetReference()))
            {
                if (A->IsIdenticalPlacement(*B))
                {
                    bRes = false;
                    ELog.Msg(mtError, "Duplicate object placement '%s'-'%s' with reference '%s'.", A->GetName(), B->GetName(), A->RefName());
                }
            }
        }
        // validate lods
        if (full_test && A->IsMUStatic())
        {
            CEditableObject *E = A->GetReference();
            VERIFY(E);
            xr_string lod_name = E->GetLODTextureName();
            xr_string l_name = lod_name.c_str();
            string_path fn;
            int age, age_nm;
            //.          FS.update_path		(fn,_textures_,EFS.ChangeFileExt(l_name,".tga").c_str());
            FS.update_path(fn, _game_textures_, EFS.ChangeFileExt(l_name, ".dds").c_str());
            age = FS.get_file_age(fn);
            if (age == -1)
                ELog.Msg(mtInformation, "Warning: LOD texture '%s' is missing; level validation continues.", fn);
            l_name += "_nm";
            //.         FS.update_path		(fn,_textures_,EFS.ChangeFileExt(l_name,".tga").c_str());
            FS.update_path(fn, _game_textures_, EFS.ChangeFileExt(l_name, ".dds").c_str());
            age_nm = FS.get_file_age(fn);
            if (age_nm == -1)
                ELog.Msg(mtInformation, "Warning: LOD texture '%s' is missing; level validation continues.", fn);

            // Missing image files are diagnostic only, including LOD normal maps.
            // Export stages still report failures if they actually need these files.
            /*
                        if ((age!=E->Version()) || (age_nm!=E->Version()) )
                        {
                            Msg				("!Invalid LOD texture version: '%s'",E->GetName());
                            Msg             ("tex=%d obj=%d", age, E->Version());
                            Msg             ("tex=%d obj=%d", age_nm, E->Version());
                            bRes 			= false;
                        }
            */
        }
    }

    return bRes;
}
//----------------------------------------------------

void ESceneObjectTool::OnChangeAppendRandomFlags(PropValue *prop)
{
    m_Flags.set(flAppendRandomUpdateProps, TRUE);
    _SequenceToList(m_AppendRandomObjects, *m_AppendRandomObjectsStr);
}

void ESceneObjectTool::FillAppendRandomPropertiesBegin(bool bUpdateOnly)
{

    m_AppendRandomObjectsStr = _ListToSequence(m_AppendRandomObjects).c_str();

    PropValue *V;
    PropItemVec items;
    V = PHelper().CreateFlag32(items, "Scale", &m_Flags, flAppendRandomScale);
    V->OnChangeEvent.bind(this, &ESceneObjectTool::OnChangeAppendRandomFlags);
    if (m_Flags.is(flAppendRandomScale))
    {
        V = PHelper().CreateFlag32(items, "Scale\\Proportional", &m_Flags, flAppendRandomScaleProportional);
        V->OnChangeEvent.bind(this, &ESceneObjectTool::OnChangeAppendRandomFlags);
        if (m_Flags.is(flAppendRandomScaleProportional))
        {
            PHelper().CreateFloat(items, "Scale\\Minimum", &m_AppendRandomMinScale.x, 0.001f, 1000.f, 0.001f, 3);
            PHelper().CreateFloat(items, "Scale\\Maximum", &m_AppendRandomMaxScale.x, 0.001f, 1000.f, 0.001f, 3);
        }
        else
        {
            PHelper().CreateVector(items, "Scale\\Minimum", &m_AppendRandomMinScale, 0.001f, 1000.f, 0.001f, 3);
            PHelper().CreateVector(items, "Scale\\Maximum", &m_AppendRandomMaxScale, 0.001f, 1000.f, 0.001f, 3);
        }
    }

    V = PHelper().CreateFlag32(items, "Rotate", &m_Flags, flAppendRandomRotation);
    V->OnChangeEvent.bind(this, &ESceneObjectTool::OnChangeAppendRandomFlags);
    if (m_Flags.is(flAppendRandomRotation))
    {
        PHelper().CreateAngle3(items, "Rotate\\Minimum", &m_AppendRandomMinRotation);
        PHelper().CreateAngle3(items, "Rotate\\Maximum", &m_AppendRandomMaxRotation);
    }
    V = PHelper().CreateChoose(items, "Objects", &m_AppendRandomObjectsStr, smObject, 0, 0, 32);
    V->OnChangeEvent.bind(this, &ESceneObjectTool::OnChangeAppendRandomFlags);
    if (bUpdateOnly)
        UIPropertiesModal::GetProperties()->AssignItems(items);
    else
        UIPropertiesModal::Show(items);
}
bool ESceneObjectTool::FillAppendRandomPropertiesEnd()
{
    bool ok;
    if (UIPropertiesModal::GetResult(ok))
    {
        if (ok)
            Scene->UndoSave();
        return true;
    }
    return false;
}
//----------------------------------------------------

void ESceneObjectTool::Clear(bool bSpecific)
{
    inherited::Clear(bSpecific);
    m_AppendRandomMinScale.set(1.f, 1.f, 1.f);
    m_AppendRandomMaxScale.set(1.f, 1.f, 1.f);
    m_AppendRandomMinRotation.set(0.f, 0.f, 0.f);
    m_AppendRandomMaxRotation.set(0.f, 0.f, 0.f);
    m_AppendRandomObjects.clear();
    m_Flags.zero();
}

bool ESceneObjectTool::GetBox(Fbox &bb)
{
    bb.invalidate();
    Fbox bbo;
    for (ObjectIt a_it = m_Objects.begin(); a_it != m_Objects.end(); a_it++)
    {
        (*a_it)->GetBox(bbo);
        bb.merge(bbo);
    }
    return bb.is_valid();
}

void ESceneObjectTool::OnFrame()
{
    inherited::OnFrame();
    if (m_Flags.is(flAppendRandomUpdateProps))
    {
        m_Flags.set(flAppendRandomUpdateProps, FALSE);
        FillAppendRandomPropertiesBegin(true);
    }
}

CCustomObject *ESceneObjectTool::CreateObject(LPVOID data, LPCSTR name)
{
    CCustomObject *O = xr_new<CSceneObject>(data, name);
    O->FParentTools = this;
    return O;
}
//----------------------------------------------------

void ESceneObjectTool::HighlightTexture(LPCSTR tex_name, bool allow_ratio, u32 t_width, u32 t_height, BOOL mark)
{
    if (tex_name && tex_name[0])
    {
        for (ObjectIt a_it = m_Objects.begin(); a_it != m_Objects.end(); a_it++)
        {
            CSceneObject *s_obj = dynamic_cast<CSceneObject *>(*a_it);
            if (s_obj->Visible())
            {
                CEditableObject *e_obj = s_obj->GetReference();
                VERIFY(e_obj);
                SurfaceVec &s_vec = e_obj->Surfaces();
                for (SurfaceIt it = s_vec.begin(); it != s_vec.end(); it++)
                {
                    if (0 == stricmp((*it)->_Texture(), tex_name))
                    {
                        Fvector verts[3];
                        for (EditMeshIt mesh_it = e_obj->FirstMesh(); mesh_it != e_obj->LastMesh(); mesh_it++)
                        {
                            const SurfFaces &surf_faces = (*mesh_it)->GetSurfFaces();
                            SurfFaces::const_iterator sf_it = surf_faces.find(*it);
                            if (sf_it != surf_faces.end())
                            {
                                const IntVec &lst = sf_it->second;
                                for (IntVec::const_iterator i_it = lst.begin(); i_it != lst.end(); i_it++)
                                {
                                    e_obj->GetFaceWorld(s_obj->_Transform(), *mesh_it, *i_it, verts);
                                    u32 clr = 0x80FFFFFF;
                                    if (allow_ratio)
                                    {
                                        // select color
                                        const Fvector2 *tc[3];
                                        Fvector c, e01, e02;
                                        e01.sub(verts[1], verts[0]);
                                        e02.sub(verts[2], verts[0]);
                                        float area = c.crossproduct(e01, e02).magnitude() / 2.f;
                                        (*mesh_it)->GetFaceTC(*i_it, tc);
                                        e01.sub(Fvector().set(tc[1]->x, tc[1]->y, 0), Fvector().set(tc[0]->x, tc[0]->y, 0));
                                        e02.sub(Fvector().set(tc[2]->x, tc[2]->y, 0), Fvector().set(tc[0]->x, tc[0]->y, 0));
                                        float p_area = c.crossproduct(e01, e02).magnitude() / 2.f;
                                        float pm = _sqrt((p_area * t_width * t_height) / area);
                                        clr = SSceneSummary::SelectPMColor(pm);
                                    }
                                    Tools->m_DebugDraw.AppendSolidFace(verts[0], verts[1], verts[2], clr, false);
                                    if (mark)
                                        Tools->m_DebugDraw.AppendWireFace(verts[0], verts[1], verts[2], clr, false);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
//----------------------------------------------------
