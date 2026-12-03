#pragma once
#include "../../XrEUI/imgui_internal.h"
#include "UIDrawers.h"

// The scene takes the whole workspace, panels are in drawers at its edges (UIDrawers).
// The layout version is kept in the preferences: an old saved layout of docked panels is replaced once.
namespace UIWorkspace
{
enum
{
	LayoutVersion = 3
};

inline bool &ResetRequested()
{
	static bool reset = false;
	return reset;
}

inline void ApplyLayout()
{
	CLevelPreferences *prefs = dynamic_cast<CLevelPreferences *>(EPrefs);
	const bool outdated = prefs && prefs->LayoutVersion < LayoutVersion;
	if (!ResetRequested() && !outdated)
		return;
	// The workspace has to exist: the drawers are measured by it
	if (!ImGui::FindWindowByName("Master DockSpace"))
		return;
	ResetRequested() = false;
	UIDrawers::Layout();
	if (prefs)
		prefs->LayoutVersion = LayoutVersion;
}
} // namespace UIWorkspace
