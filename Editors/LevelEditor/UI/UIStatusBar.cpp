#include "stdafx.h"
#include "UIStatusBar.h"
#include "UICommandPalette.h"
#include "UIGizmo.h"
#include "../../XrECore/Editor/UILogForm.h"
#include "../../XrEUI/ModernUI.h"
#include "../../XrEUI/imgui_internal.h"
#include <psapi.h>
#pragma comment(lib, "psapi.lib")

int UIStatusBar::s_Selected = 0;
int UIStatusBar::s_Objects = 0;

LPCSTR ObjectClassIcon(ObjClassID cls)
{
	switch (cls)
	{
	case OBJCLASS_SCENEOBJECT: return "cls_object";
	case OBJCLASS_LIGHT: return "cls_light";
	case OBJCLASS_SOUND_SRC: return "cls_sound_src";
	case OBJCLASS_SOUND_ENV: return "cls_sound_env";
	case OBJCLASS_GLOW: return "cls_glow";
	case OBJCLASS_SHAPE: return "cls_shape";
	case OBJCLASS_SPAWNPOINT: return "cls_spawn";
	case OBJCLASS_WAY: return "cls_way";
	case OBJCLASS_SECTOR: return "cls_sector";
	case OBJCLASS_PORTAL: return "cls_portal";
	case OBJCLASS_GROUP: return "cls_group";
	case OBJCLASS_PS: return "cls_ps";
	case OBJCLASS_DO: return "cls_details";
	case OBJCLASS_AIMAP: return "cls_aimap";
	case OBJCLASS_WM: return "cls_wallmark";
	case OBJCLASS_FOG_VOL: return "cls_fog";
	default: return nullptr;
	}
}

xr_string ShortcutText(const xr_shortcut &shortcut)
{
	if (!shortcut.key)
		return xr_string();
	xr_string result;
	if (shortcut.ext.test(xr_shortcut::flCtrl))
		result += "Ctrl+";
	if (shortcut.ext.test(xr_shortcut::flShift))
		result += "Shift+";
	if (shortcut.ext.test(xr_shortcut::flAlt))
		result += "Alt+";
	const u8 key = shortcut.key;
	string32 name;
	if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9'))
		xr_sprintf(name, "%c", key);
	else if (key >= VK_F1 && key <= VK_F12)
		xr_sprintf(name, "F%d", key - VK_F1 + 1);
	else if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9)
		xr_sprintf(name, "Num %d", key - VK_NUMPAD0);
	else
		switch (key)
		{
		case VK_DELETE: xr_strcpy(name, "Del"); break;
		case VK_SPACE: xr_strcpy(name, "Space"); break;
		case VK_RETURN: xr_strcpy(name, "Enter"); break;
		case VK_CANCEL: xr_strcpy(name, "Break"); break;
		case VK_OEM_4: xr_strcpy(name, "["); break;
		case VK_OEM_6: xr_strcpy(name, "]"); break;
		case VK_LEFT: xr_strcpy(name, "Left"); break;
		case VK_RIGHT: xr_strcpy(name, "Right"); break;
		case VK_UP: xr_strcpy(name, "Up"); break;
		case VK_DOWN: xr_strcpy(name, "Down"); break;
		case VK_ADD: xr_strcpy(name, "Num +"); break;
		case VK_SUBTRACT: xr_strcpy(name, "Num -"); break;
		case VK_MULTIPLY: xr_strcpy(name, "Num *"); break;
		case VK_DIVIDE: xr_strcpy(name, "Num /"); break;
		default:
		{
			const u32 code = ::MapVirtualKeyA(key, MAPVK_VK_TO_CHAR);
			if (code < 33 || code > 126)
				return xr_string();
			xr_sprintf(name, "%c", char(code));
		}
		}
	return result + name;
}

