#include "stdafx.h"
#include "UIDrawers.h"
#include "../../XrEUI/ModernUI.h"
#include "../../XrEUI/imgui_internal.h"

namespace UIDrawers
{
namespace
{
struct Drawer
{
	float phase = 0.f;  // 0 hidden, 1 open
	float size = 0.f;   // width of a side drawer, height of the bottom one
	bool open = false;
	bool pinned = false;
	bool resizing = false;
	bool tabHovered = false;
	double leftAt = 0.;
};

Drawer drawers[SideCount];
// imgui.cpp knows the drawers by this prefix: panels docked in them have no background of their own
const char *hostNames[SideCount] = {"##DrawerLeft", "##DrawerRight", "##DrawerBottom"};
const char *tabNames[SideCount] = {"##DrawerTabLeft", "##DrawerTabRight", "##DrawerTabBottom"};

ImGuiID DockId(int side) { return ImHashStr(hostNames[side]); }

float DefaultSize(int side) { return side == Left ? 300.f : side == Right ? 380.f : 270.f; }

void Workspace(ImVec2 &min, ImVec2 &max)
{
	if (ImGuiWindow *workspace = ImGui::FindWindowByName("Master DockSpace"))
	{
		min = workspace->Pos;
		max = ImVec2(workspace->Pos.x + workspace->Size.x, workspace->Pos.y + workspace->Size.y);
		return;
	}
	const ImGuiViewport *viewport = ImGui::GetMainViewport();
	min = viewport->WorkPos;
	max = ImVec2(viewport->WorkPos.x + viewport->WorkSize.x, viewport->WorkPos.y + viewport->WorkSize.y);
}

void CollectWindows(ImGuiDockNode *node, ImVector<ImGuiWindow *> &windows)
{
	if (!node)
		return;
	for (ImGuiWindow *window : node->Windows)
		windows.push_back(window);
	CollectWindows(node->ChildNodes[0], windows);
	CollectWindows(node->ChildNodes[1], windows);
}

// Something inside the drawer is in use: a field is edited, a value is dragged
bool IsBusy(int side)
{
	ImGuiContext &g = *GImGui;
	if (drawers[side].resizing || g.DragDropActive || g.OpenPopupStack.Size > 0)
		return true;
	ImGuiWindow *active = g.ActiveIdWindow;
	return active && active->RootWindowDockTree && !strcmp(active->RootWindowDockTree->Name, hostNames[side]);
}

void DrawTab(int side, const ImVec2 &min, const ImVec2 &max, const ImVector<ImGuiWindow *> &windows)
{
	Drawer &d = drawers[side];
	const float dpi = XrUIManager::GetUIScale();
	const ImVec2 size(max.x - min.x, max.y - min.y);
	const float radius = (side == Bottom ? size.y : size.x) * .5f;
	ImGui::SetNextWindowPos(min);
	ImGui::SetNextWindowSize(size);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
	ImGui::Begin(tabNames[side], nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
		ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoMove);
	ImGui::InvisibleButton("tab", size);
	d.tabHovered = ImGui::IsItemHovered();
	if (ImGui::IsItemClicked())
	{
		d.pinned = !d.pinned;
		d.open = true;
		d.leftAt = ImGui::GetTime();
	}
	const ImGuiStyle &style = ImGui::GetStyle();
	ImGuiStorage *storage = ImGui::GetStateStorage();
	const float over = ModernUI::AnimateState(storage, ImGui::GetID("over"), d.tabHovered || d.open);
	const float pin = ModernUI::AnimateState(storage, ImGui::GetID("pin"), d.pinned, 14.f);
	ImDrawList *draw = ImGui::GetWindowDrawList();
	const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
	ImVec4 surface = ModernUI::Mix(style.Colors[ImGuiCol_WindowBg], style.Colors[ImGuiCol_Text], .06f + .06f * over);
	surface.w = .92f;
	ModernUI::GlassPanel(draw, min, max, ImGui::GetColorU32(surface), radius);
	draw->AddRect(min, max, ImGui::GetColorU32(ModernUI::Mix(ModernUI::Alpha(style.Colors[ImGuiCol_Text], .14f), ModernUI::Alpha(accent, .8f), pin)), radius, 0, 1.2f * dpi);
	// Icons of the panels inside, along the tab
	const float icon = 13.f * dpi, step = icon + 7.f * dpi;
	const int count = ImMin(windows.Size, 3);
	const ImVec4 ink = ModernUI::Mix(ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], over), accent, pin);
	for (int i = 0; i < count; ++i)
	{
		const float along = (i - (count - 1) * .5f) * step;
		const ImVec2 center = side == Bottom ? ImVec2((min.x + max.x) * .5f + along, (min.y + max.y) * .5f) : ImVec2((min.x + max.x) * .5f, (min.y + max.y) * .5f + along);
		const char *path = ModernUI::CaptionIcon(windows[i]->Name, true);
		if (path)
			ModernUI::DrawPath(path, ImVec2(center.x - icon * .5f, center.y - icon * .5f), icon, ImGui::GetColorU32(ink), draw);
	}
	if (count == 0)
		draw->AddCircleFilled(ImVec2((min.x + max.x) * .5f, (min.y + max.y) * .5f), 2.5f * dpi, ImGui::GetColorU32(ink), 12);
	if (d.tabHovered)
	{
		ImGui::BeginTooltip();
		for (ImGuiWindow *window : windows)
			ImGui::TextUnformatted(window->Name, ImGui::FindRenderedTextEnd(window->Name));
		ImGui::TextDisabled(d.pinned ? "Click to unpin" : "Click to pin open");
		ImGui::EndTooltip();
	}
	ImGui::End();
	ImGui::PopStyleVar(3);
}
} // namespace

