#include "stdafx.h"
#include "UIStatusBar.h"
#include "../../XrEUI/ModernUI.h"

// A collapsible part of the panel, its height is animated
template <class T>
static void Section(LPCSTR name, LPCSTR icon, LPCSTR note, T content)
{
	const float dpi = XrUIManager::GetUIScale(), height = 28.f * dpi, font = ImGui::GetFontSize();
	const ImGuiStyle &style = ImGui::GetStyle();
	ImGuiStorage *storage = ImGui::GetStateStorage();
	ImGui::PushID(name);
	const ImGuiID openKey = ImGui::GetID("open"), heightKey = ImGui::GetID("height");
	bool open = storage->GetBool(openKey, true);
	const ImVec2 p = ImGui::GetCursorScreenPos();
	const float width = ImGui::GetContentRegionAvail().x;
	if (ImGui::InvisibleButton("header", ImVec2(_max(1.f, width), height)))
		storage->SetBool(openKey, open = !open);
	const float over = ModernUI::AnimateState(storage, ImGui::GetID("over"), ImGui::IsItemHovered());
	const float phase = ModernUI::Animate(storage, ImGui::GetID("phase"), open ? 1.f : 0.f, 16.f);
	ImDrawList *draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled(p, ImVec2(p.x + width, p.y + height), ImGui::GetColorU32(ModernUI::Mix(style.Colors[ImGuiCol_FrameBg], style.Colors[ImGuiCol_FrameBgHovered], over)), style.FrameRounding);
	const float y = floorf(p.y + (height - font) * 0.5f);
	ModernUI::Disclosure(draw, ImVec2(p.x + 5.f * dpi, p.y + (height - font * 0.8f) * 0.5f), ImGui::GetColorU32(ImGuiCol_TextDisabled), phase, 0.8f);
	ModernUI::DrawPath(ModernUI::IconPath(icon), ImVec2(p.x + 24.f * dpi, y), font, ImGui::GetColorU32(ImGuiCol_CheckMark), draw);
	draw->AddText(ImVec2(p.x + 32.f * dpi + font, y), ImGui::GetColorU32(ImGuiCol_Text), name);
	if (note && note[0])
	{
		const float size = ImGui::CalcTextSize(note).x;
		draw->AddText(ImVec2(p.x + width - size - 9.f * dpi, y), ImGui::GetColorU32(ImGuiCol_TextDisabled), note);
	}
	if (phase > 0.f)
	{
		float full = storage->GetFloat(heightKey, 0.f);
		const float shown = floorf(full * ModernUI::EaseOut(phase));
		ImGui::PushStyleVar(ImGuiStyleVar_Alpha, style.Alpha * phase);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
		ImGui::BeginChild("content", ImVec2(0, _max(1.f, shown)), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(style.WindowPadding.x + 4.f * dpi, style.WindowPadding.y + 4.f * dpi));
		const float start = ImGui::GetCursorPosY();
		content();
		full = ImGui::GetCursorPosY() - start;
		ImGui::PopStyleVar();
		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar(2);
		storage->SetFloat(heightKey, full);
	}
	ImGui::PopID();
	ImGui::Dummy(ImVec2(0, 2.f * dpi));
}

UILeftBarForm::UILeftBarForm()
{
	m_UseSnapList = false;
	m_SnapListMode = false;
	m_SnapItem_Current = 0;
}

UILeftBarForm::~UILeftBarForm()
{
}

void UILeftBarForm::Draw()
{
	if (!ImGui::Begin("LeftBar", 0))
	{
		ImGui::End();
		return;
	}
	const float dpi = XrUIManager::GetUIScale();
	static char filter[64] = {};
	ModernUI::SearchField("##Find tools", "Find a tool", filter, sizeof(filter), ImGui::GetContentRegionAvail().x);
	ImGui::Dummy(ImVec2(0, 2.f * dpi));
	Section("Tools", "Build", "", [this]() { DrawTools(filter); });
	ObjectList *snap = Scene->GetSnapList(true);
	string32 count;
	xr_sprintf(count, "%d", snap ? int(snap->size()) : 0);
	Section("Snap list", "MSnap", count, [this]() { DrawSnapList(); });
	if (LTools->GetToolForm())
		LTools->GetToolForm()->Draw();
	ImGui::End();
}

