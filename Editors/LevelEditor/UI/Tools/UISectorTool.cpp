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
    if (MP::BeginSection("Sectors", "cls_sector"))
    {
        if (MP::Action("Validate Sectors", "Success", "Check the sectors and report the problems", MP::Primary))
            PortalUtils.Validate(true);
        MP::BeginRow(2);
        if (MP::Action("Capture Volume", "Bounds", "The selected sector takes the objects inside its volume"))
        {
            CSector *S = PortalUtils.GetSelectedSector();
            if (S)
            {
                S->CaptureInsideVolume();
                Scene->UndoSave();
            }
        }
        if (MP::Action("Distribute Objects", "Layers", "Give the objects inside the selected sector to it"))
        {
            CSector *S = PortalUtils.GetSelectedSector();
            if (S)
            {
                S->DistributeInsideObjects();
                Scene->UndoSave();
            }
        }
        MP::EndRow();
        MP::Caption("Default sector");
        MP::BeginRow(2);
        if (MP::Action("Create", "Plus", "Create the default sector"))
        {
            CCustomObject *O = Scene->FindObjectByName(DEFAULT_SECTOR_NAME, OBJCLASS_SECTOR);
            if (O)
                ELog.DlgMsg(mtInformation, "Default sector already present. Remove this and try again.");
            else
            {
                if (!PortalUtils.CreateDefaultSector())
                    ELog.DlgMsg(mtInformation, "Default can't created.");
            }
        }
        if (MP::Action("Remove", "Delete", "Remove the default sector", MP::Danger))
        {
            if (!PortalUtils.RemoveDefaultSector())
                ELog.DlgMsg(mtInformation, "Default sector not found.");
        }
        MP::EndRow();
        MP::EndSection();
    }
    if (m_Edit && MP::BeginSection("Edit", "Build"))
    {
        if (MP::Toggle("New Single (From Mesh)", &m_CreateNewSingle, "A picked mesh makes a new sector"))
            m_CreateNewMultiple = false;
        if (MP::Toggle("New Multiple (From Object)", &m_CreateNewMultiple, "Every mesh of a picked object makes a new sector"))
            m_CreateNewSingle = false;
        MP::Segmented("meshes", "Add meshes", "Remove meshes", &m_MeshAdd, "Picked meshes are added to the sector (M+)", "Picked meshes are removed from the sector (M-)");
        MP::Toggle("Box Pick", &m_BoxPick, "Meshes are picked by a frame");
        if (m_CreateNewSingle || m_CreateNewMultiple)
            m_BoxPick = false;
        MP::EndSection();
    }
}
