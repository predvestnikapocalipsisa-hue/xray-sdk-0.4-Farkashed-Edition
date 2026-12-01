#include "stdafx.h"
#include "UICommandPalette.h"
#include "UIStatusBar.h"
#include "UISceneTabBar.h"
#include "UIWorkspace.h"
#include "../UIContentBrowser.h"
#include "../../XrECore/Editor/UILogForm.h"
#include "../../XrEUI/ModernUI.h"
#include "../../XrEUI/imgui_internal.h"

xr_vector<UICommandPalette::SItem> UICommandPalette::s_Items;
xr_vector<UICommandPalette::SItem> UICommandPalette::s_Objects;
xr_vector<UICommandPalette::SMatch> UICommandPalette::s_Matches;
char UICommandPalette::s_Query[128] = {};
int UICommandPalette::s_Selected = 0;
bool UICommandPalette::s_Open = false;
bool UICommandPalette::s_Focus = false;
bool UICommandPalette::s_Scroll = false;
float UICommandPalette::s_Phase = 0.f;
float UICommandPalette::s_Marker = -1.f;

static int Lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

// Letters of the query have to go in the same order, beginnings of words and runs are preferred. 0 - no match.
static int FuzzyScore(LPCSTR text, LPCSTR query)
{
	int score = 1, run = 0;
	bool start = true;
	LPCSTR q = query;
	for (LPCSTR p = text; *p && *q; ++p)
	{
		if (*q == ' ')
		{
			++q;
			--p;
			run = 0;
			continue;
		}
		if (Lower(u8(*p)) == Lower(u8(*q)))
		{
			score += 2 + (start ? 8 : 0) + run * 4 + (p == text ? 6 : 0);
			++run;
			++q;
		}
		else
			run = 0;
		start = *p == ' ' || *p == '\\' || *p == '_';
	}
	while (*q == ' ')
		++q;
	return *q ? 0 : score * 4 - int(xr_strlen(text)) / 4;
}

void UICommandPalette::Open()
{
	if (s_Open)
		return;
	s_Open = s_Focus = true;
	s_Query[0] = 0;
	s_Selected = 0;
	s_Marker = -1.f;
	Collect();
	Filter();
}

