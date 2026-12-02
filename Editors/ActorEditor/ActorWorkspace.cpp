// The Actor Editor as a workspace of the SDK: the Level Editor hosts it in its window
#include "stdafx.h"
#include "../XrECore/Editor/Workspace.h"

namespace
{
class CActorWorkspace : public CWorkspace
{
public:
	LPCSTR Name() const override { return "actor"; }
	LPCSTR Title() const override { return "Actor"; }
	LPCSTR Icon() const override { return "Motion"; }

	bool Create() override
	{
		// The manager installed empty tools, preferences and commands: the editor fills them
		TUI *host = UI;
		ATools = xr_new<CActorTools>();
		Tools = ATools;
		m_Main = xr_new<CActorMain>(); // makes its preferences; the constructor of TUI takes UI over
		UI = host;
		AUI = m_Main;
		m_Main->RegisterCommands();
		EPrefs->OnCreate(); // reads actor.ini: UI->EditorName() is the name of the active workspace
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
		AUI = nullptr;
		xr_delete(ATools);
		Tools = nullptr;
	}

	void DrawMenu() override { ::MainForm->DrawMenu(); }
	void DrawToolbar() override { ::MainForm->DrawToolbar(); }
	void DrawToolbarExtras() override
	{
		const bool simulate = ATools->IsPhysics();
		if (Workspaces::ToolbarButton("Simulate", "Bounds", simulate, "Drop the model with its physics shell on the floor", ATools->CurrentObject() != nullptr))
		{
			if (simulate)
				ATools->PhysicsStopSimulate();
			else
				ATools->PhysicsSimulate();
		}
	}
	void DrawPanels() override { ::MainForm->DrawPanels(); }
	void DrawOverlays() override { UIBoneForm::Update(); }

	const char *const *Panels(int side) const override
	{
		static const char *left[] = {"Model###ActorModel", nullptr};
		static const char *right[] = {"Properties###ActorProperties", nullptr};
		static const char *bottom[] = {"Timeline###ActorTimeline", "Log", nullptr};
		return side == 0 ? left : side == 1 ? right : bottom;
	}

	TUI *Main() override { return m_Main; }

private:
	CActorMain *m_Main = nullptr;
};
}

extern "C" __declspec(dllexport) CWorkspace *__cdecl SDKCreateWorkspace()
{
	static CActorWorkspace workspace;
	return &workspace;
}
