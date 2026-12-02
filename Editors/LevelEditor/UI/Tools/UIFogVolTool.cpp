#include "stdafx.h"
#include "../../../XrEUI/ModernPanel.h"
namespace MP = ModernUI::Panel;

UIFogVolTool::UIFogVolTool() {}
UIFogVolTool::~UIFogVolTool() {}

void UIFogVolTool::Draw()
{
	if (MP::BeginSection("Fog Volumes", "cls_fog"))
	{
		MP::BeginRow(2);
		if (MP::Action("Group Selected", "cls_group", "Join the selected fog volumes"))
			ParentTools->GroupSelected();
		if (MP::Action("Ungroup", "Ungroup", "Split the current group"))
			ParentTools->UnGroupCurrent();
		MP::EndRow();
		MP::EndSection();
	}
}
