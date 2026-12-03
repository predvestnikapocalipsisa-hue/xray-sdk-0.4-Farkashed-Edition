// The Particle Editor as a workspace of the SDK: the Level Editor hosts it in its window
#include "stdafx.h"
#include "../XrECore/Editor/Workspace.h"

namespace
{
class CParticleWorkspace : public CWorkspace
{
public:
	LPCSTR Name() const override { return "particle"; }
	LPCSTR Title() const override { return "Particle"; }
	LPCSTR Icon() const override { return "Wand"; }

	bool Create() override
	{
		// The manager installed empty tools, preferences and commands: the editor fills them
		TUI *host = UI;
		PTools = xr_new<CParticleTool>();
		Tools = PTools;
		m_Main = xr_new<CParticleMain>(); // makes its preferences; the constructor of TUI takes UI over
		UI = host;
		m_Main->RegisterCommands();
		EPrefs->OnCreate(); // reads particle.ini: UI->EditorName() is the name of the active workspace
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
		xr_delete(PTools);
		Tools = nullptr;
	}

	void DrawMenu() override { ::MainForm->DrawMenu(); }
	void DrawToolbar() override { ::MainForm->DrawToolbar(); }
	void DrawToolbarExtras() override
	{
		const bool current = PTools->HasCurrent(), playing = PTools->IsPlaying();
		if (Workspaces::ToolbarButton("Play", "RunInGame", playing, "Restart preview (F5)", current))
			ExecCommand(COMMAND_PLAY_CURRENT);
		if (Workspaces::ToolbarButton("Stop", "Stop", false, "Stop immediately (F6)", current))
			ExecCommand(COMMAND_STOP_CURRENT, 0);
		if (Workspaces::ToolbarButton("Finish", "Check", false, "Stop emitting and let existing particles finish (F7)", current))
			ExecCommand(COMMAND_STOP_CURRENT, 1);
		if (Workspaces::ToolbarButton("Auto play", "Refresh", PTools->m_AutoPlay, "Restart the effect when it ends"))
			PTools->m_AutoPlay = !PTools->m_AutoPlay;
		string128 status;
		xr_sprintf(status, "%s  |  %u particles", current ? (playing ? "Playing" : "Stopped") : "Select an effect or group", PTools->ParticlesCount());
		Workspaces::ToolbarStatus(status);
	}
	void DrawPanels() override { ::MainForm->DrawPanels(); }
	void DrawOverlays() override { PTools->OnDrawUI(); } // what CParticleMain::OnDrawUI adds to the host's

	const char *const *Panels(int side) const override
	{
		static const char *left[] = {"Particles###ParticleItems", nullptr};
		static const char *right[] = {"Properties###ParticleProperties", nullptr};
		static const char *bottom[] = {"Log", nullptr};
		return side == 0 ? left : side == 1 ? right : bottom;
	}

	TUI *Main() override { return m_Main; }

private:
	CParticleMain *m_Main = nullptr;
};
}

extern "C" __declspec(dllexport) CWorkspace *__cdecl SDKCreateWorkspace()
{
	static CParticleWorkspace workspace;
	return &workspace;
}
