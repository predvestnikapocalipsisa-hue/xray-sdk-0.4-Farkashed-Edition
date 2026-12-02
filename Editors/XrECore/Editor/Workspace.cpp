#include "stdafx.h"
#pragma hdrstop

#include "Workspace.h"
#include "ui_main.h"
#include "UI_ToolsCustom.h"
#include "EditorPreferences.h"
#include "../XrEUI/ModernUI.h"
#include "../XrEUI/imgui_internal.h"

extern ECommandVec ECommands;

namespace Workspaces
{
namespace
{
	xr_vector<CWorkspace *> list;
	xr_vector<HMODULE> modules;
	int active = -1;
	int wanted = -1;

	// The state of the device and of the editor which belongs to the active workspace goes into it
	void Store(CWorkspace *w)
	{
		CWorkspace::SState &s = w->State;
		s.tools = Tools;
		s.prefs = EPrefs;
		s.commands.swap(ECommands);
		ECommands.clear();
		s.cameraHPB = EDevice.m_Camera.GetHPB();
		s.cameraPosition = EDevice.m_Camera.GetPosition();
		s.hasCamera = true;
	}

	// ... and comes back from it
	void Restore(CWorkspace *w)
	{
		CWorkspace::SState &s = w->State;
		Tools = s.tools;
		EPrefs = s.prefs;
		ECommands.swap(s.commands);
		s.commands.clear();
		if (s.hasCamera)
			EDevice.m_Camera.Set(s.cameraHPB, s.cameraPosition);
	}

	void DeleteCommands(ECommandVec &commands)
	{
		for (SECommand *&command : commands)
			xr_delete(command);
		commands.clear();
	}

