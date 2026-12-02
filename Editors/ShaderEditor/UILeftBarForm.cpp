#include "stdafx.h"

UILeftBarForm::UILeftBarForm()
{
}

UILeftBarForm::~UILeftBarForm()
{
}

void UILeftBarForm::Draw()
{
	const bool embedded = MainForm && MainForm->IsEmbedded();
	ImGui::Begin(embedded ? "Shaders###ShaderItems" : "LeftBar", 0);

	if (ImGui::BeginTabBar("##tabs", ImGuiTabBarFlags_TabListPopupButton | ImGuiTabBarFlags_FittingPolicyScroll))
	{
		for (auto &tool : STools->m_Tools)
		{
			const char *name = tool.second->ToolsName();
			if (ImGui::BeginTabItem(name))
			{

				if (STools->m_Current != tool.second)
				{
					STools->OnChangeEditor(tool.second);
				}
				ImGui::BeginChild("main", ImVec2(0, 0), false, 0);

				if (!embedded && !STools->m_PreviewProps->Empty())
				{
					ImGui::SetNextItemOpen(true, ImGuiCond_Once);
					if (ImGui::TreeNode("Preview"))
					{
						STools->m_PreviewProps->Draw();
						ImGui::TreePop();
					}
				}
				ImGui::SetNextItemOpen(true, ImGuiCond_Once);
				if (ImGui::TreeNode("Items"))
				{
					ImGui::BeginGroup();
					STools->m_Items->Draw();
					ImGui::EndGroup();
					ImGui::TreePop();
				}
				ImGui::SetNextItemOpen(true, ImGuiCond_Once);
				if (!embedded && ImGui::TreeNode("Item Properties"))
				{
					ImGui::BeginGroup();
					STools->m_ItemProps->Draw();
					ImGui::EndGroup();
					ImGui::TreePop();
				}
				ImGui::EndChild();
				ImGui::EndTabItem();
			}
		}

		ImGui::EndTabBar();
	}

	ImGui::End();
}

void UILeftBarForm::DrawProperties()
{
	if (!MainForm || !MainForm->IsEmbedded())
		return;
	if (ImGui::Begin("Properties###ShaderProperties", 0))
	{
		if (!STools->m_PreviewProps->Empty())
		{
			ImGui::SetNextItemOpen(true, ImGuiCond_Once);
			if (ImGui::CollapsingHeader("Preview"))
				STools->m_PreviewProps->Draw();
		}
		ImGui::SetNextItemOpen(true, ImGuiCond_Once);
		if (ImGui::CollapsingHeader("Item Properties"))
			STools->m_ItemProps->Draw();
	}
	ImGui::End();
}
