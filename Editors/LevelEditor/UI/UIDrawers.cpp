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
	float inset = 0.f;	 // covered, and the tab beyond it: what the editors without a scene keep free
	// Panels which were in the drawer last frame. A panel coming into a closed drawer is news on its tab
	// until the drawer opens.
	ImVector<ImGuiID> known;
	bool knownReady = false;
	ImVector<ImGuiWindow *> fresh;
	ImVec2 openMin, openMax; // where the drawer is when it is open, measured by Draw()
};

Drawer drawers[SideCount];
// The workspace as Draw() measured it
ImVec2 area0, area1;
// The tab of a drawer carried by the mouse: dropped on another side, the drawers swap their panels
int carrying = -1;
// Swap the panels of these drawers at the beginning of the next frame, out of any Begin()
int swapFrom = -1, swapTo = -1;
// The side every panel was in the last time it was docked: a panel left floating goes back there
ImGuiStorage lastSide;
// A panel carried by the mouse and the drawer it is over: dropped there it is docked there,
// even where ImGui itself found no place for it
ImVector<ImGuiID> carriedPanels;
int panelTarget = -1;

// ---- animation
float hints = 0.f;                 // the drop zones fade in while something is carried
float hotness[SideCount] = {};     // the zone under the mouse grows and lights up
ImVec2 ghostPos;                   // the carried tab follows the mouse with a little lag
float ghostShow = 0.f, ghostAcross = 0.f; // it appears, and turns along the edge it is over
int ghostSide = -1;                // the drawer the ghost stands for, while it shows
// A drop nowhere: the ghost flies back to its tab
bool ghostReturning = false;
// The swap: the two drawers fly to each other's place, then slide out with what they hold now
struct Flight
{
	int a = -1, b = -1;
	double start = -1.;
	ImRect fromA, fromB;
	ImVector<ImGuiWindow *> windowsA, windowsB; // what flies from a to b and from b to a
} flight;
const double kFlightTime = .42;
bool Flying() { return flight.a >= 0 && ImGui::GetTime() - flight.start < kFlightTime; }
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

// A panel is dragged by its tab or by its title: it may be docked into any drawer
bool PanelDragged()
{
	ImGuiContext &g = *GImGui;
	return g.DragDropActive && g.DragDropPayload.IsDataType(IMGUI_PAYLOAD_TYPE_WINDOW);
}

// The strip along the edge of the workspace which stands for a drawer while something is carried to it
ImRect EdgeZone(int side)
{
	const float zone = 64.f * XrUIManager::GetUIScale();
	if (side == Left)
		return ImRect(area0, ImVec2(area0.x + zone, area1.y));
	if (side == Right)
		return ImRect(ImVec2(area1.x - zone, area0.y), area1);
	return ImRect(ImVec2(area0.x + zone, area1.y - zone), ImVec2(area1.x - zone, area1.y));
}

// The drawer under the mouse: an open drawer itself, the tab of one or the strip of its edge
int HotSide(const ImVec2 &mouse)
{
	for (int side = 0; side < SideCount; ++side)
		if (drawers[side].phase > .4f && ImRect(drawers[side].openMin, drawers[side].openMax).Contains(mouse))
			return side;
	for (int side = 0; side < SideCount; ++side)
		if (drawers[side].hasPanels && ImRect(drawers[side].tabMin, drawers[side].tabMax).Contains(mouse))
			return side;
	for (int side = 0; side < SideCount; ++side)
		if (EdgeZone(side).Contains(mouse))
			return side;
	return -1;
}

const char *SideName(int side) { return side == Left ? "left" : side == Right ? "right" : "bottom"; }

