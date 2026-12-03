#include "stdafx.h"
#include "UIDOTool.h"
#include "Tools/Details/ESceneDOTools.h"
#include "../../../XrEUI/ModernPanel.h"
namespace MP = ModernUI::Panel;

UIDOTool::UIDOTool()
{
	m_DOShuffle = false;
	strcpy(m_NewMapName, "detail\\detail_build");
	m_NewMapResolution = 2; // 1024x1024
	m_NewMapColor[0] = 0.f; m_NewMapColor[1] = 0.f; m_NewMapColor[2] = 0.f; m_NewMapColor[3] = 1.f;
	m_AutoSlopeDeg = 35.0f;
	m_AutoGrassColor[0] = 1.f; m_AutoGrassColor[1] = 0.f; m_AutoGrassColor[2] = 0.f; m_AutoGrassColor[3] = 1.f;

	m_BrushRadius = 5.0f;
	m_BrushColor[0] = 1.f; m_BrushColor[1] = 0.f; m_BrushColor[2] = 0.f; m_BrushColor[3] = 1.f;
	m_EraserMode = false;
}

UIDOTool::~UIDOTool()
{
}

u32 UIDOTool::GetBrushColor() const
{
	if (m_EraserMode)
		return 0;
	return color_rgba_f(m_BrushColor[0], m_BrushColor[1], m_BrushColor[2], m_BrushColor[3]);
}

