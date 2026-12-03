#include "stdafx.h"
#include "../../../XrEUI/ModernPanel.h"
namespace MP = ModernUI::Panel;

UILightTool::UILightTool()
{
}

UILightTool::~UILightTool()
{
}

void UILightTool::Draw()
{
	if (MP::BeginSection("Affect in D3D", "cls_light"))
	{
		MP::BeginRow(2);
		if (MP::Action("Enable Selected", "Eye", "The selected lights light the viewport"))
			UseInD3D(false, true);
		if (MP::Action("Enable All", "Eye", "Every light lights the viewport"))
			UseInD3D(true, true);
		if (MP::Action("Disable Selected", "EyeOff", "The selected lights do not light the viewport"))
			UseInD3D(false, false);
		if (MP::Action("Disable All", "EyeOff", "No light lights the viewport"))
			UseInD3D(true, false);
		MP::EndRow();
		MP::EndSection();
	}
}

void UILightTool::UseInD3D(bool bAll, bool bFlag)
{
	ObjectIt _F = Scene->FirstObj(OBJCLASS_LIGHT);
	ObjectIt _E = Scene->LastObj(OBJCLASS_LIGHT);
	for (; _F != _E; _F++)
	{
		CLight *L = (CLight *)*_F;
		if (bAll)
		{
			L->AffectD3D(bFlag);
		}
		else
		{
			if (L->Selected() && L->Visible())
				L->AffectD3D(bFlag);
		}
	}
	UI->RedrawScene();
}
