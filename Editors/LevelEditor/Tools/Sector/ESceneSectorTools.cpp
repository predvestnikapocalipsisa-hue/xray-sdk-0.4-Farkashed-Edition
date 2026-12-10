#include "stdafx.h"
#include <algorithm>
#include "../../Entry/Portal/Portal.h"

/* TODO 1 -oAlexMX -cTODO: Create tools as AI Map */

void ESceneSectorTool::CreateControls()
{
    //	inherited::CreateControls();
    AddControl(xr_new<TUI_ControlSectorSelect>(estDefault, etaSelect, this));
    AddControl(xr_new<TUI_ControlSectorAdd>(estDefault, etaAdd, this));
    // frame
    pForm = xr_new<UISectorTool>();
}

void ESceneSectorTool::RemoveControls()
{
    inherited::RemoveControls();
}

void ESceneSectorTool::_OnObjectRemove(CSceneObject *obj)
{
    if (obj && !m_Objects.empty())
    {
        EditMeshVec *meshes = obj->Meshes();
        for (EditMeshIt m_it = meshes->begin(); m_it != meshes->end(); ++m_it)
        {
            for (ObjectIt _F = m_Objects.begin(); _F != m_Objects.end(); ++_F)
            {
                CSector *sector = dynamic_cast<CSector *>(*_F);
                VERIFY(sector);
                if (sector->DelMesh(obj, *m_it))
                    break;
            }
        }
    }
}

void ESceneSectorTool::OnObjectRemove(CCustomObject *O, bool bDeleting)
{
    if (O == m_pAutoSector) m_pAutoSector = nullptr;
    inherited::OnObjectRemove(O, bDeleting);

    if (bDeleting)
    {
        CSceneObject *obj = dynamic_cast<CSceneObject *>(O);
        if (!obj)
        { /*
          CGroupObject* go = dynamic_cast<CGroupObject*>(O);
          if(go && !go->IsOpened())
          {
              ObjectList 					lst;
              go->GetObjects				(lst);

              ObjectList::iterator it 	= lst.begin();
              ObjectList::iterator it_e 	= lst.end();
              for(; it!=it_e; ++it)
              {
                  CSceneObject* obj2 	= dynamic_cast<CSceneObject*>(*it);
                  _OnObjectRemove(obj2);
              }
          } */
        }
        else
            _OnObjectRemove(obj);
    }
}

void ESceneSectorTool::OnBeforeObjectChange(CCustomObject *O)
{
    inherited::OnBeforeObjectChange(O);

    CSceneObject *obj = dynamic_cast<CSceneObject *>(O);
    if (obj && !m_Objects.empty())
    {
        EditMeshVec *meshes = obj->Meshes();
        for (EditMeshIt m_it = meshes->begin(); m_it != meshes->end(); m_it++)
        {
            for (ObjectIt _F = m_Objects.begin(); _F != m_Objects.end(); _F++)
            {
                CSector *sector = dynamic_cast<CSector *>(*_F);
                VERIFY(sector);
                if (sector->DelMesh(obj, *m_it))
                    break;
            }
        }
    }
}

//----------------------------------------------------

void ESceneSectorTool::FillProp(LPCSTR pref, PropItemVec &items)
{
    PHelper().CreateFlag32(items, PrepareKey(pref, "Common\\Draw Solid"), &m_Flags, flDrawSolid);
    inherited::FillProp(pref, items);
}

//----------------------------------------------------

void ESceneSectorTool::OnObjectAppend(CCustomObject* O)
{

    CSceneObject* obj = dynamic_cast<CSceneObject*>(O);
    if (!obj || !(obj->IsStatic() || obj->IsMUStatic()))
        return;

    CSector* sector = GetCurrentSector();
    if (!sector)
        return;

    EditMeshVec* meshes = obj->Meshes();
    if (!meshes)
        return;

    for (EditMeshIt m_it = meshes->begin(); m_it != meshes->end(); ++m_it)
        sector->AddMesh(obj, *m_it);
}
//----------------------------------------------------