xr_string CommandShortcutText(u32 command, int sub)
{
	ECommandVec &commands = GetEditorCommands();
	if (command >= commands.size() || !commands[command] || sub >= int(commands[command]->sub_commands.size()))
		return xr_string();
	return ShortcutText(commands[command]->sub_commands[sub]->shortcut);
}

void UIStatusBar::UpdateCounters()
{
	const u32 now = ::GetTickCount();
	if (int(now - m_NextUpdate) < 0)
		return;
	m_NextUpdate = now + 150;
	static u32 nextSelection = 0;
	if (int(now - nextSelection) >= 0)
	{
		// Every node of the AI map is visited: big levels are asked rarer
		CTimer timer;
		timer.Start();
		s_Selected = Scene->SelectionCount(true, OBJCLASS_DUMMY);
		nextSelection = now + _max(150u, timer.GetElapsed_ms() * 100u);
	}
	s_Objects = Scene->ObjCount();
	m_Fps = ImGui::GetIO().Framerate;
	m_History[m_HistoryPos] = m_Fps;
	m_HistoryPos = (m_HistoryPos + 1) % IM_ARRAYSIZE(m_History);
	PROCESS_MEMORY_COUNTERS_EX memory = {sizeof(memory)};
	if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&memory, sizeof(memory)))
		m_Memory = float(memory.PrivateUsage) / (1024.f * 1024.f);
}

// A level writes thousands of messages: they are reported together when it becomes quiet
void UIStatusBar::WatchErrors()
{
	const u32 errors = UILogForm::ErrorCount();
	const u32 now = ::GetTickCount();
	if (m_Errors == u32(-1) || errors < m_Errors)
	{
		m_Errors = errors;
		m_PendingErrors = 0;
	}
	if (errors > m_Errors)
	{
		m_PendingErrors += errors - m_Errors;
		m_Errors = errors;
		m_PendingTime = now;
		m_ErrorPulse = 1.f;
	}
	if (m_PendingErrors && now - m_PendingTime > 700 && !UI->ProgressLast())
	{
		string64 title;
		if (m_PendingErrors == 1)
			xr_strcpy(title, "Error");
		else
			xr_sprintf(title, "%u new errors in the log", m_PendingErrors);
		xr_string text = UILogForm::LastError();
		if (text.size() > 150)
			text = text.substr(0, 150) + "...";
		XrUIManager::Toast(EUIToast::Error, title, text.c_str(), "log", []() { UILogForm::Show(); });
		m_PendingErrors = 0;
	}
	m_ErrorPulse = ModernUI::Step(m_ErrorPulse, 0.f, 2.5f);
}