// The panels of two drawers change places, the pin goes with them
void Swap(int a, int b)
{
	ImVector<ImGuiWindow *> wa, wb;
	CollectWindows(ImGui::DockBuilderGetNode(DockId(a)), wa);
	CollectWindows(ImGui::DockBuilderGetNode(DockId(b)), wb);
	for (ImGuiWindow *window : wa)
	{
		ImGui::DockBuilderDockWindow(window->Name, DockId(b));
		lastSide.SetInt(window->ID, b + 1);
	}
	for (ImGuiWindow *window : wb)
	{
		ImGui::DockBuilderDockWindow(window->Name, DockId(a));
		lastSide.SetInt(window->ID, a + 1);
	}
	ImSwap(drawers[a].pinned, drawers[b].pinned);
	// The flight: from where each drawer is (or would be, when hidden) to the place of the other
	flight.a = a;
	flight.b = b;
	flight.start = ImGui::GetTime();
	flight.fromA = ImRect(drawers[a].openMin, drawers[a].openMax);
	flight.fromB = ImRect(drawers[b].openMin, drawers[b].openMax);
	flight.windowsA = wa;
	flight.windowsB = wb;
	for (int side : {a, b})
	{
		Drawer &d = drawers[side];
		// the drawers hide at once, the flight takes their place; they slide out when it lands
		d.open = false;
		d.phase = 0.f;
		d.fresh.clear();
		d.knownReady = false; // what came is not news
	}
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
	d.tabHovered = ImGui::IsItemHovered() && carrying < 0;
	// Pulled away, the tab carries the drawer: dropped on another side the two drawers swap their panels.
	// A click without pulling pins the drawer.
	if (ImGui::IsItemActive() && carrying < 0 && !Flying() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 8.f * dpi))
	{
		carrying = side;
		ghostSide = side;
		ghostReturning = false;
		ghostPos = ImVec2((min.x + max.x) * .5f, (min.y + max.y) * .5f);
		ghostAcross = side == Bottom ? 1.f : 0.f;
	}
	// The drop of a carried tab is handled by DrawTabs() when the mouse is released
	if (ImGui::IsItemDeactivated() && carrying != side)
	{
		d.pinned = !d.pinned;
		d.open = true;
		d.leftAt = ImGui::GetTime();
	}
	const ImGuiStyle &style = ImGui::GetStyle();
	ImGuiStorage *storage = ImGui::GetStateStorage();
	const float over = ModernUI::AnimateState(storage, ImGui::GetID("over"), d.tabHovered || d.open);
	const float pin = ModernUI::AnimateState(storage, ImGui::GetID("pin"), d.pinned, 14.f);
	// Its ghost is carried away: only a trace of the tab stays at the edge
	const float lifted = ModernUI::AnimateState(storage, ImGui::GetID("lifted"), ghostSide == side && ghostShow > .01f, 16.f);
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * (1.f - .7f * lifted));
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
	ImGui::PopStyleVar(); // the alpha of the lifted tab
	if (d.tabHovered && !ImGui::IsItemActive())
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
		ImGui::TextDisabled("Drag to another side to swap the drawers");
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

void GetInsets(float &left, float &right, float &bottom)
{
	left = drawers[Left].inset;
	right = drawers[Right].inset;
	bottom = drawers[Bottom].inset;
}

void SetPinned(Side side, bool pinned)
{
	drawers[side].pinned = pinned;
	if (pinned)
		drawers[side].open = true;
}