void UILeftBarForm::DrawTools(LPCSTR filter)
{
	static const ObjClassID order[] = {
		OBJCLASS_SCENEOBJECT, OBJCLASS_SECTOR, OBJCLASS_LIGHT, OBJCLASS_PORTAL, OBJCLASS_SOUND_SRC, OBJCLASS_GROUP, OBJCLASS_SOUND_ENV, OBJCLASS_PS,
		OBJCLASS_GLOW, OBJCLASS_DO, OBJCLASS_SHAPE, OBJCLASS_AIMAP, OBJCLASS_SPAWNPOINT, OBJCLASS_WM, OBJCLASS_WAY, OBJCLASS_FOG_VOL};
	// The columns are narrow, full names are in the hints
	static LPCSTR names[] = {"Object", "Sector", "Light", "Portal", "Sound", "Group", "Sound env", "Particles", "Glow", "Details", "Shape", "AI map", "Spawn", "Decals", "Way", "Fog"};
	const float dpi = XrUIManager::GetUIScale(), row = 27.f * dpi, gap = 3.f * dpi;
	const ImGuiStyle &style = ImGui::GetStyle();
	const float available = ImGui::GetContentRegionAvail().x;
	const int columns = available > 170.f * dpi ? 2 : 1;
	const float width = (available - gap * (columns - 1)) / columns;
	ImDrawList *draw = ImGui::GetWindowDrawList();
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const float font = ImGui::GetFontSize() * 0.92f, icon = 16.f * dpi;
	ImGuiTextFilter words(filter);
	int index = 0;
	static ImVec2 marker(-1.f, -1.f);
	ImVec2 wanted(-1.f, -1.f);
	for (int n = 0; n < IM_ARRAYSIZE(order); ++n)
	{
		const ObjClassID id = order[n];
		ESceneToolBase *tool = Scene->GetTool(id);
		if (!tool || (!words.PassFilter(tool->ClassDesc()) && !words.PassFilter(names[n])))
			continue;
		const ImVec2 local((width + gap) * (index % columns), (row + gap) * (index / columns));
		++index;
		const ImVec2 p(origin.x + local.x, origin.y + local.y), end(p.x + width, p.y + row);
		const bool selected = LTools->GetTarget() == id;
		const bool visible = !!tool->IsVisible();
		if (selected)
		{
			// The plate of the current tool travels between the cells
			wanted = local;
			marker = marker.x < 0.f ? wanted : ImVec2(ModernUI::Step(marker.x, wanted.x, 18.f), ModernUI::Step(marker.y, wanted.y, 18.f));
			const ImVec2 m(origin.x + marker.x, origin.y + marker.y);
			draw->AddRectFilled(m, ImVec2(m.x + width, m.y + row), ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_CheckMark], 0.2f)), style.FrameRounding);
			draw->AddRect(m, ImVec2(m.x + width, m.y + row), ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_CheckMark], 0.55f)), style.FrameRounding);
		}
		ImGui::PushID(tool->ClassName());
		const ImVec2 eyeMin(end.x - 22.f * dpi, p.y), eyeMax(end);
		const bool overEye = ImGui::IsMouseHoveringRect(eyeMin, eyeMax);
		ImGui::SetCursorScreenPos(p);
		if (ImGui::InvisibleButton("tool", ImVec2(_max(1.f, width), row)))
		{
			if (overEye)
			{
				tool->m_EditFlags.set(ESceneToolBase::flVisible, !visible);
				UI->RedrawScene();
			}
			else
				ExecCommand(COMMAND_CHANGE_TARGET, id);
		}
		const bool hovered = ImGui::IsItemHovered();
		ImGuiStorage *storage = ImGui::GetStateStorage();
		const float over = ModernUI::AnimateState(storage, ImGui::GetID("over"), hovered);
		const float on = ModernUI::AnimateState(storage, ImGui::GetID("on"), selected, 14.f);
		const float shown = ModernUI::Animate(storage, ImGui::GetID("visible"), visible ? 1.f : 0.f, 12.f);
		if (hovered)
			ImGui::SetTooltip(overEye ? (visible ? "Hide: %s" : "Show: %s") : "%s", tool->ClassDesc());
		if (over > 0.f)
			draw->AddRectFilled(p, end, ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_HeaderHovered], over * (1.f - 0.5f * on))), style.FrameRounding);
		ImVec4 ink = ModernUI::Mix(ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], 0.65f), style.Colors[ImGuiCol_Text], _max(over, on));
		ink.w *= 0.45f + 0.55f * shown;
		ImVec4 tint = ModernUI::Mix(ink, style.Colors[ImGuiCol_CheckMark], on);
		if (LPCSTR path = ObjectClassIcon(id))
			ModernUI::DrawPath(ModernUI::IconPath(path), ImVec2(p.x + 7.f * dpi, p.y + (row - icon) * 0.5f), icon, ImGui::GetColorU32(tint), draw);
		const float eye = _max(over, 1.f - shown);
		draw->PushClipRect(p, ImVec2(end.x - (eye > 0.02f ? 22.f : 5.f) * dpi, end.y), true);
		draw->AddText(ImGui::GetFont(), font, ImVec2(p.x + 28.f * dpi, floorf(p.y + (row - font) * 0.5f)), ImGui::GetColorU32(ink), names[n]);
		draw->PopClipRect();
		if (eye > 0.02f)
		{
			const float size = 14.f * dpi;
			ModernUI::DrawPath(ModernUI::IconPath(visible ? "Eye" : "EyeOff"), ImVec2(end.x - 18.f * dpi, p.y + (row - size) * 0.5f), size,
				ImGui::GetColorU32(ModernUI::Alpha(style.Colors[overEye && hovered ? ImGuiCol_Text : ImGuiCol_TextDisabled], eye)), draw);
		}
		ImGui::PopID();
	}
	if (wanted.x < 0.f)
		marker = ImVec2(-1.f, -1.f);
	ImGui::SetCursorScreenPos(origin);
	ImGui::Dummy(ImVec2(available, ((index + columns - 1) / columns) * (row + gap)));
}