void UICommandPalette::Collect()
{
	s_Items.clear();
	s_Objects.clear();
	const auto add = [](LPCSTR title, LPCSTR category, LPCSTR icon, std::function<void()> action, xr_string shortcut = xr_string()) {
		SItem item;
		item.title = title;
		item.category = category;
		item.icon = icon ? icon : "Action";
		item.shortcut = shortcut;
		item.action = action;
		s_Items.push_back(item);
	};

	// Things which are not registered as editable commands
	add("Open level...", "File", "Folder", []() {
		xr_string path;
		if (EFS.GetOpenName(EDevice.m_hWnd, _maps_, path) && ExecCommand(COMMAND_LOAD, path))
			UISceneTabBar::ReplaceActiveScene(path.c_str(), nullptr);
	});
	add("Start InGame", "Scene", "RunInGame", []() { LUI->StartInGame(); }, "F5");
	add("Validate scene", "Scene", "Success", []() { ExecCommand(COMMAND_VALIDATE_SCENE); });
	add("Summary info", "Scene", "Info", []() {
		ExecCommand(COMMAND_CLEAR_SCENE_SUMMARY);
		ExecCommand(COMMAND_COLLECT_SCENE_SUMMARY);
		ExecCommand(COMMAND_SHOW_SCENE_SUMMARY);
	});
	add("Image editor", "Editors", "Image", []() { ExecCommand(COMMAND_IMAGE_EDITOR); });
	add("Sound editor", "Editors", "Sound", []() { ExecCommand(COMMAND_SOUND_EDITOR); });
	add("Object library", "Editors", "cls_object", []() { ExecCommand(COMMAND_LIBRARY_EDITOR); });
	add("Light animation editor", "Editors", "cls_light", []() { ExecCommand(COMMAND_LIGHTANIM_EDITOR); });
	add("Minimap editor", "Editors", "Image", []() { ExecCommand(COMMAND_MINIMAP_EDITOR); });
	add("Reload objects", "Editors", "Refresh", []() { ExecCommand(COMMAND_RELOAD_OBJECTS); });
	add("Reload textures", "Editors", "Refresh", []() { ExecCommand(COMMAND_RELOAD_TEXTURES); });
	add("Synchronize textures", "Editors", "Refresh", []() { ExecCommand(COMMAND_REFRESH_TEXTURES); });
	add("Synchronize sounds", "Editors", "Refresh", []() { ExecCommand(COMMAND_SYNC_SOUNDS); });
	add("Log", "Windows", "Log", []() { UILogForm::Show(); });
	add("Object list", "Windows", "Scene", []() { UIObjectList::Show(); });
	add("Properties", "Windows", "Settings", []() { MainForm->GetPropertiesFrom()->Open(); });
	add("Content Browser", "Windows", "Layers", []() { MainForm->GetMainMenu()->GetContentBrowser()->Show(); });
	add("Appearance and themes", "Windows", "Palette", []() { MainForm->GetMainMenu()->ShowAppearance(); });
	add("Restore default layout", "Windows", "Panel", []() { UIWorkspace::ResetRequested() = true; });
	const struct { LPCSTR title; void (CUI_Camera::*view)(); } views[] = {
		{"View: Front", &CUI_Camera::ViewFront}, {"View: Back", &CUI_Camera::ViewBack}, {"View: Left", &CUI_Camera::ViewLeft},
		{"View: Right", &CUI_Camera::ViewRight}, {"View: Top", &CUI_Camera::ViewTop}, {"View: Bottom", &CUI_Camera::ViewBottom}};
	for (const auto &view : views)
	{
		auto method = view.view;
		add(view.title, "Camera", "Camera", [method]() { (EDevice.m_Camera.*method)(); });
	}

	// Edited classes
	for (SceneToolsMapPairIt it = Scene->FirstTool(); it != Scene->LastTool(); ++it)
	{
		if (!it->second || it->first == OBJCLASS_DUMMY)
			continue;
		const ObjClassID cls = it->first;
		xr_string title = "Edit: ";
		title += it->second->ClassDesc();
		add(title.c_str(), "Tools", ObjectClassIcon(cls), [cls]() { ExecCommand(COMMAND_CHANGE_TARGET, cls); });
	}

	// Registered commands with their current shortcuts
	ECommandVec &commands = GetEditorCommands();
	for (u32 id = 0; id < commands.size(); ++id)
	{
		SECommand *command = commands[id];
		if (!command || !command->editable || !command->Desc()[0])
			continue;
		if (id == COMMAND_CHANGE_TARGET || id == COMMAND_FILE_MENU || id == COMMAND_RUN_MACRO)
			continue;
		xr_string name = command->Desc(), category = "Editor";
		const size_t slash = name.rfind('\\');
		if (slash != xr_string::npos)
		{
			category = name.substr(0, slash);
			name = name.substr(slash + 1);
		}
		for (SESubCommand *sub : command->sub_commands)
		{
			xr_string title = name;
			if (!sub->desc.empty())
			{
				title += ": ";
				title += sub->desc;
			}
			const CCommandVar p0 = sub->p0, p1 = sub->p1;
			LPCSTR icon = nullptr;
			const struct { LPCSTR word, icon; } icons[] = {{"undo", "Undo"}, {"redo", "Redo"}, {"save", "Save"}, {"load", "Folder"}, {"copy", "Copy"}, {"paste", "Log"},
				{"delete", "Delete"}, {"clear", "Delete"}, {"hide", "EyeOff"}, {"build", "Build"}, {"make", "Build"}, {"select", "Select"}, {"move", "Move"}, {"rotate", "Rotate"},
				{"scale", "Scale"}, {"zoom", "Zoom"}, {"grid", "Grid"}, {"wireframe", "Wire"}, {"properties", "Settings"}, {"preference", "Settings"}, {"snap", "MSnap"}};
			for (const auto &entry : icons)
				if (!icon && ModernUI::HasWord(title.c_str(), entry.word))
					icon = entry.icon;
			add(title.c_str(), category.c_str(), icon, [id, p0, p1]() { ExecCommand(id, p0, p1); }, ShortcutText(sub->shortcut));
		}
	}

	for (const xr_string &recent : EPrefs->scene_recent_list)
	{
		const xr_string path = recent;
		add((xr_string("Open: ") + UISceneTabBar::NameFromPath(path.c_str())).c_str(), "Recent levels", "Clock", [path]() {
			if (ExecCommand(COMMAND_LOAD, path))
				UISceneTabBar::ReplaceActiveScene(path.c_str(), nullptr);
		});
	}
}

