#include "stdafx.h"
#include "../../XrEUI/ModernUI.h"
#include "../../XrEUI/imgui_internal.h"
#include "../../XrECore/Editor/SDKScriptHost.h"
#include "UIStatusBar.h"

// Inspector: the current tool and the objects selected with it.
// Level: settings of the level itself. They used to share one window with the selection.

namespace
{
// A card at the top of a panel: icon, title and a line under it
void HeaderCard(LPCSTR icon, LPCSTR title, LPCSTR note)
{
	const float dpi = XrUIManager::GetUIScale(), height = 46.f * dpi, font = ImGui::GetFontSize();
	const ImGuiStyle &style = ImGui::GetStyle();
	const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
	ImDrawList *draw = ImGui::GetWindowDrawList();
	const ImVec2 p = ImGui::GetCursorScreenPos();
	const float width = ImGui::GetContentRegionAvail().x;
	const ImVec2 end(p.x + width, p.y + height);
	draw->AddRectFilled(p, end, ImGui::GetColorU32(ModernUI::Alpha(accent, .10f)), style.FrameRounding + 2.f * dpi);
	draw->AddRect(p, end, ImGui::GetColorU32(ModernUI::Alpha(accent, .28f)), style.FrameRounding + 2.f * dpi);
	// The icon sits on its own round plate
	const float plate = 30.f * dpi, glyph = 17.f * dpi;
	const ImVec2 center(p.x + 8.f * dpi + plate * .5f, p.y + height * .5f);
	draw->AddCircleFilled(center, plate * .5f, ImGui::GetColorU32(ModernUI::Alpha(accent, .22f)), 32);
	if (LPCSTR path = icon ? ModernUI::IconPath(icon) : nullptr)
		ModernUI::DrawPath(path, ImVec2(center.x - glyph * .5f, center.y - glyph * .5f), glyph, ImGui::GetColorU32(accent), draw);
	const float x = center.x + plate * .5f + 9.f * dpi, right = end.x - 8.f * dpi;
	ImGui::PushFont(ModernUI::BoldFont());
	const ImVec2 titleSize = ImGui::CalcTextSize(title);
	ImGui::RenderTextEllipsis(draw, ImVec2(x, p.y + height * .5f - font - 1.f * dpi), ImVec2(right, p.y + height * .5f), right, right, title, nullptr, &titleSize);
	ImGui::PopFont();
	ImGui::PushStyleColor(ImGuiCol_Text, style.Colors[ImGuiCol_TextDisabled]);
	ImGui::RenderTextEllipsis(draw, ImVec2(x, p.y + height * .5f + 1.f * dpi), ImVec2(right, end.y), right, right, note, nullptr, nullptr);
	ImGui::PopStyleColor();
	if (titleSize.x > right - x && ImGui::IsMouseHoveringRect(p, end))
		ImGui::SetTooltip("%s", title);
	ImGui::Dummy(ImVec2(width, height));
	ImGui::Dummy(ImVec2(0, 3.f * dpi));
}

// Nothing to show: a quiet hint in the middle instead of an empty list
void EmptyHint(LPCSTR icon, LPCSTR text, LPCSTR note)
{
	const float dpi = XrUIManager::GetUIScale();
	const ImVec2 available = ImGui::GetContentRegionAvail();
	if (available.y < 110.f * dpi)
		return;
	ImDrawList *draw = ImGui::GetWindowDrawList();
	const float size = 40.f * dpi;
	const ImVec2 center(ImGui::GetCursorScreenPos().x + available.x * .5f, ImGui::GetCursorScreenPos().y + _min(available.y * .35f, 150.f * dpi));
	ModernUI::DrawPath(ModernUI::IconPath(icon), ImVec2(center.x - size * .5f, center.y - size), size, ImGui::GetColorU32(ImGuiCol_TextDisabled, .5f), draw);
	const ImVec2 textSize = ImGui::CalcTextSize(text);
	draw->AddText(ImVec2(floorf(center.x - textSize.x * .5f), floorf(center.y + 10.f * dpi)), ImGui::GetColorU32(ImGuiCol_Text, .8f), text);
	const ImVec2 noteSize = ImGui::CalcTextSize(note);
	draw->AddText(ImVec2(floorf(center.x - noteSize.x * .5f), floorf(center.y + 14.f * dpi + textSize.y)), ImGui::GetColorU32(ImGuiCol_TextDisabled), note);
}

LPCSTR LevelName()
{
	static string_path name;
	const xr_string &file = LTools->m_LastFileName;
	if (file.empty())
		return "Untitled level";
	LPCSTR slash = strrchr(file.c_str(), '\\');
	xr_strcpy(name, XrUIManager::ConvertCP1251ToUTF8(slash ? slash + 1 : file.c_str()).c_str());
	if (char *dot = strrchr(name, '.'))
		*dot = 0;
	return name;
}
} // namespace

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
		if (ImGui::Begin("Inspector###Properties", &bOpen))
			DrawInspector();
		ImGui::End();
	}
	if (ImGui::Begin("Level###Level"))
		DrawLevel();
	ImGui::End();
}

void UILPropertiesFrom::DrawInspector()
{
	const float dpi = XrUIManager::GetUIScale();
	const ObjClassID id = LTools->CurrentClassID();
	ESceneToolBase *tool = Scene->GetTool(id);
	ESceneCustomOTool *objects = Scene->GetOTool(id);
	int selected = 0;
	CCustomObject *single = nullptr;
	if (objects)
		for (CCustomObject *object : objects->GetObjects())
			if (object->Selected())
			{
				single = object;
				++selected;
			}
	string256 title, note;
	LPCSTR desc = tool ? tool->ClassDesc() : "Tool";
	if (selected == 1)
	{
		xr_strcpy(title, XrUIManager::ConvertCP1251ToUTF8(single->GetName()).c_str());
		xr_strcpy(note, desc);
	}
	else if (selected > 1)
	{
		xr_sprintf(title, "%d objects", selected);
		xr_sprintf(note, "%s, editing together", desc);
	}
	else
	{
		xr_strcpy(title, desc);
		xr_strcpy(note, objects ? "Nothing is selected" : "Settings of the tool");
	}
	HeaderCard(ObjectClassIcon(id), title, note);

	static char filter[64] = {};
	ModernUI::SearchField("##inspector filter", "Find a property", filter, sizeof(filter), ImGui::GetContentRegionAvail().x);
	ImGui::Dummy(ImVec2(0, 3.f * dpi));
	UIPropertiesForm *props = LTools->GetProperties();
	if (!props->HasItems())
		EmptyHint("Select", "Select an object", "Its properties appear here");
	props->SetFilter(filter);
	props->Draw();
	SDKScript::DrawProperties();
}

void UILPropertiesFrom::DrawLevel()
{
	const float dpi = XrUIManager::GetUIScale();
	HeaderCard("Globe", LevelName(), "Build options and usage of the level");
	static char filter[64] = {};
	ModernUI::SearchField("##level filter", "Find a setting", filter, sizeof(filter), ImGui::GetContentRegionAvail().x);
	ImGui::Dummy(ImVec2(0, 3.f * dpi));
	UIPropertiesForm *props = LTools->GetLevelProperties();
	props->SetFilter(filter);
	props->Draw();
}
