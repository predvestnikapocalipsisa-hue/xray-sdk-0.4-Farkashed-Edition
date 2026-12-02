#include "stdafx.h"
#include "UIWelcome.h"
#include "UIStatusBar.h"
#include "UISceneTabBar.h"
#include "UICommandPalette.h"
#include "../../XrEUI/ModernUI.h"
#include "../../XrEUI/imgui_internal.h"

void UIWelcome::Draw()
{
	const ImGuiWindow *render = ImGui::FindWindowByName("Render");
	const bool empty = !Scene->ObjCount() && Tools->m_LastFileName.empty() && UI->GetEState() == esEditScene;
	if (!empty)
		m_Dismissed = false;
	const float dpi = XrUIManager::GetUIScale();
	const bool fits = render && render->WasActive && !render->Hidden && render->Size.x > 520.f * dpi && render->Size.y > 420.f * dpi;
	const bool wanted = empty && !m_Dismissed && fits && !UI->ProgressLast();
	m_Phase = ModernUI::Step(m_Phase, wanted ? 1.f : 0.f, wanted ? 7.f : 18.f);
	if (m_Phase <= 0.f || !fits)
		return;

	const ImGuiStyle &style = ImGui::GetStyle();
	const int recent = _min(5, int(EPrefs->scene_recent_list.size()));
	const float row = 46.f * dpi, header = 74.f * dpi, buttons = 58.f * dpi;
	const ImVec2 size(460.f * dpi, header + _max(1, recent) * row + buttons + 16.f * dpi);
	const float ease = ModernUI::EaseOut(m_Phase);
	const ImVec2 pos(floorf(render->Pos.x + (render->Size.x - size.x) * 0.5f), floorf(render->Pos.y + (render->Size.y - size.y) * 0.5f + (1.f - ease) * 24.f * dpi));
	const ImVec2 max(pos.x + size.x, pos.y + size.y);
	ImGui::SetNextWindowPos(pos);
	ImGui::SetNextWindowSize(size);
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, style.Alpha * m_Phase);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::Begin("##welcome", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
		ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | (wanted ? 0 : ImGuiWindowFlags_NoInputs));
	ImDrawList *draw = ImGui::GetWindowDrawList();
	const float rounding = 14.f * dpi, font = ImGui::GetFontSize();
	ImVec4 back = style.Colors[ImGuiCol_WindowBg];
	back.w = 0.94f;
	draw->PushClipRectFullScreen();
	ModernUI::Shadow(draw, pos, max, rounding, 22.f * dpi);
	draw->AddRectFilled(pos, max, ImGui::GetColorU32(back), rounding);
	draw->AddRect(pos, max, ImGui::GetColorU32(ImGuiCol_Border, 0.9f), rounding);
	draw->PopClipRect();

	draw->AddText(ImGui::GetFont(), font * 1.35f, ImVec2(pos.x + 24.f * dpi, pos.y + 18.f * dpi), ImGui::GetColorU32(ImGuiCol_Text), "Level Editor");
	draw->AddText(ImVec2(pos.x + 24.f * dpi, pos.y + 24.f * dpi + font * 1.35f), ImGui::GetColorU32(ImGuiCol_TextDisabled), recent ? "Continue with a recent level or start a new one" : "Open a level or start a new one");
	ImGui::SetCursorScreenPos(ImVec2(max.x - 42.f * dpi, pos.y + 16.f * dpi));
	if (ModernUI::IconButton("close", "Close", 26.f * dpi, "Hide"))
		m_Dismissed = true;

	xr_string load;
	if (!recent)
		draw->AddText(ImVec2(pos.x + 24.f * dpi, pos.y + header + 12.f * dpi), ImGui::GetColorU32(ImGuiCol_TextDisabled), "There are no recent levels yet.");
	for (int i = 0; i < recent; ++i)
	{
		// Rows come one after another
		const float appear = ModernUI::EaseOut(clampr(m_Phase * 1.7f - i * 0.13f, 0.f, 1.f));
		const xr_string path = EPrefs->scene_recent_list[i];
		ImGui::PushID(i);
		const ImVec2 p(pos.x + 14.f * dpi, pos.y + header + i * row), end(max.x - 14.f * dpi, p.y + row - 4.f * dpi);
		ImGui::SetCursorScreenPos(p);
		if (ImGui::InvisibleButton("level", ImVec2(end.x - p.x, end.y - p.y)))
			load = path;
		const bool hovered = ImGui::IsItemHovered();
		const float over = ModernUI::AnimateState(ImGui::GetStateStorage(), ImGui::GetID("over"), hovered);
		const float shift = (1.f - appear) * 16.f * dpi + over * 3.f * dpi;
		if (over > 0.f)
			draw->AddRectFilled(p, end, ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_HeaderHovered], over * appear)), 8.f * dpi);
		const float tile = 30.f * dpi, ty = p.y + (end.y - p.y - tile) * 0.5f;
		draw->AddRectFilled(ImVec2(p.x + 8.f * dpi + shift, ty), ImVec2(p.x + 8.f * dpi + shift + tile, ty + tile), ImGui::GetColorU32(ImGuiCol_CheckMark, (0.14f + 0.14f * over) * appear), 7.f * dpi);
		ModernUI::DrawPath(ModernUI::IconPath("Folder"), ImVec2(p.x + 15.f * dpi + shift, ty + 7.f * dpi), 16.f * dpi, ImGui::GetColorU32(ImGuiCol_CheckMark, appear), draw);
		draw->PushClipRect(p, end, true);
		const xr_string name = XrUIManager::ConvertCP1251ToUTF8(UISceneTabBar::NameFromPath(path.c_str()).c_str());
		const xr_string full = XrUIManager::ConvertCP1251ToUTF8(path.c_str());
		draw->AddText(ImVec2(p.x + 50.f * dpi + shift, p.y + 4.f * dpi), ImGui::GetColorU32(ImGuiCol_Text, appear), name.c_str());
		draw->AddText(ImGui::GetFont(), font * 0.82f, ImVec2(p.x + 50.f * dpi + shift, p.y + 6.f * dpi + font), ImGui::GetColorU32(ImGuiCol_TextDisabled, appear), full.c_str());
		draw->PopClipRect();
		ImGui::PopID();
	}

	const float y = max.y - buttons - 2.f * dpi;
	const float width = (size.x - 28.f * dpi - 16.f * dpi) / 3.f;
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.f * dpi, 8.f * dpi));
	ImGui::SetCursorScreenPos(ImVec2(pos.x + 14.f * dpi, y + 12.f * dpi));
	const bool open = ImGui::Button("Open level...", ImVec2(width, 0));
	ImGui::SameLine(0, 8.f * dpi);
	if (ImGui::Button("Empty scene", ImVec2(width, 0)))
		m_Dismissed = true;
	ImGui::SameLine(0, 8.f * dpi);
	if (ImGui::Button("Commands", ImVec2(width, 0)))
		UICommandPalette::Open();
	ImGui::PopStyleVar();
	ImGui::End();
	ImGui::PopStyleVar(3);

	// Work in the viewport means that the card is not needed
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	if (wanted && ImGui::IsMouseClicked(0) && mouse.x > render->Pos.x && mouse.y > render->Pos.y + 60.f * dpi && mouse.x < render->Pos.x + render->Size.x && mouse.y < render->Pos.y + render->Size.y &&
		(mouse.x < pos.x || mouse.y < pos.y || mouse.x > max.x || mouse.y > max.y) && ImGui::GetCurrentContext()->HoveredWindow && ImGui::GetCurrentContext()->HoveredWindow->RootWindow == render->RootWindow)
		m_Dismissed = true;

	if (open && EFS.GetOpenName(EDevice.m_hWnd, _maps_, load) == false)
		load.clear();
	if (!load.empty() && ExecCommand(COMMAND_LOAD, load))
		UISceneTabBar::ReplaceActiveScene(load.c_str(), nullptr);
}