// "@name": objects of the scene
void UICommandPalette::CollectObjects(LPCSTR query)
{
	s_Objects.clear();
	for (SceneToolsMapPairIt it = Scene->FirstTool(); it != Scene->LastTool(); ++it)
	{
		ESceneCustomOTool *tool = dynamic_cast<ESceneCustomOTool *>(it->second);
		if (!tool || it->first == OBJCLASS_DUMMY)
			continue;
		const ObjClassID cls = it->first;
		ObjectList &objects = tool->GetObjects();
		for (CCustomObject *object : objects)
		{
			if (!object->GetName() || (query[0] && !FuzzyScore(object->GetName(), query)))
				continue;
			SItem item;
			item.title = object->GetName();
			item.category = tool->ClassDesc();
			item.icon = ObjectClassIcon(cls);
			const xr_string name = object->GetName();
			item.action = [cls, name]() {
				CCustomObject *found = Scene->FindObjectByName(name.c_str(), cls);
				if (!found)
					return;
				Scene->SelectObjects(false, OBJCLASS_DUMMY);
				ExecCommand(COMMAND_CHANGE_TARGET, cls);
				found->Select(true);
				ExecCommand(COMMAND_ZOOM_EXTENTS, TRUE);
				ExecCommand(COMMAND_UPDATE_PROPERTIES);
				UI->RedrawScene();
			};
			s_Objects.push_back(item);
			if (s_Objects.size() >= 400)
				return;
		}
	}
}

void UICommandPalette::Filter()
{
	s_Matches.clear();
	const bool objects = s_Query[0] == '@';
	const xr_string query = objects ? XrUIManager::ConvertUTF8ToCP1251(s_Query + 1) : xr_string(s_Query);
	if (objects)
		CollectObjects(query.c_str());
	const xr_vector<SItem> &items = objects ? s_Objects : s_Items;
	for (int i = 0; i < int(items.size()); ++i)
	{
		int score = query.empty() ? 1 : FuzzyScore(items[i].title.c_str(), query.c_str());
		if (!score && !query.empty())
			score = FuzzyScore((items[i].category + " " + items[i].title).c_str(), query.c_str()) / 2;
		if (score > 0)
			s_Matches.push_back({i, score});
	}
	std::stable_sort(s_Matches.begin(), s_Matches.end(), [](const SMatch &a, const SMatch &b) { return a.score > b.score; });
	s_Selected = 0;
	s_Scroll = true;
}

