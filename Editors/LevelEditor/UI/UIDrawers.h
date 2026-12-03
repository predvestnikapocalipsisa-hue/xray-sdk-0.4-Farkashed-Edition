#pragma once

// The scene takes the whole workspace. Panels live in rounded drawers at its edges: a drawer slides out while the
// mouse is over its tab or over the drawer itself and hides again a moment after the mouse has left. A click on the
// tab pins the drawer open. Every drawer is a dock space, so panels can be moved between drawers by their tabs:
// a panel carried to an edge opens the drawer there, even an empty one. The tab of a drawer carried to another
// edge swaps the panels of the two drawers. A panel dropped nowhere goes back to the drawer it was in.
namespace UIDrawers
{
enum Side
{
	Left,
	Right,
	Bottom,
	SideCount
};

// Panels go to their drawers: on the first start of this layout and when the workspace is reset
void Layout();

// At the very beginning of the frame, before any panel: drawers with their dock spaces.
// A panel submitted before its drawer would be undocked by ImGui.
void Draw();

// At the end of the frame: the tabs at the edges, over everything
void DrawTabs();

// The drawer of this side is shown now (open or opening)
bool IsShown(Side side);

void SetPinned(Side side, bool pinned);

// How much of the scene the drawers cover now, from each edge of the workspace (animated)
void GetCovered(float &left, float &right, float &bottom);
// What the drawers and their tabs take from the edges: the editors drawn instead of the scene keep it free
void GetInsets(float &left, float &right, float &bottom);
} // namespace UIDrawers
