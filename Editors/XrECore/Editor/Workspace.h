#pragma once

#include "UI_MainCommand.h"
#include <functional>
#include <string>

class TUI;
class CToolCustom;
class CCustomPreferences;

// One editor inside the SDK: Level, Actor, Shader or Particle. They share the window, the device, the render view,
// the drawers and the libraries; each has its own tools, commands, preferences, camera and panels.
// The Level Editor is the host: it owns the main loop and the TUI. The others come from their own DLLs.
class ECORE_API CWorkspace
{
public:
	virtual ~CWorkspace() {}

	virtual LPCSTR Name() const = 0;  // as TUI::EditorName: "level", "actor"...
	virtual LPCSTR Title() const = 0; // on the tab
	virtual LPCSTR Icon() const = 0;  // ModernUI::IconPath name

	// The first activation. Tools, commands and preferences of the workspace are empty and installed:
	// the workspace fills them (Tools, EPrefs, RegisterCommand...). False: the workspace can't work.
	virtual bool Create() = 0;
	// At the end of the SDK, the workspace is active while it is destroyed
	virtual void Destroy() = 0;
	virtual void OnActivate() {}
	virtual void OnDeactivate() {}

	// The frame of an active workspace: its menu bar, its toolbar, its panels for the drawers
	virtual void DrawMenu() = 0;
	virtual void DrawToolbar() = 0;
	// The buttons of this editor in the toolbar of the host, after the common ones
	virtual void DrawToolbarExtras() {}
	virtual void DrawPanels() = 0;
	// Dialogs and windows over everything
	virtual void DrawOverlays() {}
	// An editor without a 3D scene (Script Editor): the host draws no viewport and no scene tools,
	// the workspace fills the place of the viewport itself, between the drawers
	virtual bool HasViewport() const { return true; }
	virtual void DrawCentral(const ImVec2 &min, const ImVec2 &max) {}

	// Names of the panels living in a drawer (0 left, 1 right, 2 bottom), null-terminated list
	virtual const char *const *Panels(int side) const = 0;

	// The editor's own TUI: shortcuts, status, caption. Null for the host, its TUI is UI itself.
	virtual TUI *Main() { return nullptr; }

	// Kept by the manager while the workspace is not active
	struct SState
	{
		CToolCustom *tools = nullptr;
		CCustomPreferences *prefs = nullptr;
		ECommandVec commands;
		Fvector cameraHPB = {0, 0, 0};
		Fvector cameraPosition = {0, 0, 0};
		bool hasCamera = false;
		bool created = false;
		bool failed = false;
	} State;
};

namespace Workspaces
{
	struct FileDialogRequest
	{
		bool save = false;
		std::string directoryAlias, extension, initial;
		std::function<void(const std::string &)> complete;
		bool utf8Paths = false;
	};
	ECORE_API bool ChooseFile(FileDialogRequest request);
	ECORE_API bool TakeFileDialog(FileDialogRequest &request);
	ECORE_API void FinishFileDialog();
	// The host registers itself first, it is active from the start
	ECORE_API void Register(CWorkspace *workspace);
	// Loads the workspaces of the other editors: <Name>Editor.dll exporting SDKCreateWorkspace
	ECORE_API void LoadModules();
	// "--workspace <name>" of the launcher: that tab is opened on the first frame
	ECORE_API void ActivateFromCommandLine();
	ECORE_API int Count();
	ECORE_API CWorkspace *Get(int index);
	ECORE_API int ActiveIndex();
	ECORE_API CWorkspace *Active();
	ECORE_API CWorkspace *Find(LPCSTR name);
	// Is the host (Level) active?
	ECORE_API bool HostActive();
	// The TUI of the active workspace when it is not the host: TUI calls that differ by editor go there
	ECORE_API TUI *Delegate();
	// Switches at the beginning of the next frame (a switch during a frame would mix two editors)
	ECORE_API void Activate(int index);
	ECORE_API void Activate(LPCSTR name);
	ECORE_API void Update();
	// A shader-library reset affects resources owned by inactive editors as well.
	ECORE_API void OnDeviceDestroy();
	ECORE_API void OnDeviceCreate();
	// At the end of the SDK, before the host is destroyed
	ECORE_API void DestroyAll();

	// The tabs: drawn by the title bar of the window
	ECORE_API float DrawTabs(float x, float y, float height);

	// A pill of the toolbar with an icon and a label: lit while "on". Returns true when clicked.
	ECORE_API bool ToolbarButton(const char *label, const char *icon, bool on = false, const char *tip = nullptr, bool enabled = true);
	// Quiet text in the toolbar, centered on its buttons
	ECORE_API void ToolbarStatus(const char *text);
}

// Exported by every editor DLL that can live in the SDK
typedef CWorkspace *(__cdecl *SDKCreateWorkspaceProc)();
// Or, for a module of several workspaces, every one by its number and nullptr past the last
typedef CWorkspace *(__cdecl *SDKCreateWorkspaceExProc)(int index);
