#include "stdafx.h"
#include "../../../XrEUI/ModernPanel.h"
namespace MP = ModernUI::Panel;

UIAIMapTool::UIAIMapTool()
{
	m_Mode = mdAppend;
	m_AutoLink = true;
	m_IgnoreConstraints = false;
	m_IgnoreMaterialsListSelected = 0;
	m_ChooseIgnoreMaterials = false;
	m_ForbiddenMaterialsListSelected = 0;
	m_ChooseForbiddenMaterials = false;
}

UIAIMapTool::~UIAIMapTool()
{
}

void UIAIMapTool::Draw()
{
	if (MP::BeginSection("Generation", "Wand"))
	{
		MP::BeginRow(2);
		if (MP::Action("Generate Full", "Wand", "Build the AI map over the whole level", MP::Primary))
			tool->GenerateMap(false);
		if (MP::Action("Generate Selected", "Wand", "Build the AI map over the selected objects only"))
			tool->GenerateMap(true);
		if (MP::Action("Smooth Selected", "Motion", "Smooth the heights of the selected nodes"))
			tool->SmoothNodes();
		if (MP::Action("Reset Selected", "Refresh", "Reset the selected nodes"))
			tool->ResetNodes();
		MP::EndRow();
		if (MP::Action("Clear AI Map", "Delete", "Remove every node of the AI map", MP::Danger))
		{
			if (ELog.DlgMsg(mtConfirmation, mbYes | mbNo, "Are you sure to clear AI Map?") == mrYes)
			{
				tool->Clear();
				Scene->UndoSave();
			}
		}
		MP::Divider();
		MP::Toggle("Ignore Constraints", &m_IgnoreConstraints, "New nodes are added without the checks of the constraints");
		MP::Toggle("Auto Link", &m_AutoLink, "New nodes are linked to their neighbours");
		MP::EndSection();
	}
	if (MP::BeginSection("Links", "Link"))
	{
		static const char *modes[] = {"Add", "Delete", "Invert"};
		static const char *tips[] = {"The arrows add links of the selected nodes", "The arrows delete links of the selected nodes", "The arrows invert links of the selected nodes"};
		int mode = m_Mode == mdAppend ? 0 : m_Mode == mdRemove ? 1 : 2;
		if (MP::Segmented("link mode", modes, 3, &mode, tips))
			m_Mode = mode == 0 ? mdAppend : mode == 1 ? mdRemove : mdInvert;
		MP::BeginRow(3, 30.f);
		MP::Blank();
		if (MP::Action("##forward", "ArrowUp", "Forward side"))
			SideClick(1);
		MP::Blank();
		if (MP::Action("##left", "ArrowLeft", "Left side"))
			SideClick(0);
		if (MP::Action("##all", "Target", "All four sides"))
			SideClick(4);
		if (MP::Action("##right", "ArrowRight", "Right side"))
			SideClick(2);
		MP::Blank();
		if (MP::Action("##back", "ArrowDown", "Back side"))
			SideClick(3);
		MP::Blank();
		MP::EndRow();
		MP::Caption("Select nodes by the number of links");
		MP::BeginRow(3, 50.f);
		static const char *counts[] = {"0 links", "1 link", "2 links"};
		for (int links = 0; links < 3; ++links)
			if (MP::Action(counts[links], "Select", "Select the nodes with this number of links"))
			{
				tool->SelectNodesByLink(links);
				Scene->UndoSave();
				UI->RedrawScene();
			}
		MP::EndRow();
		MP::EndSection();
	}
	string16 count;
	xr_sprintf(count, "%d", int(m_IgnoreMaterialsList.size()));
	if (MP::BeginSection("Ignored materials", "Filter", count, !m_IgnoreMaterialsList.empty()))
	{
		MP::BeginRow(2, 70.f);
		if (MP::Action("Add...", "Plus", "Nodes are not built on the chosen material"))
		{
			UIChooseForm::SelectItem(smGameMaterial, 1, 0, 0, 0, 0, 0, 0);
			m_ChooseIgnoreMaterials = true;
		}
		if (MP::Action("Clear", "Delete", "Forget every ignored material", MP::Danger, !m_IgnoreMaterialsList.empty()))
		{
			m_IgnoreMaterialsListSelected = 0;
			m_IgnoreMaterialsList.clear();
			tool->m_ignored_materials.clear();
		}
		MP::EndRow();
		if (m_IgnoreMaterialsList.empty())
			MP::Hint("No materials are ignored");
		else
		{
			ImGui::SetNextItemWidth(-1);
			ImGui::ListBox(
				"##mat_list_box", &m_IgnoreMaterialsListSelected, [](void *data, int ind, const char **out) -> bool
				{*out = reinterpret_cast<xr_vector<xr_string>*>(data)->at(ind).c_str();  return true; },
				reinterpret_cast<void *>(&this->m_IgnoreMaterialsList), m_IgnoreMaterialsList.size(), _min(int(m_IgnoreMaterialsList.size()), 6));
		}
		MP::EndSection();
	}
	xr_sprintf(count, "%d", int(m_ForbiddenMaterialsList.size()));
	if (MP::BeginSection("Forbidden materials", "Close", count, !m_ForbiddenMaterialsList.empty()))
	{
		MP::BeginRow(2, 70.f);
		if (MP::Action("Add...##forbidden_material", "Plus", "Nodes never stand on the chosen material"))
		{
			UIChooseForm::SelectItem(smGameMaterial, 1, 0, 0, 0, 0, 0, 0);
			m_ChooseForbiddenMaterials = true;
		}
		if (MP::Action("Clear##forbidden_material", "Delete", "Forget every forbidden material", MP::Danger, !m_ForbiddenMaterialsList.empty()))
		{
			m_ForbiddenMaterialsListSelected = 0;
			m_ForbiddenMaterialsList.clear();
			tool->m_forbidden_materials.clear();
		}
		MP::EndRow();
		if (m_ForbiddenMaterialsList.empty())
			MP::Hint("No materials are forbidden");
		else
		{
			ImGui::SetNextItemWidth(-1);
			ImGui::ListBox(
				"##forbidden_mat_list_box", &m_ForbiddenMaterialsListSelected, [](void *data, int ind, const char **out) -> bool
				{*out = reinterpret_cast<xr_vector<xr_string>*>(data)->at(ind).c_str();  return true; },
				reinterpret_cast<void *>(&this->m_ForbiddenMaterialsList), m_ForbiddenMaterialsList.size(), _min(int(m_ForbiddenMaterialsList.size()), 6));
		}
		MP::EndSection();
	}
}

