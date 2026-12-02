#include "stdafx.h"
#include "../../XrEUI/ModernUI.h"
#include "../../XrECore/Editor/SDKScriptHost.h"
#include "UIStatusBar.h"

UILPropertiesFrom::UILPropertiesFrom()
{
}

UILPropertiesFrom::~UILPropertiesFrom()
{
}

void UILPropertiesFrom::Draw()
{
	if (bOpen)
	{
		if (ImGui::Begin("Properties", &bOpen))
		{
			const float dpi = XrUIManager::GetUIScale();
			static char filter[64] = {};
			ModernUI::SearchField("##filter", "Find a property", filter, sizeof(filter), ImGui::GetContentRegionAvail().x);
			ImGui::Dummy(ImVec2(0, 2.f * dpi));
			if (!UIStatusBar::Selected())
			{
				// Nothing to show: a hint instead of an empty table
				const ImVec2 available = ImGui::GetContentRegionAvail();
				const float icon = 44.f * dpi;
				const ImVec2 center(ImGui::GetCursorScreenPos().x + available.x * 0.5f, ImGui::GetCursorScreenPos().y + _min(available.y * 0.4f, 160.f * dpi));
				if (available.y > 130.f * dpi && !LTools->GetProperties()->HasItems())
				{
					ModernUI::DrawPath(ModernUI::IconPath("Select"), ImVec2(center.x - icon * 0.5f, center.y - icon), icon, ImGui::GetColorU32(ImGuiCol_TextDisabled, 0.5f));
					LPCSTR text = "Select an object";
					const ImVec2 size = ImGui::CalcTextSize(text);
					ImGui::GetWindowDrawList()->AddText(ImVec2(floorf(center.x - size.x * 0.5f), floorf(center.y + 10.f * dpi)), ImGui::GetColorU32(ImGuiCol_TextDisabled), text);
				}
			}
			LTools->GetProperties()->SetFilter(filter);
			LTools->GetProperties()->Draw();
			SDKScript::DrawProperties();
		}
		ImGui::End();
	}
}