CCustomObject *ESceneSectorTool::CreateObject(LPVOID data, LPCSTR name)
{
    CCustomObject *O = xr_new<CSector>(data, name);
    O->FParentTools = this;
    return O;
}
//----------------------------------------------------


void ESceneSectorTool::SetAutoSector(CSector* sector)
{
    m_pAutoSector = sector;
    for (auto* item : m_Objects)
        static_cast<CSector*>(item)->m_SectorFlags.set(CSector::flAutoSector, item == sector);
}

void ESceneSectorTool::SelectedGeometry(ObjectList& objects) const
{
    objects.clear();
    for (auto* item : Scene->ListObj(OBJCLASS_SCENEOBJECT))
    {
        auto* object = static_cast<CSceneObject*>(item);
        if (object->IsDeleted() || !object->GetReference() ||
            !(object->IsStatic() || object->IsMUStatic())) continue;
        bool selected = object->Selected() != FALSE;
        auto* owner = object->GetOwner();
        for (unsigned depth = 0; owner && depth < 32; ++depth, owner = owner->GetOwner())
            selected |= owner->Selected() != FALSE;
        if (selected && object->Meshes() && !object->Meshes()->empty()) objects.push_back(object);
    }
}

bool ESceneSectorTool::ReassignMesh(CSector* target, CSceneObject* object, CEditableMesh* mesh, bool onlyUnassigned)
{
    if (target && std::find(m_Objects.begin(), m_Objects.end(), target) == m_Objects.end()) return false;
    if (Scene->locked() || !IsEditable() || !object || !mesh ||
        !(object->IsStatic() || object->IsMUStatic()) || (target && target->IsDeleted())) return false;
    bool assigned = false;
    for (auto* item : m_Objects)
        assigned |= static_cast<CSector*>(item)->Contains(object, mesh);
    if (onlyUnassigned && assigned) return false;
    bool changed = false;
    for (auto* item : m_Objects)
        if (item != target) changed |= static_cast<CSector*>(item)->DelMesh(object, mesh, false) != 0;
    if (target && !target->Contains(object, mesh)) changed |= target->AddMesh(object, mesh);
    return changed;
}

unsigned ESceneSectorTool::AssignObjects(CSector* target, const ObjectList& objects, bool onlyUnassigned, bool saveUndo)
{
    if (Scene->locked() || !IsEditable() || UI->GetEState() != esEditScene ||
        (target && std::find(m_Objects.begin(), m_Objects.end(), target) == m_Objects.end())) return 0;
    xr_vector<std::pair<CSceneObject*, CEditableMesh*>> changes;
    for (auto* item : objects)
    {
        auto* object = static_cast<CSceneObject*>(item);
        if (object->IsDeleted() || !object->Meshes()) continue;
        for (auto* mesh : *object->Meshes())
        {
            bool assigned = false, elsewhere = false;
            for (auto* sector : m_Objects)
                if (static_cast<CSector*>(sector)->Contains(object, mesh))
                { assigned = true; elsewhere |= sector != target; }
            if (onlyUnassigned ? !assigned && target : elsewhere || (target && !target->Contains(object, mesh)))
                changes.emplace_back(object, mesh);
        }
    }
    if (changes.empty()) { m_AssignmentStatus = "No assignment changes needed."; return 0; }
    if (saveUndo) Scene->UndoSave();
    unsigned count = 0;
    for (const auto& mesh : changes) count += ReassignMesh(target, mesh.first, mesh.second, onlyUnassigned) ? 1 : 0;
    if (count)
    {
        Scene->Modified();
        if (saveUndo) Scene->UndoSave();
        UI->UpdateScene(true);
        ExecCommand(COMMAND_UPDATE_PROPERTIES);
    }
    if (target) m_AssignmentStatus.sprintf("%u mesh(es) assigned to %s.", count, target->GetName());
    else m_AssignmentStatus.sprintf("Removed assignments from %u mesh(es).", count);
    Msg("[Sectors] %s", m_AssignmentStatus.c_str());
    return count;
}

