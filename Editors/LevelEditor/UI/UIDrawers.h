#pragma once

// The scene takes the whole workspace. Panels live in rounded drawers at its edges: a drawer slides out while the
// mouse is over its tab or over the drawer itself and hides again a moment after the mouse has left. A click on the
// tab pins the drawer open. Every drawer is a dock space, so panels can be moved between drawers by their tabs.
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

// Before the panels: drawers with their dock spaces and the tabs at the edges
void Draw();

// The drawer of this side is shown now (open or opening)
bool IsShown(Side side);

void SetPinned(Side side, bool pinned);
} // namespace UIDrawers
