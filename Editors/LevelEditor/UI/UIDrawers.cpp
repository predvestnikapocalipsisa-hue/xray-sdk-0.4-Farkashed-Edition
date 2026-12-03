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
	ImVec2 tabMin, tabMax; // where the tab is, measured by Draw() for DrawTabs()
	bool hasPanels = false;
	// The dock of a hidden drawer is frozen where it was last drawn. It is drawn once out of the screen
	// before it freezes, so its panels stay out of the screen too.
	int parked = 0;   // ordinary frames drawn out of the screen while hidden
	ImVec2 parkedFor; // size of the workspace when it was parked
	float covered = 0.f; // from the edge of the workspace, follows the slide
	// Panels which were in the drawer last frame. A panel coming into a closed drawer is news on its tab
	// until the drawer opens.
	ImVector<ImGuiID> known;
	bool knownReady = false;
	ImVector<ImGuiWindow *> fresh;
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
	// Panels of other workspaces stay docked while they are not drawn: only the living ones count
	const int frame = ImGui::GetFrameCount();
	for (ImGuiWindow *window : node->Windows)
		if (window->LastFrameActive >= frame - 2)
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
	ImGui::SetNextWindowViewport(ImGui::GetMainViewport()->ID);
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
	// News: a panel was opened in the closed drawer
	const float news = ModernUI::AnimateState(storage, ImGui::GetID("news"), !d.fresh.empty(), 10.f);
	if (news > .01f)
	{
		const float r = 5.5f * dpi;
		const ImVec2 dot = side == Left ? ImVec2(max.x - 1.f * dpi, min.y + 1.f * dpi)
			: side == Right ? ImVec2(min.x + 1.f * dpi, min.y + 1.f * dpi) : ImVec2(max.x - 1.f * dpi, min.y + 1.f * dpi);
		const float pulse = .5f + .5f * sinf(float(ImGui::GetTime()) * 5.f);
		draw->AddCircleFilled(dot, r * (1.6f + .6f * pulse) * news, ImGui::GetColorU32(ModernUI::Alpha(accent, .22f * news * (1.f - pulse * .5f))), 24);
		draw->AddCircleFilled(dot, r * news, ImGui::GetColorU32(ModernUI::Alpha(accent, news)), 20);
		if (d.fresh.Size > 1 && news > .6f)
		{
			char text[8];
			ImFormatString(text, sizeof(text), "%d", ImMin(d.fresh.Size, 9));
			const float font = 9.f * dpi;
			const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(font, FLT_MAX, 0.f, text);
			draw->AddText(ImGui::GetFont(), font, ImVec2(floorf(dot.x - ts.x * .5f), floorf(dot.y - ts.y * .5f)), IM_COL32(255, 255, 255, int(255 * news)), text);
		}
	}
	if (d.tabHovered)
	{
		ImGui::BeginTooltip();
		for (ImGuiWindow *window : d.fresh)
		{
			ImGui::TextColored(accent, "New:");
			ImGui::SameLine();
			ImGui::TextUnformatted(window->Name, ImGui::FindRenderedTextEnd(window->Name));
		}
		if (!d.fresh.empty())
			ImGui::Separator();
		for (ImGuiWindow *window : windows)
			ImGui::TextUnformatted(window->Name, ImGui::FindRenderedTextEnd(window->Name));
		ImGui::TextDisabled(d.pinned ? "Click to unpin" : "Click to pin open");
		ImGui::EndTooltip();
	}
	ImGui::End();
	ImGui::PopStyleVar(3);
}
} // namespace

// Panels and their drawers: every workspace has its own
void Layout()
{
	ImVec2 min, max;
	Workspace(min, max);
	const float dpi = XrUIManager::GetUIScale();
	for (int side = 0; side < SideCount; ++side)
	{
		const ImGuiID id = DockId(side);
		ImGui::DockBuilderRemoveNode(id);
		ImGui::DockBuilderAddNode(id, ImGuiDockNodeFlags_DockSpace);
		const float size = DefaultSize(side) * dpi;
		ImGui::DockBuilderSetNodeSize(id, side == Bottom ? ImVec2(max.x - min.x, size) : ImVec2(size, max.y - min.y));
		for (int w = 0; w < Workspaces::Count(); ++w)
			for (const char *const *name = Workspaces::Get(w)->Panels(side); name && *name; ++name)
				ImGui::DockBuilderDockWindow(*name, id);
		ImGui::DockBuilderFinish(id);
		drawers[side].size = 0.f;
	}
}

bool IsShown(Side side) { return drawers[side].phase > 0.f; }

void GetCovered(float &left, float &right, float &bottom)
{
	left = drawers[Left].covered;
	right = drawers[Right].covered;
	bottom = drawers[Bottom].covered;
}

void SetPinned(Side side, bool pinned)
{
	drawers[side].pinned = pinned;
	if (pinned)
		drawers[side].open = true;
}

