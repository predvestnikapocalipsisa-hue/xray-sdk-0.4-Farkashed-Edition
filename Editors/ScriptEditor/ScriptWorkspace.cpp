// The Script Editor as a workspace of the SDK: no scene, the IDE takes the place of the viewport
#include "stdafx.h"
#include "../XrECore/Editor/Workspace.h"
#include "ScriptIde.h"

namespace
{
// The SDK wants tools for every editor: these have no scene
class CScriptTool : public CToolCustom
{
public:
	void Render() override {}
	void RenderEnvironment() override {}
	void OnFrame() override {}
	bool OnCreate() override { return true; }
	void OnDestroy() override {}
	bool IfModified() override { return Ide ? Ide->AskSaveAll() : true; }
	bool IsModified() override { return Ide && Ide->AnyModified(); }
	void Modified() override {}
	LPCSTR GetInfo() override { return ""; }
	void ZoomObject(BOOL) override {}
	bool Load(LPCSTR) override { return true; }
	bool Save(LPCSTR, bool) override { return Ide ? Ide->SaveAll() : true; }
	void Reload() override {}
	void OnDeviceCreate() override {}
	void OnDeviceDestroy() override {}
	void Clear() override {}
	void OnShowHint(AStringVec &) override {}
	bool MouseStart(TShiftState) override { return false; }
	bool MouseEnd(TShiftState) override { return false; }
	void MouseMove(TShiftState) override {}
	bool Pick(TShiftState) override { return false; }
	bool RayPick(const Fvector &, const Fvector &, float &, Fvector *, Fvector *) override { return false; }
	void ShowProperties(LPCSTR) override {}
	void UpdateProperties(BOOL) override {}
	void RefreshProperties() override {}
	xr_string DiscordDocument() override { return Ide ? Ide->Caption() : "scripts"; }

	CCommandVar CommandUndo(CCommandVar, CCommandVar)
	{
		if (Ide)
			Ide->Undo();
		return TRUE;
	}
	CCommandVar CommandRedo(CCommandVar, CCommandVar)
	{
		if (Ide)
			Ide->Redo();
		return TRUE;
	}
	CCommandVar CommandSave(CCommandVar, CCommandVar) { return Ide ? Ide->SaveActive() : FALSE; }
};

CCommandVar CommandNothing(CCommandVar, CCommandVar) { return TRUE; }

class CScriptMain : public TUI
{
	typedef TUI inherited;

public:
	CScriptTool *tool = nullptr;

	void OutUICursorPos() override {}
	void OutGridSize() override {}
	void OutInfo() override {}
	void RealUpdateScene() override {}
	char *GetCaption() override { return const_cast<char *>(Ide ? Ide->Caption() : "scripts"); }
	void OutCameraPos() override {}
	void SetStatus(LPCSTR s, bool bOutLog) override
	{
		if (bOutLog && s && s[0])
			ELog.Msg(mtInformation, "%s", s);
	}
	void ResetStatus() override {}
	// The keys belong to the text while it is edited, nothing of the scene runs here
	bool ApplyShortCut(DWORD Key, TShiftState Shift) override
	{
		if (Ide && Ide->WantsKeyboard())
			return true;
		return ApplyGlobalShortCut(Key, Shift);
	}
	bool ApplyGlobalShortCut(DWORD Key, TShiftState Shift) override
	{
		if (Ide && Ide->WantsKeyboard())
			return true;
		return inherited::ApplyGlobalShortCut(Key, Shift);
	}
	LPCSTR EditorName() override { return "script"; }
	LPCSTR EditorDesc() override { return "Script Editor"; }
	void RegisterCommands() override
	{
		inherited::RegisterCommands();
		REGISTER_CMD_C(COMMAND_UNDO, tool, CScriptTool::CommandUndo);
		REGISTER_CMD_C(COMMAND_REDO, tool, CScriptTool::CommandRedo);
		REGISTER_CMD_CE(COMMAND_SAVE, "File\\Save", tool, CScriptTool::CommandSave, true);
		REGISTER_CMD_S(COMMAND_UPDATE_CAPTION, CommandNothing);
		REGISTER_CMD_S(COMMAND_REFRESH_UI_BAR, CommandNothing);
		REGISTER_CMD_S(COMMAND_RESTORE_UI_BAR, CommandNothing);
		REGISTER_CMD_S(COMMAND_SAVE_UI_BAR, CommandNothing);
		REGISTER_CMD_S(COMMAND_UPDATE_TOOLBAR, CommandNothing);
	}
};

class CScriptWorkspace : public CWorkspace
{
public:
	LPCSTR Name() const override { return "script"; }
	LPCSTR Title() const override { return "Script"; }
	LPCSTR Icon() const override { return "Script"; }

	bool Create() override
	{
		// The editor has no preferences of its own: snaps, the camera and the colors stay those of the Level
		CCustomPreferences *hostPrefs = Workspaces::Get(0) ? Workspaces::Get(0)->State.prefs : nullptr;
		TUI *host = UI;
		m_Tool = xr_new<CScriptTool>();
		Tools = m_Tool;
		m_Main = xr_new<CScriptMain>(); // the constructor of TUI takes UI over
		UI = host;
		m_Main->tool = m_Tool;
		EPrefs = hostPrefs;
		m_Main->RegisterCommands();
		Ide = xr_new<ScriptIde>();
		Ide->Init();
		return true;
	}

	void Destroy() override
	{
		if (Ide)
		{
			Ide->AskSaveAll();
			Ide->Shutdown();
			xr_delete(Ide);
		}
		xr_delete(m_Main);
		EPrefs = nullptr; // not ours
		xr_delete(m_Tool);
		Tools = nullptr;
	}

	void DrawMenu() override { Ide->DrawMenu(); }
	void DrawToolbar() override {}
	void DrawToolbarExtras() override { Ide->DrawToolbarExtras(); }
	void DrawPanels() override { Ide->DrawPanels(); }
	void DrawOverlays() override { Ide->DrawOverlays(); }
	bool HasViewport() const override { return false; }
	void DrawCentral(const ImVec2 &min, const ImVec2 &max) override { Ide->DrawCentral(min, max); }

	const char *const *Panels(int side) const override
	{
		static const char *left[] = {"Scripts###ScriptFiles", "Outline###ScriptOutline", nullptr};
		static const char *right[] = {"API###ScriptApi", nullptr};
		static const char *bottom[] = {"Problems###ScriptProblems", "Find in Files###ScriptSearch", "Performance###ScriptPerf", "Log", nullptr};
		return side == 0 ? left : side == 1 ? right : bottom;
	}

	TUI *Main() override { return m_Main; }

private:
	CScriptMain *m_Main = nullptr;
	CScriptTool *m_Tool = nullptr;
};
} // namespace

extern "C" __declspec(dllexport) CWorkspace *__cdecl SDKCreateWorkspace()
{
	static CScriptWorkspace workspace;
	return &workspace;
}

CWorkspace *CreateConfigWorkspace();
CWorkspace *CreateDialogWorkspace();

// Every workspace of the module by its number, nullptr past the last one
extern "C" __declspec(dllexport) CWorkspace *__cdecl SDKCreateWorkspaceEx(int index)
{
	switch (index)
	{
	case 0:
		return SDKCreateWorkspace();
	case 1:
		return CreateConfigWorkspace();
	case 2:
		return CreateDialogWorkspace();
	default:
		return nullptr;
	}
}