void Draw()
{
	// The tab of a drawer was dropped on another side
	if (swapFrom >= 0 && swapTo >= 0)
		Swap(swapFrom, swapTo);
	swapFrom = swapTo = -1;
	// The flight of the swap has landed: both drawers slide out for a moment to show what they hold now
	if (flight.a >= 0 && !Flying())
	{
		for (int side : {flight.a, flight.b})
		{
			drawers[side].open = true;
			drawers[side].leftAt = ImGui::GetTime() + .7;
		}
		flight.a = flight.b = -1;
		flight.windowsA.clear();
		flight.windowsB.clear();
	}

	// A panel carried by the mouse: which drawer it is over. Released there and still floating (ImGui found
	// no dock target in it), it is docked there all the same.
	{
		ImGuiContext &ctx = *GImGui;
		if (PanelDragged())
		{
			carriedPanels.clear();
			ImGuiWindow *payload = *(ImGuiWindow **)ctx.DragDropPayload.Data;
			if (payload && payload->DockNodeAsHost)
			{
				for (ImGuiWindow *window : payload->DockNodeAsHost->Windows)
					carriedPanels.push_back(window->ID);
			}
			else if (payload)
				carriedPanels.push_back(payload->ID);
			panelTarget = HotSide(ImGui::GetIO().MousePos);
		}
		else if (!carriedPanels.empty())
		{
			if (panelTarget >= 0)
				for (ImGuiID id : carriedPanels)
					if (ImGuiWindow *window = ImGui::FindWindowByID(id))
						if (window->DockId == 0)
							lastSide.SetInt(id, panelTarget + 1);
			carriedPanels.clear();
			panelTarget = -1;
		}
	}

	// A panel which floats (it was undocked or never docked) goes back to its drawer, the one it was in last:
	// in the Level Editor every panel lives in a drawer. Not while it is carried: it may be dropped into another drawer.
	const ImGuiContext &g = *GImGui;
	const bool dragging = g.MovingWindow || g.DragDropActive || ImGui::IsMouseDown(ImGuiMouseButton_Left);
	if (CWorkspace *workspace = Workspaces::Active())
		if (!dragging)
			for (int side = 0; side < SideCount; ++side)
				for (const char *const *name = workspace->Panels(side); name && *name; ++name)
					if (ImGuiWindow *window = ImGui::FindWindowByName(*name))
						if (window->DockId == 0 && !window->DockIsActive)
						{
							const int home = lastSide.GetInt(window->ID, side + 1) - 1;
							ImGui::DockBuilderDockWindow(*name, DockId(home >= 0 && home < SideCount ? home : side));
						}
	const float dpi = XrUIManager::GetUIScale();
	ImVec2 wmin, wmax;
	Workspace(wmin, wmax);
	area0 = wmin;
	area1 = wmax;
	// A panel carried by the mouse opens the drawer it is over, even an empty one, so it can be docked there
	const int dropSide = PanelDragged() ? HotSide(ImGui::GetIO().MousePos) : -1;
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
		for (ImGuiWindow *window : windows)
			lastSide.SetInt(window->ID, side + 1);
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

		d.openMin = omin;
		d.openMax = omax;

		// Open while the mouse is over the tab or over the drawer, or while something inside is in use
		const bool empty = windows.empty();
		const bool dropHere = dropSide == side;
		const ImRect shown(ImVec2(omin.x - 4.f * dpi, omin.y - 4.f * dpi), ImVec2(omax.x + 4.f * dpi, omax.y + 4.f * dpi));
		const bool overDrawer = d.phase > .4f && shown.Contains(mouse) && carrying < 0;
		const bool want = dropHere || (!empty && (d.pinned || d.tabHovered || overDrawer || (d.open && IsBusy(side) && dropSide < 0)));
		if (want)
		{
			d.open = true;
			d.leftAt = now;
		}
		else if (d.open && now - d.leftAt > (dropSide >= 0 ? .15 : .35))
			d.open = false;
		if (empty && !dropHere && !(d.open && PanelDragged()))
			d.open = false;
		// The flight of a swap takes the place of both drawers
		if (Flying() && (side == flight.a || side == flight.b))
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
		d.inset = d.covered;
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
		const float gap = 4.f * dpi;
		d.inset = side == Left ? tmax.x - wmin.x + gap : side == Right ? wmax.x - tmin.x + gap : wmax.y - tmin.y + gap;
	}
}

void DrawDropHints();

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
	DrawDropHints();
}