void UICommandPalette::Draw()
{
	const ImGuiIO &io = ImGui::GetIO();
	if (io.KeyCtrl && !io.KeyShift && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_Space, false))
	{
		if (s_Open)
			s_Open = false;
		else if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId))
			Open();
	}
	s_Phase = ModernUI::Step(s_Phase, s_Open ? 1.f : 0.f, s_Open ? 16.f : 22.f);
	if (s_Phase <= 0.f)
		return;

	const float dpi = XrUIManager::GetUIScale();
	const ImGuiViewport *viewport = ImGui::GetMainViewport();
	const ImGuiStyle &style = ImGui::GetStyle();
	const xr_vector<SItem> &items = s_Query[0] == '@' ? s_Objects : s_Items;
	const float row = 34.f * dpi, search = 52.f * dpi, footer = 30.f * dpi;
	static float shownRows = 8.f;
	const int count = int(s_Matches.size());
	shownRows = ModernUI::Step(shownRows, float(clampr(count, 1, 9)), 20.f);
	const ImVec2 size(_min(620.f * dpi, viewport->Size.x - 40.f * dpi), search + shownRows * row + footer + 14.f * dpi);
	const ImVec2 pos(floorf(viewport->Pos.x + (viewport->Size.x - size.x) * 0.5f), floorf(viewport->Pos.y + viewport->Size.y * 0.16f - (1.f - s_Phase) * 18.f * dpi));

	// Dimmed workspace, a click on it closes the palette
	ImGui::SetNextWindowPos(viewport->Pos);
	ImGui::SetNextWindowSize(viewport->Size);
	ImGui::SetNextWindowViewport(viewport->ID);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse;
	ImGui::Begin("##palette dim", nullptr, flags | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | (s_Open ? 0 : ImGuiWindowFlags_NoInputs));
	if (s_Open)
		ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
	ImGui::GetWindowDrawList()->AddRectFilled(viewport->Pos, ImVec2(viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y), IM_COL32(0, 0, 0, int(110 * s_Phase)));
	if (ImGui::InvisibleButton("dim", ImVec2(_max(1.f, viewport->Size.x), _max(1.f, viewport->Size.y))))
		s_Open = false;
	ImGui::End();
	ImGui::PopStyleVar(3);

	ImGui::SetNextWindowPos(pos);
	ImGui::SetNextWindowSize(size);
	ImGui::SetNextWindowViewport(viewport->ID);
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, style.Alpha * s_Phase);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::Begin("##palette", nullptr, flags | ImGuiWindowFlags_NoBackground | (s_Open ? 0 : ImGuiWindowFlags_NoInputs));
	if (s_Open)
		ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
	ImDrawList *draw = ImGui::GetWindowDrawList();
	const ImVec2 max(pos.x + size.x, pos.y + size.y);
	const float rounding = 14.f * dpi;
	ImVec4 back = ModernUI::Mix(style.Colors[ImGuiCol_WindowBg], style.Colors[ImGuiCol_Text], 0.035f);
	back.w = 0.98f;
	draw->PushClipRectFullScreen();
	ModernUI::Shadow(draw, pos, max, rounding, 30.f * dpi, 1.2f);
	draw->AddRectFilled(pos, max, ImGui::GetColorU32(back), rounding);
	draw->AddRect(pos, max, ImGui::GetColorU32(ImGuiCol_CheckMark, 0.35f), rounding);
	draw->PopClipRect();

	// ---- query
	ModernUI::DrawPath(ModernUI::IconPath(s_Query[0] == '@' ? "Scene" : "Search"), ImVec2(pos.x + 18.f * dpi, pos.y + (search - 20.f * dpi) * 0.5f), 20.f * dpi, ImGui::GetColorU32(ImGuiCol_CheckMark), draw);
	ImGui::SetCursorPos(ImVec2(48.f * dpi, (search - ImGui::GetFontSize() * 1.15f) * 0.5f - 4.f * dpi));
	ImGui::SetNextItemWidth(size.x - 66.f * dpi);
	ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
	ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0, 0, 0, 0));
	const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
	ImGui::PushStyleColor(ImGuiCol_CheckMark, ImVec4(0, 0, 0, 0));
	ImGui::PushStyleColor(ImGuiCol_NavHighlight, ImVec4(0, 0, 0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2.f * dpi, 4.f * dpi));
	ImGui::SetWindowFontScale(1.15f);
	if (s_Focus)
	{
		ImGui::SetKeyboardFocusHere();
		ImGui::SetWindowFocus();
		s_Focus = false;
	}
	bool run = false;
	if (ImGui::InputTextWithHint("##query", "Command, tool or level.  @ finds objects of the scene", s_Query, sizeof(s_Query), ImGuiInputTextFlags_EnterReturnsTrue))
		run = true;
	const bool edited = ImGui::IsItemEdited();
	ImGui::SetWindowFontScale(1.f);
	ImGui::PopStyleVar();
	ImGui::PopStyleColor(4);
	if (edited)
		Filter();
	draw->AddLine(ImVec2(pos.x, pos.y + search), ImVec2(max.x, pos.y + search), ImGui::GetColorU32(ImGuiCol_Border, 0.7f));
	if (ImGui::IsKeyPressed(ImGuiKey_Escape))
		s_Open = false;
	if (count)
	{
		const int old = s_Selected;
		if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
			s_Selected = (s_Selected + 1) % int(s_Matches.size());
		if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
			s_Selected = (s_Selected + int(s_Matches.size()) - 1) % int(s_Matches.size());
		if (ImGui::IsKeyPressed(ImGuiKey_PageDown))
			s_Selected = _min(s_Selected + 8, int(s_Matches.size()) - 1);
		if (ImGui::IsKeyPressed(ImGuiKey_PageUp))
			s_Selected = _max(s_Selected - 8, 0);
		s_Scroll |= old != s_Selected;
	}

	// ---- results
	ImGui::SetCursorPos(ImVec2(8.f * dpi, search + 7.f * dpi));
	ImGui::BeginChild("results", ImVec2(size.x - 16.f * dpi, shownRows * row), false);
	ImDrawList *list = ImGui::GetWindowDrawList();
	const float contentWidth = ImGui::GetContentRegionAvail().x;
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	if (s_Matches.empty())
		list->AddText(ImVec2(origin.x + 12.f * dpi, origin.y + (row - ImGui::GetFontSize()) * 0.5f), ImGui::GetColorU32(ImGuiCol_TextDisabled), "Nothing found");
	else
	{
		s_Marker = s_Marker < 0.f ? s_Selected * row : ModernUI::Step(s_Marker, s_Selected * row, 26.f);
		list->AddRectFilled(ImVec2(origin.x, origin.y + s_Marker + 1.f * dpi), ImVec2(origin.x + contentWidth, origin.y + s_Marker + row - 1.f * dpi), ImGui::GetColorU32(ModernUI::Alpha(accent, 0.2f)), 8.f * dpi);
		list->AddRectFilled(ImVec2(origin.x + 3.f * dpi, origin.y + s_Marker + row * 0.28f), ImVec2(origin.x + 6.f * dpi, origin.y + s_Marker + row * 0.72f), ImGui::GetColorU32(accent), 1.5f * dpi);
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
		ImGuiListClipper clipper;
		clipper.Begin(count, row);
		while (clipper.Step())
			for (int i = clipper.DisplayStart; i < _min(clipper.DisplayEnd, int(s_Matches.size())); ++i)
			{
				const SItem &item = items[s_Matches[i].item];
				ImGui::PushID(i);
				if (ImGui::InvisibleButton("item", ImVec2(contentWidth, row)))
				{
					s_Selected = i;
					run = true;
				}
				// The mouse takes the selection only when it moves
				if (ImGui::IsItemHovered() && (io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f))
					s_Selected = i;
				ImGui::PopID();
				const ImVec2 p = ImGui::GetItemRectMin();
				const float y = floorf(p.y + (row - ImGui::GetFontSize()) * 0.5f), icon = 17.f * dpi;
				const bool selected = i == s_Selected;
				if (item.icon && ModernUI::IconPath(item.icon))
					ModernUI::DrawPath(ModernUI::IconPath(item.icon), ImVec2(p.x + 12.f * dpi, p.y + (row - icon) * 0.5f), icon, ImGui::GetColorU32(selected ? accent : style.Colors[ImGuiCol_TextDisabled]), list);
				float right = p.x + contentWidth - 10.f * dpi;
				if (!item.shortcut.empty())
				{
					const ImVec2 text = ImGui::CalcTextSize(item.shortcut.c_str());
					list->AddRectFilled(ImVec2(right - text.x - 12.f * dpi, p.y + 6.f * dpi), ImVec2(right, p.y + row - 6.f * dpi), ImGui::GetColorU32(ImGuiCol_FrameBg), 5.f * dpi);
					list->AddText(ImVec2(right - text.x - 6.f * dpi, y), ImGui::GetColorU32(ImGuiCol_Text, 0.8f), item.shortcut.c_str());
					right -= text.x + 20.f * dpi;
				}
				const xr_string category = XrUIManager::ConvertCP1251ToUTF8(item.category.c_str());
				const float categoryWidth = ImGui::CalcTextSize(category.c_str()).x;
				list->AddText(ImVec2(right - categoryWidth, y), ImGui::GetColorU32(ImGuiCol_TextDisabled, 0.8f), category.c_str());
				list->PushClipRect(p, ImVec2(right - categoryWidth - 8.f * dpi, p.y + row), true);
				const xr_string title = XrUIManager::ConvertCP1251ToUTF8(item.title.c_str());
				list->AddText(ImVec2(p.x + 40.f * dpi, y), ImGui::GetColorU32(ImGuiCol_Text), title.c_str());
				list->PopClipRect();
			}
		clipper.End();
		ImGui::PopStyleVar();
		if (s_Scroll)
		{
			const float top = s_Selected * row, view = ImGui::GetWindowHeight();
			if (top < ImGui::GetScrollY())
				ImGui::SetScrollY(top);
			else if (top + row > ImGui::GetScrollY() + view)
				ImGui::SetScrollY(top + row - view);
			s_Scroll = false;
		}
	}
	ImGui::EndChild();

	// ---- hints
	const float hintY = max.y - footer + (footer - ImGui::GetFontSize() * 0.85f) * 0.5f;
	draw->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.85f, ImVec2(pos.x + 18.f * dpi, hintY), ImGui::GetColorU32(ImGuiCol_TextDisabled), "Up / Down  choose      Enter  run      Esc  close      @  objects");
	ImGui::End();
	ImGui::PopStyleVar(3);

	if (run && s_Selected < int(s_Matches.size()))
	{
		const xr_vector<SItem> &source = s_Query[0] == '@' ? s_Objects : s_Items;
		const std::function<void()> action = source[s_Matches[s_Selected].item].action;
		s_Open = false;
		if (action)
			action();
	}
}