void Draw()
{
	// A panel which floats (it was undocked or never docked) goes back to its drawer:
	// in the Level Editor every panel lives in a drawer
	if (CWorkspace *workspace = Workspaces::Active())
		for (int side = 0; side < SideCount; ++side)
			for (const char *const *name = workspace->Panels(side); name && *name; ++name)
				if (ImGuiWindow *window = ImGui::FindWindowByName(*name))
					if (window->DockId == 0 && !window->DockIsActive)
						ImGui::DockBuilderDockWindow(*name, DockId(side));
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
		// Where the drawer is when it is open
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
			// The bottom drawer stays between the open side drawers
			omin = ImVec2(wmin.x + margin + drawers[Left].covered, wmax.y - margin - d.size);
			omax = ImVec2(wmax.x - margin - drawers[Right].covered, wmax.y - margin);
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

		// It slides out from behind the edge of the screen. Hidden, it is wholly out of the screen:
		// the window stays in the main viewport (below), so it is clipped instead of getting a window of its own.
		const ImGuiViewport *viewport = ImGui::GetMainViewport();
		const float travel = side == Left ? omax.x - viewport->Pos.x + 4.f * dpi
			: side == Right ? viewport->Pos.x + viewport->Size.x - omin.x + 4.f * dpi
			: viewport->Pos.y + viewport->Size.y - omin.y + 4.f * dpi;
		const float shift = travel * (1.f - ModernUI::EaseOut(d.phase));
		d.covered = (d.size + margin) * ModernUI::EaseOut(d.phase);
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
		bool hidden = d.phase <= .002f;
		const ImVec2 workspace(wmax.x - wmin.x, wmax.y - wmin.y);
		if (!hidden || workspace.x != d.parkedFor.x || workspace.y != d.parkedFor.y)
			d.parked = 0;
		// Hidden but not parked yet: a few ordinary frames out of the screen (the layout of the dock may come a frame later)
		const bool freeze = hidden && d.parked >= 4;
		if (hidden && d.parked < 4)
		{
			++d.parked;
			d.parkedFor = workspace;
		}
		ImGui::SetNextWindowViewport(viewport->ID);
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
		// A hidden drawer is drawn with zero alpha: ImGui skips its items, the dock space only keeps the panels docked
		// and the panels are hidden, nothing of them is left on the screen to take the mouse.
		ImGui::PushStyleVar(ImGuiStyleVar_Alpha, freeze ? 0.f : ImGui::GetStyle().Alpha);
		ImGui::Begin(hostNames[side], nullptr, flags);
		ImGui::DockSpace(DockId(side), ImVec2(0, 0), (ImGuiDockNodeFlags)ImGuiDockNodeFlags_NoWindowMenuButton);
		ImGui::End();
		ImGui::PopStyleVar(4);

		// The tab at the outer edge of the drawer: it moves together with the drawer
		d.hasPanels = !empty;
		if (empty)
		{
			d.tabHovered = false;
			continue;
		}
		// The side tabs are at the top of the edge: the toolbar of the scene is centred in the free part of the view
		// and climbs when the bottom drawer opens, the top corners are always free
		const float tabY = wmin.y + 14.f * dpi;
		ImVec2 tmin, tmax;
		if (side == Left)
		{
			tmin = ImVec2(ImMax(wmin.x + 2.f * dpi, hmax.x + 5.f * dpi), tabY);
			tmax = ImVec2(tmin.x + tabThick, tmin.y + tabLong);
		}
		else if (side == Right)
		{
			tmin = ImVec2(ImMin(wmax.x - 2.f * dpi, hmin.x - 5.f * dpi) - tabThick, tabY);
			tmax = ImVec2(tmin.x + tabThick, tmin.y + tabLong);
		}
		else
		{
			tmax = ImVec2((wmin.x + wmax.x + tabLong) * .5f, ImMin(wmax.y - 2.f * dpi, hmin.y - 5.f * dpi));
			tmin = ImVec2(tmax.x - tabLong, tmax.y - tabThick);
		}
		d.tabMin = tmin;
		d.tabMax = tmax;
	}
}

void DrawTabs()
{
	for (int side = 0; side < SideCount; ++side)
	{
		Drawer &d = drawers[side];
		if (!d.hasPanels)
			continue;
		ImVector<ImGuiWindow *> windows;
		CollectWindows(ImGui::DockBuilderGetNode(DockId(side)), windows);
		// Which panels came and went
		ImVector<ImGuiID> now;
		for (ImGuiWindow *window : windows)
		{
			now.push_back(window->ID);
			if (d.knownReady && ImGui::GetTime() > 1.0 && !d.known.contains(window->ID) && d.phase < .5f && !d.fresh.contains(window))
				d.fresh.push_back(window);
		}
		for (int i = d.fresh.Size - 1; i >= 0; --i)
			if (!now.contains(d.fresh[i]->ID))
				d.fresh.erase(d.fresh.Data + i);
		d.known.swap(now);
		d.knownReady = true;
		// Seen: the drawer is open
		if (d.phase > .9f)
			d.fresh.clear();
		DrawTab(side, d.tabMin, d.tabMax, windows);
	}
}
} // namespace UIDrawers