void UIDOTool::Draw()
{
	if (MP::BeginSection("Slots", "cls_details"))
	{
		if (MP::Action("First Initialize", "Wand", "Create the slots of the details over the level", MP::Primary))
		{
			if (DM->Initialize())
				Scene->UndoSave();
		}
		MP::BeginRow(2);
		if (MP::Action("Reinitialize All", "Refresh", "Build the slots and their objects again"))
		{
			if (DM->Reinitialize())
				Scene->UndoSave();
		}
		if (MP::Action("Objects Only", "Refresh", "Reinitialize objects only"))
		{
			if (DM->UpdateObjects(true, false))
				Scene->UndoSave();
		}
		if (MP::Action("Selected Slots", "Refresh", "Reinitialize the objects of the selected slots"))
		{
			if (DM->UpdateObjects(false, true))
				Scene->UndoSave();
		}
		if (MP::Action("Update Renderer", "Render", "Rebuild the render cache of the details"))
		{
			DM->InvalidateCache();
			Scene->UndoSave();
		}
		MP::EndRow();
		if (MP::Action("Object List...", "List", "Objects of the details and their order"))
		{
			m_DOShuffle = true;
			UIDOShuffle::Show(DM);
		}
		MP::BeginRow(2);
		if (MP::Action("Clear Slots", "Delete", "Reset every slot", MP::Danger))
		{
			if (ELog.DlgMsg(mtConfirmation, mbYes | mbNo, "Are you sure to reset slots?") == mrYes)
			{
				DM->ClearSlots();
				Scene->UndoSave();
			}
		}
		if (MP::Action("Clear Details", "Delete", "Remove the details of the level", MP::Danger))
		{
			if (ELog.DlgMsg(mtConfirmation, mbYes | mbNo, "Are you sure to clear details?") == mrYes)
			{
				ExecCommand(COMMAND_UPDATE_PROPERTIES);
				DM->Clear();
				Scene->UndoSave();
			}
		}
		MP::EndRow();
		MP::EndSection();
	}

	if (MP::BeginSection("Brush Painting", "Brush"))
	{
		const bool painting = LTools->GetAction() == etaAdd;
		if (painting)
		{
			if (MP::Action("Painting... click to stop", "Stop", "The brush paints in the viewport now", MP::Active))
				LTools->SetAction(etaSelect);
		}
		else if (MP::Action("Start Painting", "Brush", "Paint the map of the details in the viewport", MP::Primary))
			LTools->SetAction(etaAdd);
		MP::Field("Radius");
		ImGui::SliderFloat("##brush radius", &m_BrushRadius, 0.5f, 50.0f, "%.1f m");
		MP::Field("Color");
		ImGui::ColorEdit4("##brush color", m_BrushColor, ImGuiColorEditFlags_NoLabel);
		MP::Toggle("Eraser", &m_EraserMode, "The brush erases. Shift+drag erases too");
		MP::Hint("Drag LMB in the viewport to paint, Shift+drag to erase.");
		MP::EndSection();
	}

	if (MP::BeginSection("Texture Transform", "Transform", nullptr, false))
	{
		bool changed = false;
		MP::Field("Offset X");
		if (ImGui::DragFloat("##offset x", &DM->m_Base.m_Offset.x, 0.5f, -10000.f, 10000.f, "%.2f m")) changed = true;
		MP::Field("Offset Z");
		if (ImGui::DragFloat("##offset z", &DM->m_Base.m_Offset.y, 0.5f, -10000.f, 10000.f, "%.2f m")) changed = true;
		MP::Field("Angle");
		if (ImGui::DragFloat("##angle", &DM->m_Base.m_Angle, 1.0f, -360.f, 360.f, "%.1f deg")) changed = true;

		if (changed)
		{
			if (DM->m_Base.Valid())
			{
				DM->m_Base.CreateRMFromObjects(DM->GetBBox(), *DM->GetSnapList());
				UI->RedrawScene();
			}
		}

		if (MP::Action("Reset Transform", "Refresh", "Zero offset and angle"))
		{
			DM->m_Base.m_Offset.set(0.f, 0.f);
			DM->m_Base.m_Angle = 0.f;
			if (DM->m_Base.Valid())
			{
				DM->m_Base.CreateRMFromObjects(DM->GetBBox(), *DM->GetSnapList());
				UI->RedrawScene();
			}
		}
		MP::EndSection();
	}

	if (MP::BeginSection("Vegetation Map", "Image", nullptr, false))
	{
		MP::Field("Name");
		ImGui::InputText("##map name", m_NewMapName, sizeof(m_NewMapName));
		const char *resolutions[] = {"256x256", "512x512", "1024x1024", "2048x2048"};
		MP::Field("Resolution");
		ImGui::Combo("##resolution", &m_NewMapResolution, resolutions, 4);

		u32 res_val = 1024;
		if (m_NewMapResolution == 0) res_val = 256;
		else if (m_NewMapResolution == 1) res_val = 512;
		else if (m_NewMapResolution == 2) res_val = 1024;
		else if (m_NewMapResolution == 3) res_val = 2048;

		MP::Field("Fill");
		ImGui::ColorEdit4("##fill color", m_NewMapColor, ImGuiColorEditFlags_NoLabel);

		if (MP::Action("Create Blank Map", "Plus", "A new map filled with the color, painting starts at once"))
		{
			u32 clr = color_rgba_f(m_NewMapColor[0], m_NewMapColor[1], m_NewMapColor[2], m_NewMapColor[3]);
			if (DM->CreateNewBaseTexture(m_NewMapName, res_val, res_val, clr))
			{
				Scene->UndoSave();
				LTools->SetAction(etaAdd);
			}
		}

		MP::Caption("Auto-generate from terrain");
		MP::Field("Max slope");
		ImGui::SliderFloat("##max slope", &m_AutoSlopeDeg, 0.0f, 60.0f, "%.1f deg");
		MP::Field("Grass");
		ImGui::ColorEdit4("##grass color", m_AutoGrassColor, ImGuiColorEditFlags_NoLabel);

		if (MP::Action("Auto-Generate Map", "Wand", "Grass grows where the terrain is not steeper than the slope", MP::Primary))
		{
			u32 g_clr = color_rgba_f(m_AutoGrassColor[0], m_AutoGrassColor[1], m_AutoGrassColor[2], m_AutoGrassColor[3]);
			if (DM->AutoGenerateBaseTexture(m_NewMapName, res_val, res_val, m_AutoSlopeDeg, g_clr))
				Scene->UndoSave();
		}
		MP::EndSection();
	}
}

void UIDOTool::OnDrawUI()
{
	if (m_DOShuffle)
	{
		if (UIDOShuffle::GetResult())
		{
			m_DOShuffle = false;
		}
		UIDOShuffle::Update();
	}
}