void UILeftBarForm::DrawSnapList()
{
	const float dpi = XrUIManager::GetUIScale(), button = 26.f * dpi;
	ImGui::Checkbox("Use", &m_UseSnapList);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Use and show the snap list");
	ImGui::SameLine(0, 12.f * dpi);
	ImGui::Checkbox("+/- mode", &m_SnapListMode);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Picked objects are added to the list or removed from it");
	if (ModernUI::IconButton("make", "Refresh", button, "Make the list from the selection"))
		ExecCommand(COMMAND_SET_SNAP_OBJECTS);
	ImGui::SameLine(0, 2.f * dpi);
	if (ModernUI::IconButton("add", "Plus", button, "Add the selection to the list"))
		ExecCommand(COMMAND_ADD_SEL_SNAP_OBJECTS);
	ImGui::SameLine(0, 2.f * dpi);
	if (ModernUI::IconButton("remove", "Minus", button, "Remove the selection from the list"))
		ExecCommand(COMMAND_DEL_SEL_SNAP_OBJECTS);
	ImGui::SameLine(0, 2.f * dpi);
	if (ModernUI::IconButton("select", "Select", button, "Select objects of the list"))
		ExecCommand(COMMAND_SELECT_SNAP_OBJECTS);
	ImGui::SameLine(0, 2.f * dpi);
	if (ModernUI::IconButton("clear", "Delete", button, "Clear the list"))
	{
		if (ELog.DlgMsg(mtConfirmation, mbYes | mbNo, "Are you sure to clear snap objects?") == mrYes)
			ExecCommand(COMMAND_CLEAR_SNAP_OBJECTS);
	}
	ObjectList *list = Scene->GetSnapList(true);
	if (!list || list->empty())
	{
		ImGui::TextDisabled("The list is empty");
		return;
	}
	const float lines = float(_min(int(list->size()), 7));
	if (ImGui::BeginChild("objects", ImVec2(0, lines * ImGui::GetTextLineHeightWithSpacing() + 6.f * dpi), true))
	{
		int index = 0;
		for (CCustomObject *object : *list)
		{
			ImGui::PushID(index);
			const xr_string name = XrUIManager::ConvertCP1251ToUTF8(object->GetName());
			if (ImGui::Selectable(name.c_str(), m_SnapItem_Current == index))
				m_SnapItem_Current = index;
			ImGui::PopID();
			++index;
		}
	}
	ImGui::EndChild();
}