namespace
{
ImU32 Color(const ImVec4 &c) { return ImGui::ColorConvertFloat4ToU32(c); } // no style alpha: the foreground list is ours

float EaseInOut(float t)
{
	t = ImSaturate(t);
	return t < .5f ? 4.f * t * t * t : 1.f - powf(-2.f * t + 2.f, 3.f) * .5f;
}

ImVec2 Lerp(const ImVec2 &a, const ImVec2 &b, float t) { return ImVec2(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t); }

// The carried tab: a pill of glass with the icons of the panels of its drawer
void DrawPill(ImDrawList *draw, const ImVec2 &min, const ImVec2 &max, const ImVector<ImGuiWindow *> &windows, bool across, float alpha)
{
	const ImGuiStyle &style = ImGui::GetStyle();
	const float dpi = XrUIManager::GetUIScale();
	const float rounding = ImMin(max.x - min.x, max.y - min.y) * .5f;
	ImVec4 surface = ModernUI::Mix(style.Colors[ImGuiCol_WindowBg], style.Colors[ImGuiCol_Text], .1f);
	surface.w = .95f * alpha;
	draw->AddRectFilled(ImVec2(min.x + 3.f * dpi, min.y + 7.f * dpi), ImVec2(max.x + 3.f * dpi, max.y + 7.f * dpi), IM_COL32(0, 0, 0, int(80 * alpha)), rounding);
	draw->AddRectFilled(min, max, Color(surface), rounding);
	draw->AddRect(min, max, Color(ModernUI::Alpha(style.Colors[ImGuiCol_CheckMark], alpha)), rounding, 0, 1.6f * dpi);
	const float icon = 13.f * dpi, step = icon + 7.f * dpi;
	const int count = ImMin(windows.Size, 3);
	const ImVec2 c((min.x + max.x) * .5f, (min.y + max.y) * .5f);
	for (int i = 0; i < count; ++i)
	{
		const float at = (i - (count - 1) * .5f) * step;
		const ImVec2 center = across ? ImVec2(c.x + at, c.y) : ImVec2(c.x, c.y + at);
		if (const char *path = ModernUI::CaptionIcon(windows[i]->Name, true))
			ModernUI::DrawPath(path, ImVec2(center.x - icon * .5f, center.y - icon * .5f), icon, Color(ModernUI::Alpha(style.Colors[ImGuiCol_Text], alpha)), draw);
	}
}

// A drawer in flight: its glass with the names of its panels
void DrawCard(ImDrawList *draw, const ImRect &r, const ImVector<ImGuiWindow *> &windows, float alpha)
{
	const ImGuiStyle &style = ImGui::GetStyle();
	const float dpi = XrUIManager::GetUIScale();
	const float rounding = 14.f * dpi;
	ImVec4 surface = ModernUI::Mix(style.Colors[ImGuiCol_WindowBg], style.Colors[ImGuiCol_Text], .07f);
	surface.w = .93f * alpha;
	draw->AddRectFilled(ImVec2(r.Min.x + 4.f * dpi, r.Min.y + 10.f * dpi), ImVec2(r.Max.x + 4.f * dpi, r.Max.y + 10.f * dpi), IM_COL32(0, 0, 0, int(70 * alpha)), rounding);
	draw->AddRectFilled(r.Min, r.Max, Color(surface), rounding);
	draw->AddRect(r.Min, r.Max, Color(ModernUI::Alpha(style.Colors[ImGuiCol_CheckMark], .8f * alpha)), rounding, 0, 1.5f * dpi);
	draw->PushClipRect(r.Min, r.Max, true);
	const float icon = 14.f * dpi, row = ImGui::GetFontSize() + 12.f * dpi;
	ImVec2 p(r.Min.x + 14.f * dpi, r.Min.y + 12.f * dpi);
	for (ImGuiWindow *window : windows)
	{
		if (p.y + row > r.Max.y)
			break;
		if (const char *path = ModernUI::CaptionIcon(window->Name, true))
			ModernUI::DrawPath(path, ImVec2(p.x, p.y + (row - icon) * .5f - 3.f * dpi), icon, Color(ModernUI::Alpha(style.Colors[ImGuiCol_CheckMark], alpha)), draw);
		draw->AddText(ImVec2(p.x + icon + 8.f * dpi, p.y + (row - ImGui::GetFontSize()) * .5f - 3.f * dpi), Color(ModernUI::Alpha(style.Colors[ImGuiCol_Text], alpha)),
			window->Name, ImGui::FindRenderedTextEnd(window->Name));
		p.y += row;
	}
	draw->PopClipRect();
}

void DrawLabel(ImDrawList *draw, const ImVec2 &at, const char *text, float alpha)
{
	const ImGuiStyle &style = ImGui::GetStyle();
	const float dpi = XrUIManager::GetUIScale();
	const ImVec2 ts = ImGui::CalcTextSize(text);
	ImVec4 surface = ModernUI::Mix(style.Colors[ImGuiCol_WindowBg], style.Colors[ImGuiCol_Text], .1f);
	surface.w = .95f * alpha;
	draw->AddRectFilled(ImVec2(at.x - 9.f * dpi, at.y - 5.f * dpi), ImVec2(at.x + ts.x + 9.f * dpi, at.y + ts.y + 5.f * dpi), Color(surface), 8.f * dpi);
	draw->AddText(at, Color(ModernUI::Alpha(style.Colors[ImGuiCol_Text], alpha)), text);
}
} // namespace

