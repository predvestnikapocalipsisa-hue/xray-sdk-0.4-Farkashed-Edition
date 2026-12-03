#include "stdafx.h"
#include "../../../XrEUI/ModernPanel.h"
namespace MP = ModernUI::Panel;

UIGroupTool::UIGroupTool()
{
	m_ChooseGroup = false;
	m_selPercent = true;
}

UIGroupTool::~UIGroupTool()
{
}

void UIGroupTool::Draw()
{
	if (MP::BeginSection("Commands", "cls_group"))
	{
		MP::BeginRow(2);
		if (MP::Action("Group", "cls_group", "Make a group of the selected objects", MP::Primary))
			ParentTools->GroupObjects();
		if (MP::Action("Ungroup", "Ungroup", "Break the selected groups"))
			ParentTools->UngroupObjects();
		if (MP::Action("Make Thumbnail", "Image", "Thumbnail of the selected group"))
			ParentTools->MakeThumbnail();
		if (MP::Action("Save As...", "Save", "Save the selected group to the library"))
			ParentTools->SaveSelectedObject();
		MP::EndRow();
		MP::EndSection();
	}
	if (MP::BeginSection("Current Object", "Target"))
	{
		MP::Field("Current");
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(m_Current.size() ? m_Current.c_str() : "none");
		MP::BeginRow(2);
		if (MP::Action("Select...", "Folder", "Choose the group to append"))
		{
			UIChooseForm::SelectItem(smGroup, 1, m_Current.c_str());
			m_ChooseGroup = true;
		}
		if (MP::Action("Reload Refs", "Refresh", "Reload the references of the selected groups"))
		{
			ParentTools->ReloadRefsSelectedObject();
			Tools->UpdateProperties(TRUE);
		}
		MP::EndRow();
		MP::EndSection();
	}
	if (MP::BeginSection("Reference Select", "Select"))
	{
		MP::Caption("By the current object");
		MP::BeginRow(2, 70.f);
		if (MP::Action("Select", "Plus", "Select every object with the reference of the current one"))
			SelByRefObject(true);
		if (MP::Action("Deselect", "Minus", "Deselect every object with the reference of the current one"))
			SelByRefObject(false);
		MP::EndRow();
		MP::Caption("By the references of the selection");
		MP::Field("Percent");
		ImGui::SliderFloat("##ref percent", &m_selPercent, 0.f, 100.f, "%.0f %%");
		MP::BeginRow(2, 70.f);
		if (MP::Action("Select only", "Percent", "Select this percent of the objects with the references of the selection, the rest is deselected (=%)"))
			MultiSelByRefObject(true);
		if (MP::Action("Add", "Plus", "Add this percent of the objects with the references of the selection to it (+%)"))
			MultiSelByRefObject(false);
		MP::EndRow();
		MP::EndSection();
	}
	if (MP::BeginSection("Pivot Alignment", "PivotMedian"))
	{
		MP::BeginRow(2);
		if (MP::Action("Center To Group", "PivotMedian", "Move the pivot to the center of the group"))
			ParentTools->CenterToGroup();
		if (MP::Action("Align To Object...", "PivotActive", "Move the pivot to an object"))
			ParentTools->AlignToObject();
		MP::EndRow();
		MP::EndSection();
	}
}

void UIGroupTool::OnDrawUI()
{
	if (m_ChooseGroup)
	{
		xr_string in;
		bool resutl;
		if (UIChooseForm::GetResult(resutl, in))
		{
			if (resutl)
			{
				m_Current = in;
				ParentTools->SetCurrentObject(m_Current.c_str());
			}
			m_ChooseGroup = false;
		}
		UIChooseForm::Update();
	}
}

void UIGroupTool::MultiSelByRefObject(bool clear_prev)
{
	ObjectList objlist;
	LPU32Vec sellist;
	if (Scene->GetQueryObjects(objlist, OBJCLASS_GROUP, 1, 1, -1))
	{
		for (ObjectIt it = objlist.begin(); it != objlist.end(); it++)
		{
			LPCSTR N = ((CGroupObject *)*it)->RefName();
			ObjectIt _F = Scene->FirstObj(OBJCLASS_GROUP);
			ObjectIt _E = Scene->LastObj(OBJCLASS_GROUP);
			for (; _F != _E; _F++)
			{
				CGroupObject *_O = (CGroupObject *)(*_F);
				if ((*_F)->Visible() && _O->RefCompare(N))
				{
					if (clear_prev)
					{
						_O->Select(false);
						sellist.push_back((u32 *)_O);
					}
					else
					{
						if (!_O->Selected())
							sellist.push_back((u32 *)_O);
					}
				}
			}
		}
		std::sort(sellist.begin(), sellist.end());
		sellist.erase(std::unique(sellist.begin(), sellist.end()), sellist.end());
		std::random_shuffle(sellist.begin(), sellist.end());
		int max_k = iFloor(float(sellist.size()) / 100.f * float(m_selPercent) + 0.5f);
		int k = 0;
		for (LPU32It o_it = sellist.begin(); k < max_k; o_it++, k++)
		{
			CGroupObject *_O = (CGroupObject *)(*o_it);
			_O->Select(true);
		}
	}
}

void UIGroupTool::SelByRefObject(bool flag)
{
	ObjectList objlist;

	if (m_Current.empty())
	{
		LPCSTR N = m_Current.c_str();
		ObjectIt _F = Scene->FirstObj(OBJCLASS_GROUP);
		ObjectIt _E = Scene->LastObj(OBJCLASS_GROUP);
		for (; _F != _E; _F++)
		{
			if ((*_F)->Visible())
			{
				CGroupObject *_O = (CGroupObject *)(*_F);
				if (_O->RefCompare(N))
					_O->Select(flag);
			}
		}
	}
}