void UIStatusBar::Draw()
{
	UpdateCounters();
	WatchErrors();
	XrUIManager::SetStatusBarVisible(true);
	const float dpi = XrUIManager::GetUIScale(), height = UIStatusBarSize * dpi;
	ImGuiViewport *viewport = ImGui::GetMainViewport();
	const ImGuiStyle &style = ImGui::GetStyle();
	ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x, viewport->Pos.y + viewport->Size.y - height));
	ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, height));
	ImGui::SetNextWindowViewport(viewport->ID);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
	ImGui::PushStyleColor(ImGuiCol_WindowBg, style.Colors[ImGuiCol_MenuBarBg]);
	ImGui::Begin("Status bar", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
		ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse);
	ImDrawList *draw = ImGui::GetWindowDrawList();
	const ImVec2 origin = ImGui::GetWindowPos();
	const float font = ImGui::GetFontSize() * 0.9f, textY = floorf(origin.y + (height - font) * 0.5f), icon = 14.f * dpi, iconY = floorf(origin.y + (height - icon) * 0.5f);
	draw->AddRectFilled(origin, ImVec2(origin.x + viewport->Size.x, origin.y + 1.f), ImGui::GetColorU32(ImGuiCol_Border, 0.6f));
	const auto width = [&](LPCSTR text) { return ImGui::GetFont()->CalcTextSizeA(font, FLT_MAX, 0.f, text).x; };

	// One cell: an icon, a text, a tooltip and an action
	int id = 0;
	const auto cell = [&](float x, LPCSTR path, LPCSTR text, ImVec4 color, LPCSTR tip, bool clickable) {
		const float size = (path ? icon + 5.f * dpi : 0.f) + width(text) + 16.f * dpi;
		ImGui::PushID(id++);
		ImGui::SetCursorScreenPos(ImVec2(x, origin.y));
		const bool pressed = ImGui::InvisibleButton("cell", ImVec2(size, height));
		const bool hovered = ImGui::IsItemHovered();
		const float over = ModernUI::AnimateState(ImGui::GetStateStorage(), ImGui::GetID("over"), hovered && clickable);
		if (over > 0.f)
			draw->AddRectFilled(ImVec2(x, origin.y + 2.f * dpi), ImVec2(x + size, origin.y + height - 1.f * dpi), ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_ButtonHovered], over)), 5.f * dpi);
		if (hovered && tip && tip[0])
			ImGui::SetTooltip("%s", tip);
		ImGui::PopID();
		color = ModernUI::Mix(color, style.Colors[ImGuiCol_Text], over * 0.6f);
		float cursor = x + 8.f * dpi;
		if (path)
		{
			ModernUI::DrawPath(ModernUI::IconPath(path), ImVec2(cursor, iconY), icon, ImGui::GetColorU32(color), draw);
			cursor += icon + 5.f * dpi;
		}
		draw->AddText(ImGui::GetFont(), font, ImVec2(cursor, textY), ImGui::GetColorU32(color), text);
		return std::make_pair(pressed && clickable, size);
	};
	const ImVec4 dim = ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], 0.35f);
	string256 text;
	float x = origin.x + 6.f * dpi;

	// ---- left: what is edited and how
	const ObjClassID target = LTools->GetTarget();
	ESceneToolBase *tool = target == OBJCLASS_DUMMY ? nullptr : Scene->GetTool(target);
	x += cell(x, ObjectClassIcon(target), tool ? tool->ClassDesc() : "All", style.Colors[ImGuiCol_CheckMark], "Edited class of objects", false).second;
	LPCSTR actions[] = {"Select", "Add", "Move", "Rotate", "Scale"};
	LPCSTR axis = "";
	switch (Tools->GetAxis())
	{
	case etAxisX: axis = "X"; break;
	case etAxisY: axis = "Y"; break;
	case etAxisZ: axis = "Z"; break;
	case etAxisZX: axis = "ZX"; break;
	default: break;
	}
	const int action = int(Tools->GetAction());
	LPCSTR actionName = action >= 0 && action < IM_ARRAYSIZE(actions) ? actions[action] : "";
	if (action == etaSelect && Gizmo.Active())
		actionName = CGizmo::ModeName(Gizmo.Mode());
	if (action >= etaMove && axis[0])
		xr_sprintf(text, "%s %s", actionName, axis);
	else
		xr_strcpy(text, actionName);
	x += cell(x, actionName[0] ? actionName : nullptr, text, dim, "Current mode", false).second;
	xr_sprintf(text, "%d", s_Objects);
	x += cell(x, "Layers", text, dim, "Objects in the scene", false).second;
	// The counter appears together with a selection
	static float selection = 0.f;
	selection = ModernUI::Step(selection, s_Selected > 0 ? 1.f : 0.f, 14.f);
	if (selection > 0.01f)
	{
		static int shown = 0;
		if (s_Selected > 0)
			shown = s_Selected;
		xr_sprintf(text, "%d selected", shown);
		ImGui::PushStyleVar(ImGuiStyleVar_Alpha, style.Alpha * selection);
		const auto result = cell(x + (1.f - selection) * -10.f * dpi, "Success", text, style.Colors[ImGuiCol_CheckMark], "Zoom to the selection", true);
		ImGui::PopStyleVar();
		if (result.first)
			ExecCommand(COMMAND_ZOOM_EXTENTS, TRUE);
		x += result.second;
	}

	// ---- right: numbers
	float right = origin.x + viewport->Size.x - 6.f * dpi;
	const auto cellRight = [&](LPCSTR path, LPCSTR value, ImVec4 color, LPCSTR tip, bool clickable) {
		const float size = (path ? icon + 5.f * dpi : 0.f) + width(value) + 16.f * dpi;
		if (right - size < x + 10.f * dpi)
			return false;
		right -= size;
		return cell(right, path, value, color, tip, clickable).first;
	};
	xr_sprintf(text, "%3.0f FPS", m_Fps);
	cellRight(nullptr, text, m_Fps < 30.f ? ImVec4(0.96f, 0.42f, 0.36f, 1.f) : dim, "Frames per second", false);
	const float graph = 56.f * dpi;
	if (right - graph > x + 10.f * dpi)
	{
		right -= graph;
		float peak = 60.f;
		for (float value : m_History)
			peak = _max(peak, value);
		ImVec2 points[IM_ARRAYSIZE(m_History)];
		const int count = IM_ARRAYSIZE(m_History);
		const float base = origin.y + height - 6.f * dpi, top = height - 13.f * dpi;
		for (int i = 0; i < count; ++i)
			points[i] = ImVec2(right + graph * i / (count - 1), base - top * m_History[(m_HistoryPos + i) % count] / peak);
		for (int i = 0; i + 1 < count; ++i)
			draw->AddQuadFilled(points[i], points[i + 1], ImVec2(points[i + 1].x, base), ImVec2(points[i].x, base), ImGui::GetColorU32(ImGuiCol_CheckMark, 0.12f));
		draw->AddPolyline(points, count, ImGui::GetColorU32(ImGuiCol_CheckMark, 0.8f), 0, 1.3f);
	}
	if (m_Memory >= 1024.f)
		xr_sprintf(text, "%.1f GB", m_Memory / 1024.f);
	else
		xr_sprintf(text, "%.0f MB", m_Memory);
	cellRight(nullptr, text, dim, "Memory of the editor", false);
	const Fvector &camera = EDevice.m_Camera.GetPosition();
	xr_sprintf(text, "%.1f  %.1f  %.1f", camera.x, camera.y, camera.z);
	if (cellRight("Camera", text, dim, "Camera position, click to copy", true))
	{
		xr_sprintf(text, "%f, %f, %f", camera.x, camera.y, camera.z);
		ImGui::SetClipboardText(text);
		XrUIManager::Toast(EUIToast::Info, "Camera position is copied", text, "camera");
	}
	xr_sprintf(text, "%g m", EPrefs->grid_cell_size);
	if (cellRight("Grid", text, psDeviceFlags.test(rsDrawGrid) ? dim : style.Colors[ImGuiCol_TextDisabled], "Grid cell, click to show or hide the grid", true))
		ExecCommand(COMMAND_TOGGLE_GRID);
	const u32 errors = UILogForm::ErrorCount(), warnings = UILogForm::WarningCount();
	if (errors)
	{
		xr_sprintf(text, "%u", errors);
		const ImVec4 red(0.96f, 0.36f, 0.36f, 1.f);
		if (cellRight("Error", text, ModernUI::Mix(red, ImVec4(1, 1, 1, 1), m_ErrorPulse * 0.6f), "Errors, click to open the log", true))
			UILogForm::Show();
	}
	if (warnings)
	{
		xr_sprintf(text, "%u", warnings);
		if (cellRight("Warning", text, ImVec4(0.97f, 0.74f, 0.28f, 1.f), "Warnings, click to open the log", true))
			UILogForm::Show();
	}
	ImGui::End();
	ImGui::PopStyleColor();
	ImGui::PopStyleVar(4);
}