	void Switch(int index)
	{
		if (index == active || index < 0 || index >= int(list.size()))
			return;
		CWorkspace *from = list[active], *to = list[index];
		if (to->State.failed)
			return;
		from->OnDeactivate();
		Store(from);
		Restore(to);
		const int previous = active;
		active = index;
		if (!to->State.created)
		{
			// The new editor builds its tools and commands in the empty slots
			bool ok = false;
			try
			{
				xrEditorOperationScope recovery;
				ok = to->Create();
			}
			catch (const xrEditorOperationError &error)
			{
				Msg("! Workspace [%s] can't be created: %s", to->Name(), error.details);
			}
			if (!ok)
			{
				Msg("! Workspace [%s] is not available", to->Name());
				to->State.failed = true;
				Store(to);
				Restore(from);
				active = previous;
				from->OnActivate();
				return;
			}
			to->State.created = true;
		}
		// Snaps, camera speed, fog... of this editor
		if (EPrefs)
			EPrefs->ApplyValues();
		to->OnActivate();
		UI->RedrawScene();
		ExecCommand(COMMAND_UPDATE_CAPTION);
		ExecCommand(COMMAND_UPDATE_PROPERTIES);
	}
}

void Register(CWorkspace *workspace)
{
	if (!workspace)
		return;
	list.push_back(workspace);
	if (active < 0)
	{
		// The host is already running: its state is the current one
		active = 0;
		workspace->State.created = true;
	}
}

void LoadModules()
{
	static const char *names[] = {"ActorEditor.dll", "ShaderEditor.dll", "ParticleEditor.dll"};
	for (const char *name : names)
	{
		HMODULE module = LoadLibraryA(name);
		if (!module)
		{
			Msg("! Workspace module [%s] is not found", name);
			continue;
		}
		SDKCreateWorkspaceProc create = (SDKCreateWorkspaceProc)GetProcAddress(module, "SDKCreateWorkspace");
		CWorkspace *workspace = create ? create() : nullptr;
		if (!workspace)
		{
			Msg("! [%s] is not a workspace module", name);
			FreeLibrary(module);
			continue;
		}
		modules.push_back(module);
		Register(workspace);
	}
}

int Count() { return int(list.size()); }
CWorkspace *Get(int index) { return index >= 0 && index < int(list.size()) ? list[index] : nullptr; }
int ActiveIndex() { return active; }
CWorkspace *Active() { return Get(active); }
bool HostActive() { return active <= 0; }

CWorkspace *Find(LPCSTR name)
{
	for (CWorkspace *w : list)
		if (!xr_strcmp(w->Name(), name))
			return w;
	return nullptr;
}

TUI *Delegate()
{
	return HostActive() ? nullptr : list[active]->Main();
}

void Activate(int index) { wanted = index; }

void Activate(LPCSTR name)
{
	for (int i = 0; i < int(list.size()); ++i)
		if (!xr_strcmp(list[i]->Name(), name))
			wanted = i;
}

void Update()
{
	if (wanted >= 0)
	{
		const int index = wanted;
		wanted = -1;
		Switch(index);
	}
}

void DestroyAll()
{
	// The host is destroyed by its own form; every other created workspace is destroyed while it is active
	for (int i = int(list.size()) - 1; i > 0; --i)
	{
		CWorkspace *w = list[i];
		if (!w->State.created)
			continue;
		Switch(i);
		if (active != i)
			continue;
		try
		{
			xrEditorOperationScope recovery;
			w->Destroy();
		}
		catch (const xrEditorOperationError &error)
		{
			Msg("! Workspace [%s] can't be destroyed: %s", w->Name(), error.details);
		}
		DeleteCommands(ECommands);
		w->State.created = false;
		w->State.failed = true; // never again
		Switch(0);
	}
	if (active != 0)
		Switch(0);
	// Workspaces themselves stay: they belong to their modules which live until the process ends
}

float DrawTabs(float px, float py, float height)
{
	const ImVec2 position(px, py);
	if (list.size() < 2)
		return 0.f;
	const float dpi = XrUIManager::GetUIScale();
	const ImGuiStyle &style = ImGui::GetStyle();
	ImDrawList *draw = ImGui::GetWindowDrawList();
	const float font = ImGui::GetFontSize(), icon = font * .95f, pad = 9.f * dpi, gap = 2.f * dpi;
	const float tabHeight = ImMin(height - 8.f * dpi, font + 12.f * dpi);
	const float top = floorf(position.y + (height - tabHeight) * .5f);
	const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
	float x = position.x;
	ImGui::PushID("workspace tabs");
	for (int i = 0; i < int(list.size()); ++i)
	{
		CWorkspace *w = list[i];
		const bool current = i == active;
		const float width = floorf(pad * 2.f + icon + 6.f * dpi + ImGui::CalcTextSize(w->Title()).x);
		const ImVec2 min(x, top), max(x + width, top + tabHeight);
		ImGui::SetCursorScreenPos(min);
		ImGui::PushID(i);
		if (ImGui::InvisibleButton("tab", ImVec2(width, tabHeight)) && !current && !w->State.failed)
			Activate(i);
		const bool hovered = ImGui::IsItemHovered();
		ImGui::PopID();
		ImGuiStorage *storage = ImGui::GetStateStorage();
		const float on = ModernUI::AnimateState(storage, ImGui::GetID(w->Name()), current, 14.f);
		const float over = ModernUI::AnimateState(storage, ImGui::GetID(w->Title()), hovered, 16.f);
		const float rounding = tabHeight * .5f;
		if (on > .01f || over > .01f)
			draw->AddRectFilled(min, max, ImGui::GetColorU32(ModernUI::Mix(ModernUI::Alpha(style.Colors[ImGuiCol_Text], .07f * over), ModernUI::Alpha(accent, .20f), on)), rounding);
		if (on > .01f)
			draw->AddRect(min, max, ImGui::GetColorU32(ModernUI::Alpha(accent, .55f * on)), rounding, 0, 1.f);
		const ImVec4 ink = w->State.failed ? style.Colors[ImGuiCol_TextDisabled]
			: ModernUI::Mix(ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], over), style.Colors[ImGuiCol_Text], on);
		if (const char *path = ModernUI::IconPath(w->Icon()))
			ModernUI::DrawPath(path, ImVec2(min.x + pad, floorf(top + (tabHeight - icon) * .5f)), icon,
				ImGui::GetColorU32(ModernUI::Mix(ink, accent, on)), draw);
		draw->AddText(ImVec2(min.x + pad + icon + 6.f * dpi, floorf(top + (tabHeight - font) * .5f)), ImGui::GetColorU32(ink), w->Title());
		if (hovered)
			ImGui::SetTooltip(w->State.failed ? "%s is not available, see the log" : current ? "%s" : "Switch to %s", w->Title());
		x += width + gap;
	}
	ImGui::PopID();
	return x - position.x;
}
}
