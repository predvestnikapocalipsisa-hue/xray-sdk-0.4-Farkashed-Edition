#include "stdafx.h"
#include "../../../XrEUI/ModernPanel.h"
namespace MP = ModernUI::Panel;

UIPortalTool::UIPortalTool()
{
}

UIPortalTool::~UIPortalTool()
{
}

void UIPortalTool::Draw()
{
	if (MP::BeginSection("Portals", "cls_portal"))
	{
		if (MP::Action("Compute All Portals", "Wand", "Destroy every portal and compute them again", MP::Primary))
		{
			if (mrYes == ELog.DlgMsg(mtConfirmation, mbYes | mbNo, "Are you sure want to destroy all existing portals and compute them again?"))
			{
				int cnt = PortalUtils.CalculateAllPortals();
				if (cnt)
					ELog.DlgMsg(mtInformation, "Calculated '%d' portal(s).", cnt);
			}
		}
		MP::BeginRow(2);
		if (MP::Action("Compute Selected", "Wand", "Compute the portals of the selected sectors again"))
		{
			if (mrYes == ELog.DlgMsg(mtConfirmation, mbYes | mbNo, "Are you sure want to destroy all existing portals and compute them again?"))
			{
				int cnt = PortalUtils.CalculateSelectedPortals();
				if (cnt)
					ELog.DlgMsg(mtInformation, "Calculated '%d' portal(s).", cnt);
			}
		}
		if (MP::Action("Invert Orientation", "Swap", "Turn the selected portals the other way"))
		{
			ObjectList lst;
			if (Scene->GetQueryObjects(lst, OBJCLASS_PORTAL, 1, 1, 0))
			{
				for (ObjectIt it = lst.begin(); it != lst.end(); it++)
				{
					CPortal *_O = (CPortal *)*it;
					_O->InvertOrientation(true);
				}
			}
		}
		MP::EndRow();
		if (MP::Action("Remove Similar", "Delete", "Remove portals which repeat others", MP::Danger))
			tool->RemoveSimilar();
		MP::EndSection();
	}
}