//---------------------------------------------------------------------------

static const int idx[5][4] = {
	{0, 1, 2, 3},
	{1, 2, 3, 0},
	{2, 3, 0, 1},
	{3, 0, 1, 2},
	{4, 4, 4, 4},
};

int ConvertV2L(int side)
{
	if (side < 4)
	{
		const Fvector &HPB = EDevice.m_Camera.GetHPB();
		float h = angle_normalize(HPB.x) / PI;
		R_ASSERT((h >= 0.f) && (h <= 2.f));
		if (h > 0.25f && h <= 0.75f)
			return idx[3][side];
		else if (h > 0.75f && h <= 1.25f)
			return idx[2][side];
		else if (h > 1.25f && h <= 1.75f)
			return idx[1][side];
		else
			return idx[0][side];
	}
	else
		return side;
}

static const u8 fl[5] = {
	SAINode::flN1, SAINode::flN2, SAINode::flN3, SAINode::flN4,
	SAINode::flN1 | SAINode::flN2 | SAINode::flN3 | SAINode::flN4,
	//    					 	 SAINode::flN1|SAINode::flN2,SAINode::flN2|SAINode::flN3,
	//    					 	 SAINode::flN3|SAINode::flN4,SAINode::flN4|SAINode::flN1
};
void UIAIMapTool::SideClick(int tag)
{
	ESceneAIMapTool::EMode mode;
	switch (m_Mode)
	{
	case UIAIMapTool::mdAppend:
		mode = ESceneAIMapTool::mdAppend;
		break;
	case UIAIMapTool::mdRemove:
		mode = ESceneAIMapTool::mdRemove;
		break;
	case UIAIMapTool::mdInvert:
		mode = ESceneAIMapTool::mdInvert;
		break;
	}

	tool->MakeLinks(fl[ConvertV2L(tag)], mode, m_IgnoreConstraints);
	Scene->UndoSave();
	UI->RedrawScene();
}
//---------------------------------------------------------------------------
void UIAIMapTool::OnDrawUI()
{
	if (m_ChooseIgnoreMaterials)
	{
		bool result = false;
		xr_string name;
		if (UIChooseForm::GetResult(result, name))
		{
			if (result)
			{
				m_IgnoreMaterialsList.push_back(name);
				SGameMtl *mtl = GMLib.GetMaterial(name.c_str());
				tool->m_ignored_materials.push_back(mtl->GetID());
			}
			m_ChooseIgnoreMaterials = false;
		}
		UIChooseForm::Update();
	}
	if (m_ChooseForbiddenMaterials)
	{
		bool result = false;
		xr_string name;
		if (UIChooseForm::GetResult(result, name))
		{
			if (result)
			{
				SGameMtl *mtl = GMLib.GetMaterial(name.c_str());
				if (mtl && std::find(tool->m_forbidden_materials.begin(), tool->m_forbidden_materials.end(), mtl->GetID()) == tool->m_forbidden_materials.end())
				{
					m_ForbiddenMaterialsList.push_back(name);
					tool->m_forbidden_materials.push_back(mtl->GetID());
				}
			}
			m_ChooseForbiddenMaterials = false;
		}
		UIChooseForm::Update();
	}
}
