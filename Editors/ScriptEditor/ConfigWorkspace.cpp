// The Config Editor as a workspace of the SDK: no scene, the editor of the .ltx files takes the place of the viewport
#include "stdafx.h"
#include "../XrECore/Editor/Workspace.h"
#include "ConfigIde.h"

namespace
{
class CConfigTool : public CToolCustom
{
public:
	void Render() override {}
	void RenderEnvironment() override {}
	void OnFrame() override {}
	bool OnCreate() override { return true; }
	void OnDestroy() override {}
	bool IfModified() override { return CfgIde ? CfgIde->AskSaveAll() : true; }
	bool IsModified() override { return CfgIde && CfgIde->AnyModified(); }
	void Modified() override {}
	LPCSTR GetInfo() override { return ""; }
	void ZoomObject(BOOL) override {}
	bool Load(LPCSTR) override { return true; }
	bool Save(LPCSTR, bool) override { return CfgIde ? CfgIde->SaveAll() : true; }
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
	xr_string DiscordDocument() override { return CfgIde ? CfgIde->Caption() : "configs"; }

	CCommandVar CommandUndo(CCommandVar, CCommandVar)
	{
		if (CfgIde)
			CfgIde->Undo();
		return TRUE;
	}
	CCommandVar CommandRedo(CCommandVar, CCommandVar)
	{
		if (CfgIde)
			CfgIde->Redo();
		return TRUE;
	}
	CCommandVar CommandSave(CCommandVar, CCommandVar) { return CfgIde ? CfgIde->SaveActive() : FALSE; }
};

CCommandVar CommandNothing(CCommandVar, CCommandVar) { return TRUE; }

class CConfigMain : public TUI
{
	typedef TUI inherited;

public:
	CConfigTool *tool = nullptr;

	void OutUICursorPos() override {}
	void OutGridSize() override {}
	void OutInfo() override {}
	void RealUpdateScene() override {}
	char *GetCaption() override { return const_cast<char *>(CfgIde ? CfgIde->Caption() : "configs"); }
	void OutCameraPos() override {}
	void SetStatus(LPCSTR s, bool bOutLog) override
	{
		if (bOutLog && s && s[0])
			ELog.Msg(mtInformation, "%s", s);
	}
	void ResetStatus() override {}
	bool ApplyShortCut(DWORD Key, TShiftState Shift) override
	{
		if (CfgIde && CfgIde->WantsKeyboard())
			return true;
		return ApplyGlobalShortCut(Key, Shift);
	}
	bool ApplyGlobalShortCut(DWORD Key, TShiftState Shift) override
	{
		if (CfgIde && CfgIde->WantsKeyboard())
			return true;
		return inherited::ApplyGlobalShortCut(Key, Shift);
	}
	LPCSTR EditorName() override { return "config"; }
	LPCSTR EditorDesc() override { return "Config Editor"; }
	void RegisterCommands() override
	{
		inherited::RegisterCommands();
		REGISTER_CMD_C(COMMAND_UNDO, tool, CConfigTool::CommandUndo);
		REGISTER_CMD_C(COMMAND_REDO, tool, CConfigTool::CommandRedo);
		REGISTER_CMD_CE(COMMAND_SAVE, "File\\Save", tool, CConfigTool::CommandSave, true);
		REGISTER_CMD_S(COMMAND_UPDATE_CAPTION, CommandNothing);
		REGISTER_CMD_S(COMMAND_REFRESH_UI_BAR, CommandNothing);
		REGISTER_CMD_S(COMMAND_RESTORE_UI_BAR, CommandNothing);
		REGISTER_CMD_S(COMMAND_SAVE_UI_BAR, CommandNothing);
		REGISTER_CMD_S(COMMAND_UPDATE_TOOLBAR, CommandNothing);
	}
};

class CConfigWorkspace : public CWorkspace
{
public:
	LPCSTR Name() const override { return "config"; }
	LPCSTR Title() const override { return "Config"; }
	LPCSTR Icon() const override { return "Config"; }

	bool Create() override
	{
		CCustomPreferences *hostPrefs = Workspaces::Get(0) ? Workspaces::Get(0)->State.prefs : nullptr;
		TUI *host = UI;
		m_Tool = xr_new<CConfigTool>();
		Tools = m_Tool;
		m_Main = xr_new<CConfigMain>(); // the constructor of TUI takes UI over
		UI = host;
		m_Main->tool = m_Tool;
		EPrefs = hostPrefs;
		m_Main->RegisterCommands();
		CfgIde = xr_new<ConfigIde>();
		CfgIde->Init();
		return true;
	}

	void Destroy() override
	{
		if (CfgIde)
		{
			CfgIde->AskSaveAll();
			CfgIde->Shutdown();
			xr_delete(CfgIde);
		}
		xr_delete(m_Main);
		EPrefs = nullptr;
		xr_delete(m_Tool);
		Tools = nullptr;
	}

	void DrawMenu() override { CfgIde->DrawMenu(); }
	void DrawToolbar() override {}
	void DrawToolbarExtras() override { CfgIde->DrawToolbarExtras(); }
	void DrawPanels() override { CfgIde->DrawPanels(); }
	void DrawOverlays() override { CfgIde->DrawOverlays(); }
	bool HasViewport() const override { return false; }
	void DrawCentral(const ImVec2 &min, const ImVec2 &max) override { CfgIde->DrawCentral(min, max); }

	const char *const *Panels(int side) const override
	{
		static const char *left[] = {"Configs###ConfigFiles", "Sections###ConfigOutline", nullptr};
		static const char *right[] = {"Classes###ConfigApi", nullptr};
		static const char *bottom[] = {"Problems###ConfigProblems", "Find in Files###ConfigSearch", "Log", nullptr};
		return side == 0 ? left : side == 1 ? right : bottom;
	}

	TUI *Main() override { return m_Main; }

private:
	CConfigMain *m_Main = nullptr;
	CConfigTool *m_Tool = nullptr;
};
} // namespace

CWorkspace *CreateConfigWorkspace()
{
	static CConfigWorkspace workspace;
	return &workspace;
}