unsigned ESceneSectorTool::AssignSelected(CSector* target, bool onlyUnassigned)
{
    ObjectList objects;
    SelectedGeometry(objects);
    if (objects.empty()) { m_AssignmentStatus = "Select static objects or groups first."; return 0; }
    return AssignObjects(target, objects, onlyUnassigned);
}

CSector* ESceneSectorTool::CreateSector(LPCSTR name, bool fromSelection)
{
    if (Scene->locked() || !IsEditable() || UI->GetEState() != esEditScene) return nullptr;
    ObjectList objects;
    SelectedGeometry(objects);
    if (fromSelection && objects.empty()) { m_AssignmentStatus = "Select static objects or groups first."; return nullptr; }
    xr_string requested = name ? name : "";
    _Trim(requested);
    if (!requested.empty() && (requested.size() > 200 || requested.find_first_of("\\/:*?\"<>|,;[]\r\n") != xr_string::npos))
    { m_AssignmentStatus = "Use a short sector name without reserved filename characters."; return nullptr; }
    if (!requested.empty() && Scene->FindObjectByName(requested.c_str(), OBJCLASS_DUMMY))
    { m_AssignmentStatus = "This name is already in use. Choose another name."; return nullptr; }
    string256 generated;
    if (requested.empty()) { Scene->GenObjectName(OBJCLASS_SECTOR, generated, "sector"); requested = generated; }
    Scene->UndoSave();
    auto* sector = static_cast<CSector*>(CreateObject(nullptr, requested.c_str()));
    sector->SetColor(color_rgba(95, 165, 225, 0));
    Scene->AppendObject(sector, false);
    if (fromSelection) AssignObjects(sector, objects, false, false);
    Scene->SelectObjects(false, OBJCLASS_SECTOR);
    sector->Select(TRUE);
    Scene->Modified();
    Scene->UndoSave();
    UI->UpdateScene(true);
    m_AssignmentStatus.sprintf("Created sector %s%s.", sector->GetName(), fromSelection ? " from the selected objects" : "");
    Msg("[Sectors] %s", m_AssignmentStatus.c_str());
    return sector;
}

void ESceneSectorTool::SelectSectorObjects(CSector* sector)
{
    if (!sector || Scene->locked()) return;
    Scene->SelectObjects(false, OBJCLASS_SCENEOBJECT);
    Scene->SelectObjects(false, OBJCLASS_GROUP);
    for (const auto& item : sector->sector_items) item.object->Select(TRUE);
    UI->UpdateScene(true);
    ExecCommand(COMMAND_UPDATE_PROPERTIES);
}

unsigned ESceneSectorTool::RemoveEmptySectors()
{
    if (Scene->locked() || !IsEditable() || UI->GetEState() != esEditScene) return 0;
    ObjectList empty;
    unsigned linked = 0;
    for (auto* item : m_Objects)
    {
        auto* sector = static_cast<CSector*>(item);
        if (!sector->sector_items.empty() || sector->IsDeleted()) continue;
        bool portal = false;
        for (auto* candidate : Scene->ListObj(OBJCLASS_PORTAL))
            portal |= static_cast<CPortal*>(candidate)->UsesSector(sector);
        if (portal) ++linked;
        else empty.push_back(sector);
    }
    if (!empty.empty())
    {
        Scene->UndoSave();
        for (auto* item : empty) { Scene->RemoveObject(item, false, true); xr_delete(item); }
        Scene->Modified();
        Scene->UndoSave();
        UI->UpdateScene(true);
        ExecCommand(COMMAND_UPDATE_PROPERTIES);
    }
    m_AssignmentStatus.sprintf("Removed %u empty sector(s); kept %u with portal links.", unsigned(empty.size()), linked);
    Msg("[Sectors] %s", m_AssignmentStatus.c_str());
    return unsigned(empty.size());
}
