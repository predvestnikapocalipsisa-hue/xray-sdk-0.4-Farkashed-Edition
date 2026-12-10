#include "stdafx.h"
#include "../../../XrEUI/ModernPanel.h"
namespace MP = ModernUI::Panel;

UISectorTool::UISectorTool()
{
    m_Edit = false;
    m_CreateNewMultiple = false;
    m_CreateNewSingle = false;
    m_MeshAdd = true;
    m_BoxPick = false;
}

UISectorTool::~UISectorTool()
{
}
void UISectorTool::Draw()
{
    auto* tool = dynamic_cast<ESceneSectorTool*>(Scene->GetOTool(OBJCLASS_SECTOR));
    if (!tool) return;
    CSector* target = nullptr;
    CSector* selectedSector = nullptr;
    unsigned selectedSectors = 0, emptySectors = 0;
    for (auto* item : Scene->ListObj(OBJCLASS_SECTOR))
    {
        auto* sector = static_cast<CSector*>(item);
        if (sector->IsDeleted()) continue;
        if (sector->Selected()) { selectedSector = sector; ++selectedSectors; }
        int meshes = 0;
        sector->GetCounts(nullptr, &meshes, nullptr);
        if (!meshes) ++emptySectors;
    }
    target = static_cast<CSector*>(Scene->FindObjectByName(m_TargetSector, OBJCLASS_SECTOR));
    if ((!target || !m_SelectObjects) && selectedSectors == 1) target = selectedSector;
    if (target && target->IsDeleted()) target = nullptr;
    if (target) xr_strcpy(m_TargetSector, sizeof(m_TargetSector), target->GetName());
    else m_TargetSector[0] = 0;

    ObjectList selected;
    tool->SelectedGeometry(selected);
    unsigned selectedMeshes = 0;
    for (auto* item : selected) selectedMeshes += static_cast<CSceneObject*>(item)->Meshes()->size();
    const bool canEdit = !Scene->locked() && tool->IsEditable() && UI->GetEState() == esEditScene;

    if (MP::BeginSection("Sectors", "cls_sector"))
    {
        if (MP::Segmented("selection", "Objects", "Sectors", &m_SelectObjects,
            "Pick objects to assign, without leaving this panel", "Pick a sector in the viewport"))
            ExecCommand(COMMAND_CHANGE_ACTION, etaSelect);
        MP::Hint(m_SelectObjects ? "Pick objects here. Ctrl: add, Alt: remove." : "Pick a sector, or choose one from the list.");
        ImGui::TextDisabled("Selected: %u objects / %u meshes", unsigned(selected.size()), selectedMeshes);
        MP::Caption("Destination sector");
        ImGui::SetNextItemWidth(-1.f);
        if (ImGui::BeginCombo("##destination", target ? target->GetName() : "Choose a sector..."))
        {
            ImGui::SetNextItemWidth(-1.f);
            ImGui::InputTextWithHint("##filter", "Search sectors...", m_SectorFilter, sizeof(m_SectorFilter));
            for (auto* item : Scene->ListObj(OBJCLASS_SECTOR))
            {
                auto* sector = static_cast<CSector*>(item);
                if (sector->IsDeleted()) continue;
                xr_string name = sector->GetName(), filter = m_SectorFilter;
                xr_strlwr(name); xr_strlwr(filter);
                if (!filter.empty() && name.find(filter) == xr_string::npos) continue;
                int meshes = 0;
                sector->GetCounts(nullptr, &meshes, nullptr);
                xr_string label;
                label.sprintf("%s (%d meshes)###%s", sector->GetName(), meshes, sector->GetName());
                if (ImGui::Selectable(label.c_str(), sector == target))
                {
                    target = sector;
                    xr_strcpy(m_TargetSector, sizeof(m_TargetSector), sector->GetName());
                    Scene->SelectObjects(false, OBJCLASS_SECTOR);
                    sector->Select(TRUE);
                    UI->UpdateScene();
                    ExecCommand(COMMAND_UPDATE_PROPERTIES);
                }
            }
            ImGui::EndCombo();
        }
        ImGui::BeginDisabled(!canEdit || !target || selected.empty());
        if (MP::Action(m_OnlyUnassigned ? "Assign selected here" : "Move selected here", "ArrowRight",
            "Assign every mesh of the selected objects. Existing assignments are moved to the destination.", MP::Primary))
            tool->AssignSelected(target, m_OnlyUnassigned);
        ImGui::EndDisabled();
        MP::Toggle("Only unassigned meshes", &m_OnlyUnassigned, "Keep all existing sector assignments");
        MP::BeginRow(2);
        ImGui::BeginDisabled(!canEdit || selected.empty());
        if (MP::Action("Unassign", "Unlink", "Remove selected objects from all sectors; keep the objects")) tool->AssignSelected(nullptr);
        ImGui::EndDisabled();
        ImGui::BeginDisabled(!target);
        if (MP::Action("Select contents", "Select", "Select all objects belonging to the destination sector"))
        { tool->SelectSectorObjects(target); m_SelectObjects = true; ExecCommand(COMMAND_CHANGE_ACTION, etaSelect); }
        ImGui::EndDisabled();
        MP::EndRow();

        MP::Divider();
        ImGui::SetNextItemWidth(-1.f);
        ImGui::InputTextWithHint("##sector name", "New sector name (optional)", m_NewSectorName, sizeof(m_NewSectorName));
        ImGui::BeginDisabled(!canEdit || selected.empty());
        if (MP::Action("Create from selected", "Plus", "Create one sector and move all selected objects into it. Undo is available."))
            if (auto* created = tool->CreateSector(m_NewSectorName, true))
            { xr_strcpy(m_TargetSector, sizeof(m_TargetSector), created->GetName()); m_NewSectorName[0] = 0; }
        ImGui::EndDisabled();
        if (emptySectors)
        {
            xr_string label;
            label.sprintf("Clean up empty sectors (%u)", emptySectors);
            ImGui::BeginDisabled(!canEdit);
            if (MP::Action(label.c_str(), "Delete", "Remove empty sectors without portal links. Portal-linked sectors are kept."))
            { tool->RemoveEmptySectors(); target = nullptr; }
            ImGui::EndDisabled();
        }
        if (tool->AssignmentStatus()[0]) MP::Hint(tool->AssignmentStatus());
        if (MP::Action("Validate Sectors", "Success", "Check sector geometry and portal links")) PortalUtils.Validate(true);
        MP::EndSection();
    }
    if (MP::BeginSection("More sector tools", "Build", nullptr, false))
    {
        ImGui::BeginDisabled(!canEdit);
        if (MP::Action("Create empty sector", "Plus", "Create an empty destination to fill later"))
            if (auto* created = tool->CreateSector(m_NewSectorName, false))
            { xr_strcpy(m_TargetSector, sizeof(m_TargetSector), created->GetName()); m_NewSectorName[0] = 0; target = created; }
        ImGui::BeginDisabled(!target);
        int targetMeshes = 0;
        if (target) target->GetCounts(nullptr, &targetMeshes, nullptr);
        ImGui::BeginDisabled(targetMeshes == 0);
        if (MP::Action("Capture inside volume", "Bounds", "Assign free geometry inside the destination's volume"))
        { target->CaptureInsideVolume(); Scene->UndoSave(); }
        if (MP::Action("Distribute inside objects", "Layers", "Distribute meshes inside the destination sector"))
        { target->DistributeInsideObjects(); Scene->UndoSave(); }
        ImGui::EndDisabled();
        bool autoAssign = target && tool->GetCurrentSector() == target;
        if (MP::Toggle("Assign new objects here", &autoAssign, "Newly placed objects go to this sector"))
            tool->SetAutoSector(autoAssign ? target : nullptr);
        ImGui::EndDisabled();
        MP::Caption("Default sector");
        MP::BeginRow(2);
        if (MP::Action("Create", "Plus", "Capture currently unassigned geometry in the default sector")) PortalUtils.CreateDefaultSector();
        if (MP::Action("Remove", "Delete", "Remove the default sector", MP::Danger)) PortalUtils.RemoveDefaultSector();
        MP::EndRow();
        if (MP::Action("Paint meshes", "Select", "Switch to assigning individual meshes with clicks or a selection rectangle"))
            ExecCommand(COMMAND_CHANGE_ACTION, etaAdd);
        if (m_Edit)
        {
            MP::Segmented("meshes", "Add meshes", "Remove meshes", &m_MeshAdd);
            MP::Toggle("Move existing assignments", &m_ReassignExisting, "Picked meshes can move from another sector");
            MP::Toggle("Box Pick", &m_BoxPick, "Assign meshes inside a selection rectangle");
            if (MP::Toggle("New sector per mesh", &m_CreateNewSingle)) m_CreateNewMultiple = false;
            if (MP::Toggle("New sectors from object", &m_CreateNewMultiple)) m_CreateNewSingle = false;
            if (m_CreateNewSingle || m_CreateNewMultiple) m_BoxPick = false;
        }
        ImGui::EndDisabled();
        MP::EndSection();
    }
}