void Layout()
{
	ImVec2 min, max;
	Workspace(min, max);
	const float dpi = XrUIManager::GetUIScale();
	static const char *panels[SideCount][2] = {{"Tools###LeftBar", "Object List"}, {"Inspector###Properties", "Level###Level"}, {"Content Browser", "Log"}};
	for (int side = 0; side < SideCount; ++side)
	{
		const ImGuiID id = DockId(side);
		ImGui::DockBuilderRemoveNode(id);
		ImGui::DockBuilderAddNode(id, ImGuiDockNodeFlags_DockSpace);
		const float size = DefaultSize(side) * dpi;
		ImGui::DockBuilderSetNodeSize(id, side == Bottom ? ImVec2(max.x - min.x, size) : ImVec2(size, max.y - min.y));
		for (const char *name : panels[side])
			ImGui::DockBuilderDockWindow(name, id);
		ImGui::DockBuilderFinish(id);
		drawers[side].size = 0.f;
	}
}

bool IsShown(Side side) { return drawers[side].phase > 0.f; }

void SetPinned(Side side, bool pinned)
{
	drawers[side].pinned = pinned;
	if (pinned)
		drawers[side].open = true;
}

void Draw()
{
	const float dpi = XrUIManager::GetUIScale();
	ImVec2 wmin, wmax;
	Workspace(wmin, wmax);
	const float margin = 8.f * dpi, tabThick = 20.f * dpi, tabLong = 92.f * dpi, rounding = 14.f * dpi;
	const ImGuiIO &io = ImGui::GetIO();
	const ImVec2 mouse = io.MousePos;
	const double now = ImGui::GetTime();
	for (int side = 0; side < SideCount; ++side)
	{
		Drawer &d = drawers[side];
		if (d.size <= 0.f)
			d.size = DefaultSize(side) * dpi;
		ImVector<ImGuiWindow *> windows;
		CollectWindows(ImGui::DockBuilderGetNode(DockId(side)), windows);
		const bool vertical = side != Bottom;
		const float width = wmax.x - wmin.x, height = wmax.y - wmin.y;
		d.size = vertical ? ImClamp(d.size, 200.f * dpi, ImMax(200.f * dpi, width * .45f)) : ImClamp(d.size, 140.f * dpi, ImMax(140.f * dpi, height * .6f));
		// Where the drawer is when it is open. The bottom one stays between the tabs of the side ones.
		const float inset = margin + tabThick + 6.f * dpi;
		ImVec2 omin, omax;
		if (side == Left)
		{
			omin = ImVec2(wmin.x + margin, wmin.y + margin);
			omax = ImVec2(omin.x + d.size, wmax.y - margin);
		}
		else if (side == Right)
		{
			omax = ImVec2(wmax.x - margin, wmax.y - margin);
			omin = ImVec2(omax.x - d.size, wmin.y + margin);
		}
		else
		{
			omin = ImVec2(wmin.x + inset, wmax.y - margin - d.size);
			omax = ImVec2(wmax.x - inset, wmax.y - margin);
		}

		// Open while the mouse is over the tab or over the drawer, or while something inside is in use
		const bool empty = windows.empty();
		const ImRect shown(ImVec2(omin.x - 4.f * dpi, omin.y - 4.f * dpi), ImVec2(omax.x + 4.f * dpi, omax.y + 4.f * dpi));
		const bool overDrawer = d.phase > .4f && shown.Contains(mouse);
		const bool want = !empty && (d.pinned || d.tabHovered || overDrawer || (d.open && IsBusy(side)));
		if (want)
		{
			d.open = true;
			d.leftAt = now;
		}
		else if (d.open && now - d.leftAt > .35)
			d.open = false;
		if (empty)
			d.open = false;
		d.phase = ModernUI::Step(d.phase, d.open ? 1.f : 0.f, 13.f);

		// It slides out from behind its edge
		const float travel = d.size + margin + 2.f * dpi, shift = travel * (1.f - ModernUI::EaseOut(d.phase));
		const ImVec2 offset = side == Left ? ImVec2(-shift, 0) : side == Right ? ImVec2(shift, 0) : ImVec2(0, shift);
		const ImVec2 hmin(omin.x + offset.x, omin.y + offset.y), hmax(omax.x + offset.x, omax.y + offset.y);

		// The inner edge resizes the drawer
		if (d.phase > .98f)
		{
			const float grip = 6.f * dpi;
			const ImRect edge = side == Left ? ImRect(hmax.x - grip, hmin.y + rounding, hmax.x, hmax.y - rounding)
				: side == Right ? ImRect(hmin.x, hmin.y + rounding, hmin.x + grip, hmax.y - rounding)
				: ImRect(hmin.x + rounding, hmin.y, hmax.x - rounding, hmin.y + grip);
			const bool overEdge = edge.Contains(mouse) && !ImGui::IsAnyItemActive();
			if (overEdge && ImGui::IsMouseClicked(0))
				d.resizing = true;
			if (d.resizing)
			{
				if (!ImGui::IsMouseDown(0))
					d.resizing = false;
				else
					d.size += side == Left ? io.MouseDelta.x : side == Right ? -io.MouseDelta.x : -io.MouseDelta.y;
			}
			if (overEdge || d.resizing)
				ImGui::SetMouseCursor(vertical ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS);
		}
		else
			d.resizing = false;

		// The drawer: a rounded window with a dock space for the panels. Hidden, it stays out of the view and draws nothing.
		const bool hidden = d.phase <= .002f;
		ImGui::SetNextWindowPos(hmin);
		ImGui::SetNextWindowSize(ImVec2(hmax.x - hmin.x, hmax.y - hmin.y));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, rounding);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(5.f * dpi, 5.f * dpi));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
		ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
			ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoDocking |
			ImGuiWindowFlags_NoFocusOnAppearing;
		if (hidden)
			flags |= ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoInputs;
		ImGui::Begin(hostNames[side], nullptr, flags);
		ImGui::DockSpace(DockId(side), ImVec2(0, 0), (ImGuiDockNodeFlags)ImGuiDockNodeFlags_NoWindowMenuButton);
		ImGui::End();
		ImGui::PopStyleVar(3);

		// The tab at the outer edge of the drawer: it moves together with the drawer
		if (empty)
		{
			d.tabHovered = false;
			continue;
		}
		ImVec2 tmin, tmax;
		if (side == Left)
		{
			tmin = ImVec2(ImMax(wmin.x + 2.f * dpi, hmax.x + 5.f * dpi), (wmin.y + wmax.y - tabLong) * .5f);
			tmax = ImVec2(tmin.x + tabThick, tmin.y + tabLong);
		}
		else if (side == Right)
		{
			tmax = ImVec2(ImMin(wmax.x - 2.f * dpi, hmin.x - 5.f * dpi), (wmin.y + wmax.y + tabLong) * .5f);
			tmin = ImVec2(tmax.x - tabThick, tmax.y - tabLong);
		}
		else
		{
			tmax = ImVec2((wmin.x + wmax.x + tabLong) * .5f, ImMin(wmax.y - 2.f * dpi, hmin.y - 5.f * dpi));
			tmin = ImVec2(tmax.x - tabLong, tmax.y - tabThick);
		}
		DrawTab(side, tmin, tmax, windows);
	}
}
} // namespace UIDrawers