// While a panel or the tab of a drawer is carried: the edges it can go to, the carried tab itself,
// and the flight of the drawers when they swap
void DrawDropHints()
{
	const float dpi = XrUIManager::GetUIScale();
	const ImGuiIO &io = ImGui::GetIO();
	const ImVec2 mouse = io.MousePos;
	const bool panel = PanelDragged();
	const ImGuiStyle &style = ImGui::GetStyle();
	const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
	ImDrawList *draw = ImGui::GetForegroundDrawList(ImGui::GetMainViewport());

	// The carried tab is dropped: on another side the drawers swap (next frame, out of any Begin), elsewhere it flies back
	if (carrying >= 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
	{
		const int target = HotSide(mouse);
		if (target >= 0 && target != carrying)
		{
			swapFrom = carrying;
			swapTo = target;
			ghostSide = -1; // the flight takes over
			ghostShow = 0.f;
		}
		else
			ghostReturning = true;
		carrying = -1;
	}

	const bool active = carrying >= 0 || panel;
	const int hot = active ? HotSide(mouse) : -1;
	hints = ModernUI::Step(hints, active ? 1.f : 0.f, active ? 12.f : 9.f);
	for (int side = 0; side < SideCount; ++side)
		hotness[side] = ModernUI::Step(hotness[side], side == hot && side != carrying ? 1.f : 0.f, 16.f);

	// ---- the zones at the edges: they slide in, the one under the mouse grows and lights up
	if (hints > .005f)
	{
		const float pulse = .5f + .5f * sinf(float(ImGui::GetTime()) * 4.f);
		const float slide = (1.f - ModernUI::EaseOut(hints)) * 28.f * dpi;
		for (int side = 0; side < SideCount; ++side)
		{
			if (side == carrying || side == ghostSide)
				continue;
			const Drawer &d = drawers[side];
			const float h = hotness[side];
			// An open drawer is a target itself: its edge lights up instead of the zone
			if (d.phase > .05f)
			{
				const float a = hints * h * ImSaturate(d.phase);
				if (a > .01f)
					draw->AddRect(d.openMin, d.openMax, Color(ModernUI::Alpha(accent, .9f * a)), 14.f * dpi, 0, 2.f * dpi);
			}
			const float a = hints * (1.f - ImSaturate(d.phase * 2.f));
			if (a < .01f)
				continue;
			ImRect zone = EdgeZone(side);
			zone.Expand(-6.f * dpi);
			const float grow = 12.f * dpi * h;
			if (side == Left)
			{
				zone.Max.x += grow;
				zone.Translate(ImVec2(-slide, 0));
			}
			else if (side == Right)
			{
				zone.Min.x -= grow;
				zone.Translate(ImVec2(slide, 0));
			}
			else
			{
				zone.Min.y -= grow;
				zone.Translate(ImVec2(0, slide));
			}
			const float fill = (.07f + .04f * pulse) * (1.f - h) + .28f * h;
			draw->AddRectFilled(zone.Min, zone.Max, Color(ModernUI::Alpha(accent, fill * a)), 12.f * dpi);
			draw->AddRect(zone.Min, zone.Max, Color(ModernUI::Alpha(accent, (.35f + .55f * h) * a)), 12.f * dpi, 0, (1.f + h) * dpi);
		}
	}

	// ---- the carried tab: it follows the mouse, turns along the edge it is over, and flies back when dropped nowhere
	ImVec2 target = mouse;
	float acrossTarget = ghostAcross;
	if (carrying >= 0)
	{
		ghostShow = ModernUI::Step(ghostShow, 1.f, 14.f);
		acrossTarget = (hot >= 0 && hot != carrying ? hot : carrying) == Bottom ? 1.f : 0.f;
	}
	else if (ghostReturning && ghostSide >= 0)
	{
		const Drawer &home = drawers[ghostSide];
		target = ImVec2((home.tabMin.x + home.tabMax.x) * .5f, (home.tabMin.y + home.tabMax.y) * .5f);
		acrossTarget = ghostSide == Bottom ? 1.f : 0.f;
		const float dx = target.x - ghostPos.x, dy = target.y - ghostPos.y;
		if (dx * dx + dy * dy < 9.f * dpi * dpi)
			ghostShow = ModernUI::Step(ghostShow, 0.f, 14.f);
	}
	else
		ghostShow = ModernUI::Step(ghostShow, 0.f, 14.f);
	const float follow = 1.f - expf(-io.DeltaTime * (carrying >= 0 ? 30.f : 13.f));
	ghostPos = Lerp(ghostPos, target, follow);
	ghostAcross = ModernUI::Step(ghostAcross, acrossTarget, 12.f);
	if (carrying < 0 && ghostShow <= .005f)
	{
		ghostSide = -1;
		ghostReturning = false;
	}
	if (ghostSide >= 0 && ghostShow > .005f)
	{
		ImVector<ImGuiWindow *> windows;
		CollectWindows(ImGui::DockBuilderGetNode(DockId(ghostSide)), windows);
		const float thick = 22.f * dpi, along = 92.f * dpi;
		const float scale = .8f + .2f * ModernUI::EaseOut(ghostShow) + (carrying >= 0 ? .06f : 0.f);
		const float turn = EaseInOut(ghostAcross);
		const ImVec2 size(ImLerp(thick, along, turn) * scale, ImLerp(along, thick, turn) * scale);
		const ImVec2 min(ghostPos.x - size.x * .5f, ghostPos.y - size.y * .5f), max(min.x + size.x, min.y + size.y);
		DrawPill(draw, min, max, windows, turn > .5f, ghostShow);
		if (carrying >= 0)
		{
			char text[96];
			if (hot >= 0 && hot != carrying)
				ImFormatString(text, sizeof(text), drawers[hot].hasPanels ? "Swap with the %s drawer" : "Move to the %s", SideName(hot));
			else
				ImFormatString(text, sizeof(text), "Drop on another side");
			DrawLabel(draw, ImVec2(max.x + 12.f * dpi, max.y + 6.f * dpi), text, ghostShow);
		}
	}
	else if (panel && hot >= 0 && drawers[hot].phase < .6f)
	{
		char text[96];
		ImFormatString(text, sizeof(text), "Dock into the %s drawer", SideName(hot));
		DrawLabel(draw, ImVec2(mouse.x + 18.f * dpi, mouse.y + 22.f * dpi), text, hints);
	}

	// ---- the swap: each drawer flies to the place of the other, a little lifted on the way
	if (Flying())
	{
		const float t = EaseInOut(float((ImGui::GetTime() - flight.start) / kFlightTime));
		const float lift = sinf(t * IM_PI);
		const auto fly = [&](const ImRect &from, const ImRect &to, const ImVector<ImGuiWindow *> &windows) {
			if (windows.empty())
				return;
			ImRect r(Lerp(from.Min, to.Min, t), Lerp(from.Max, to.Max, t));
			const ImVec2 c = r.GetCenter();
			const float shrink = 1.f - .1f * lift;
			r = ImRect(ImVec2(c.x - r.GetWidth() * .5f * shrink, c.y - r.GetHeight() * .5f * shrink - 10.f * dpi * lift),
				ImVec2(c.x + r.GetWidth() * .5f * shrink, c.y + r.GetHeight() * .5f * shrink - 10.f * dpi * lift));
			DrawCard(draw, r, windows, 1.f);
		};
		fly(flight.fromA, flight.fromB, flight.windowsA);
		fly(flight.fromB, flight.fromA, flight.windowsB);
	}
}
} // namespace UIDrawers
