// The Shader Editor as a workspace of the SDK: the Level Editor hosts it in its window
#include "stdafx.h"
#include "../XrECore/Editor/Workspace.h"

namespace
{
class CShaderWorkspace : public CWorkspace
{
public:
	LPCSTR Name() const override { return "shader"; }
	LPCSTR Title() const override { return "Shader"; }
	LPCSTR Icon() const override { return "Palette"; }

	bool Create() override
	{
		// The manager installed empty tools, preferences and commands: the editor fills them
		TUI *host = UI;
		STools = xr_new<CShaderTool>();
		Tools = STools;
		m_Main = xr_new<CShaderMain>(); // makes its preferences; the constructor of TUI takes UI over
		UI = host;
		m_Main->RegisterCommands();
		EPrefs->OnCreate(); // reads shader.ini: UI->EditorName() is the name of the active workspace
		if (!Tools->OnCreate())
			return false;
		EPrefs->Load();
		::MainForm = xr_new<UIMainForm>(true);
		ExecCommand(COMMAND_RESTORE_UI_BAR);
		ExecCommand(COMMAND_REFRESH_UI_BAR);
		ExecCommand(COMMAND_CLEAR);
		ExecCommand(COMMAND_CHANGE_ACTION, etaSelect);
		return true;
	}

	void Destroy() override
	{
		ExecCommand(COMMAND_SAVE_UI_BAR);
		EPrefs->OnDestroy();
		ExecCommand(COMMAND_CLEAR);
		Tools->OnDestroy();
		xr_delete(::MainForm);
		xr_delete(m_Main); // with its preferences
		EPrefs = nullptr;
		xr_delete(STools);
		Tools = nullptr;
	}

	void DrawMenu() override { ::MainForm->DrawMenu(); }
	void DrawToolbar() override { ::MainForm->DrawToolbar(); }
	void DrawPanels() override { ::MainForm->DrawPanels(); }
	void DrawOverlays() override
	{
		// What CShaderMain::OnDrawUI adds to the dialogs of the host
		for (auto &tool : STools->m_Tools)
			tool.second->OnDrawUI();
	}

	const char *const *Panels(int side) const override
	{
		static const char *left[] = {"Shaders###ShaderItems", nullptr};
		static const char *right[] = {"Properties###ShaderProperties", nullptr};
		static const char *bottom[] = {"Log", nullptr};
		return side == 0 ? left : side == 1 ? right : bottom;
	}

	TUI *Main() override { return m_Main; }

private:
	CShaderMain *m_Main = nullptr;
};
}

extern "C" __declspec(dllexport) CWorkspace *__cdecl SDKCreateWorkspace()
{
	static CShaderWorkspace workspace;
	return &workspace;
}
