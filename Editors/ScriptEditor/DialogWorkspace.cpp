// The Dialog Editor as a workspace of the SDK: no scene, the canvas of the phrases takes the place of the viewport
#include "stdafx.h"
#include "../XrECore/Editor/Workspace.h"
#include "DialogIde.h"

namespace
{
class CDialogTool : public CToolCustom
{
public:
	void Render() override {}
	void RenderEnvironment() override {}
	void OnFrame() override {}
	bool OnCreate() override { return true; }
	void OnDestroy() override {}
	bool IfModified() override { return DlgIde ? DlgIde->AskSaveAll() : true; }
	bool IsModified() override { return DlgIde && DlgIde->AnyModified(); }
	void Modified() override {}
	LPCSTR GetInfo() override { return ""; }
	void ZoomObject(BOOL) override {}
	bool Load(LPCSTR) override { return true; }
	bool Save(LPCSTR, bool) override { return DlgIde ? DlgIde->SaveAll() : true; }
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
	xr_string DiscordDocument() override { return DlgIde ? DlgIde->Caption() : "dialogs"; }

	CCommandVar CommandUndo(CCommandVar, CCommandVar)
	{
		if (DlgIde)
			DlgIde->Undo();
		return TRUE;
	}
	CCommandVar CommandRedo(CCommandVar, CCommandVar)
	{
		if (DlgIde)
			DlgIde->Redo();
		return TRUE;
	}
	CCommandVar CommandSave(CCommandVar, CCommandVar) { return DlgIde ? DlgIde->SaveActive() : FALSE; }
};

CCommandVar CommandNothing(CCommandVar, CCommandVar) { return TRUE; }

class CDialogMain : public TUI
{
	typedef TUI inherited;

public:
	CDialogTool *tool = nullptr;

	void OutUICursorPos() override {}
	void OutGridSize() override {}
	void OutInfo() override {}
	void RealUpdateScene() override {}
	char *GetCaption() override { return const_cast<char *>(DlgIde ? DlgIde->Caption() : "dialogs"); }
	void OutCameraPos() override {}
	void SetStatus(LPCSTR s, bool bOutLog) override
	{
		if (bOutLog && s && s[0])
			ELog.Msg(mtInformation, "%s", s);
	}
	void ResetStatus() override {}
	bool ApplyShortCut(DWORD Key, TShiftState Shift) override
	{
		if (DlgIde && DlgIde->WantsKeyboard())
			return true;
		return ApplyGlobalShortCut(Key, Shift);
	}
	bool ApplyGlobalShortCut(DWORD Key, TShiftState Shift) override
	{
		if (DlgIde && DlgIde->WantsKeyboard())
			return true;
		return inherited::ApplyGlobalShortCut(Key, Shift);
	}
	LPCSTR EditorName() override { return "dialog"; }
	LPCSTR EditorDesc() override { return "Dialog Editor"; }
	void RegisterCommands() override
	{
		inherited::RegisterCommands();
		REGISTER_CMD_C(COMMAND_UNDO, tool, CDialogTool::CommandUndo);
		REGISTER_CMD_C(COMMAND_REDO, tool, CDialogTool::CommandRedo);
		REGISTER_CMD_CE(COMMAND_SAVE, "File\\Save", tool, CDialogTool::CommandSave, true);
		REGISTER_CMD_S(COMMAND_UPDATE_CAPTION, CommandNothing);
		REGISTER_CMD_S(COMMAND_REFRESH_UI_BAR, CommandNothing);
		REGISTER_CMD_S(COMMAND_RESTORE_UI_BAR, CommandNothing);
		REGISTER_CMD_S(COMMAND_SAVE_UI_BAR, CommandNothing);
		REGISTER_CMD_S(COMMAND_UPDATE_TOOLBAR, CommandNothing);
	}
};

class CDialogWorkspace : public CWorkspace
{
public:
	LPCSTR Name() const override { return "dialog"; }
	LPCSTR Title() const override { return "Dialog"; }
	LPCSTR Icon() const override { return "Chat"; }

	bool Create() override
	{
		CCustomPreferences *hostPrefs = Workspaces::Get(0) ? Workspaces::Get(0)->State.prefs : nullptr;
		TUI *host = UI;
		m_Tool = xr_new<CDialogTool>();
		Tools = m_Tool;
		m_Main = xr_new<CDialogMain>(); // the constructor of TUI takes UI over
		UI = host;
		m_Main->tool = m_Tool;
		EPrefs = hostPrefs;
		m_Main->RegisterCommands();
		DlgIde = xr_new<DialogIde>();
		DlgIde->Init();
		return true;
	}

	void Destroy() override
	{
		if (DlgIde)
		{
			DlgIde->AskSaveAll();
			DlgIde->Shutdown();
			xr_delete(DlgIde);
		}
		xr_delete(m_Main);
		EPrefs = nullptr;
		xr_delete(m_Tool);
		Tools = nullptr;
	}

	void DrawMenu() override { DlgIde->DrawMenu(); }
	void DrawToolbar() override {}
	void DrawToolbarExtras() override { DlgIde->DrawToolbarExtras(); }
	void DrawPanels() override { DlgIde->DrawPanels(); }
	void DrawOverlays() override { DlgIde->DrawOverlays(); }
	bool HasViewport() const override { return false; }
	void DrawCentral(const ImVec2 &min, const ImVec2 &max) override { DlgIde->DrawCentral(min, max); }

	const char *const *Panels(int side) const override
	{
		static const char *left[] = {"Dialogs###DialogList", nullptr};
		static const char *right[] = {"Inspector###DialogInspector", nullptr};
		static const char *bottom[] = {"Preview###DialogPreview", "Problems###DialogProblems", "Log", nullptr};
		return side == 0 ? left : side == 1 ? right : bottom;
	}

	TUI *Main() override { return m_Main; }

private:
	CDialogMain *m_Main = nullptr;
	CDialogTool *m_Tool = nullptr;
};
} // namespace

CWorkspace *CreateDialogWorkspace()
{
	static CDialogWorkspace workspace;
	return &workspace;
}
