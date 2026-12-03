#include "stdafx.h"
#include "DialogIde.h"
#include "ScriptIde.h"
#include "../XrECore/Editor/Workspace.h"
#include "../XrEUI/ModernUI.h"
#include "../XrEUI/imgui_internal.h"
#include <shobjidl.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <deque>
#include <functional>
#include <sstream>

DialogIde *DlgIde = nullptr;

using ScriptProject::Narrow;
using ScriptProject::Widen;

namespace
{
// ================================================================ helpers

std::string Lower(std::string s)
{
	for (char &c : s)
		c = char(std::tolower((unsigned char)c));
	return s;
}

int Score(const std::string &name, const std::string &typed)
{
	if (typed.empty())
		return 1;
	const std::string n = Lower(name), t = Lower(typed);
	if (n.compare(0, t.size(), t) == 0)
		return 400;
	const size_t at = n.find(t);
	if (at != std::string::npos)
		return (n[at - 1] == '_' || n[at - 1] == '.') ? 250 : 150;
	size_t k = 0;
	for (char c : n)
		if (k < t.size() && c == t[k])
			++k;
	return k == t.size() && t.size() >= 3 ? 20 : 0;
}

bool IsIdent(const std::string &s, bool dots = false)
{
	if (s.empty() || std::isdigit((unsigned char)s[0]))
		return false;
	for (char c : s)
		if (!(std::isalnum((unsigned char)c) || c == '_' || (dots && c == '.')))
			return false;
	return true;
}

// The texts of the game keep their newlines as \n: the editor shows real ones
std::string ToDisplay(const std::string &s)
{
	std::string out;
	out.reserve(s.size());
	for (size_t i = 0; i < s.size(); ++i)
	{
		if (s[i] == '\\' && i + 1 < s.size() && s[i + 1] == 'n')
		{
			out += '\n';
			++i;
		}
		else if (s[i] != '\r')
			out += s[i];
	}
	return out;
}

std::string FromDisplay(const std::string &s)
{
	std::string out;
	out.reserve(s.size());
	for (char c : s)
		if (c == '\n')
			out += "\\n";
		else if (c != '\r')
			out += c;
	return out;
}

std::string OneLine(const std::string &s, size_t most)
{
	std::string out = ToDisplay(s);
	for (char &c : out)
		if (c == '\n' || c == '\t')
			c = ' ';
	if (out.size() > most)
	{
		size_t cut = most;
		while (cut > 0 && (out[cut] & 0xC0) == 0x80)
			--cut;
		out = out.substr(0, cut) + "...";
	}
	return out;
}

const ImU32 kActorColor = IM_COL32(96, 165, 250, 255);
const ImU32 kNpcColor = IM_COL32(245, 178, 80, 255);
const ImU32 kBothColor = IM_COL32(190, 130, 250, 255);
const ImU32 kLostColor = IM_COL32(130, 134, 144, 255);
const ImU32 kDimColor = IM_COL32(140, 144, 154, 255);
const ImU32 kTextColor = IM_COL32(222, 224, 230, 255);
const ImU32 kOkColor = IM_COL32(110, 200, 130, 255);
const ImU32 kWarnColor = IM_COL32(230, 190, 70, 255);
const ImU32 kErrorColor = IM_COL32(240, 100, 100, 255);
const ImU32 kFuncColor = IM_COL32(120, 210, 170, 255);
const ImU32 kInfoColor = IM_COL32(150, 180, 255, 255);

ImVec4 Color(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

ImU32 WithAlpha(ImU32 c, float a)
{
	ImVec4 v = Color(c);
	v.w *= a;
	return ImGui::ColorConvertFloat4ToU32(v);
}

ImU32 Accent(float alpha = 1.f)
{
	ImVec4 c = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
	c.w *= alpha;
	return ImGui::ColorConvertFloat4ToU32(c);
}

const ImU32 kPhraseColor = IM_COL32(120, 150, 200, 255);

// Who says a phrase is not drawn: the same dialog may be an <actor_dialog> (the player begins) and a <start_dialog>
// (the character begins). Only the phrases no way leads to are told apart.
ImU32 PhraseColor(Dlg::ESpeaker s) { return s == Dlg::kUnreached ? kLostColor : kPhraseColor; }

ImU32 SpeakerColor(Dlg::ESpeaker s)
{
	switch (s)
	{
	case Dlg::kActor:
		return kActorColor;
	case Dlg::kNpc:
		return kNpcColor;
	case Dlg::kBoth:
		return kBothColor;
	default:
		return kLostColor;
	}
}

const char *SpeakerName(Dlg::ESpeaker s)
{
	switch (s)
	{
	case Dlg::kActor:
		return "ACTOR";
	case Dlg::kNpc:
		return "NPC";
	case Dlg::kBoth:
		return "ACTOR / NPC";
	default:
		return "UNREACHED";
	}
}

std::wstring ModuleFolder()
{
	wchar_t path[MAX_PATH] = {};
	HMODULE runtime = GetModuleHandleW(L"SDKRuntime.dll");
	GetModuleFileNameW(runtime ? runtime : GetModuleHandleW(nullptr), path, MAX_PATH);
	std::wstring p = path;
	return p.substr(0, p.find_last_of(L"\\/") + 1);
}

std::wstring PickFolder(const std::wstring &start)
{
	std::wstring result;
	const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	IFileOpenDialog *dialog = nullptr;
	if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
	{
		DWORD options = 0;
		dialog->GetOptions(&options);
		dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
		dialog->SetTitle(L"The folder of the configs (gamedata\\configs)");
		IShellItem *folder = nullptr;
		if (!start.empty() && SUCCEEDED(SHCreateItemFromParsingName(start.c_str(), nullptr, IID_PPV_ARGS(&folder))))
		{
			dialog->SetFolder(folder);
			folder->Release();
		}
		if (SUCCEEDED(dialog->Show(EDevice.m_hWnd)))
		{
			IShellItem *item = nullptr;
			if (SUCCEEDED(dialog->GetResult(&item)))
			{
				PWSTR path = nullptr;
				if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
				{
					result = path;
					CoTaskMemFree(path);
				}
				item->Release();
			}
		}
		dialog->Release();
	}
	if (SUCCEEDED(init))
		CoUninitialize();
	return result;
}

bool IconButton(const char *id, const char *icon, const char *tip, bool enabled = true, bool on = false, ImU32 tint = 0)
{
	const float size = ImGui::GetFrameHeight();
	ImGui::PushID(id);
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	const bool clicked = ImGui::InvisibleButton("##b", ImVec2(size, size)) && enabled;
	const bool hovered = ImGui::IsItemHovered();
	ImDrawList *draw = ImGui::GetWindowDrawList();
	if (on || (hovered && enabled))
		draw->AddRectFilled(pos, ImVec2(pos.x + size, pos.y + size), on ? Accent(0.28f) : ImGui::GetColorU32(ImGuiCol_ButtonHovered), 5.f);
	const ImU32 ink = !enabled ? ImGui::GetColorU32(ImGuiCol_TextDisabled) : tint ? tint : on ? Accent() : ImGui::GetColorU32(ImGuiCol_Text);
	const float icon_size = size * 0.62f;
	ModernUI::DrawPath(ModernUI::IconPath(icon), ImVec2(pos.x + (size - icon_size) * 0.5f, pos.y + (size - icon_size) * 0.5f), icon_size, ink, draw);
	if (hovered && tip)
		ImGui::SetTooltip("%s", tip);
	ImGui::PopID();
	return clicked;
}

// A wide button with an icon, for the main actions of a panel
bool ActionButton(const char *label, const char *icon, float width = 0.f, bool primary = false)
{
	const ImGuiStyle &style = ImGui::GetStyle();
	const float h = ImGui::GetFrameHeight();
	const ImVec2 text = ImGui::CalcTextSize(label, nullptr, true);
	const float w = width > 0.f ? width : text.x + h + style.FramePadding.x * 3.f;
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	const bool clicked = ImGui::InvisibleButton(label, ImVec2(w, h));
	const bool hovered = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
	ImDrawList *draw = ImGui::GetWindowDrawList();
	const ImU32 bg = primary ? Accent(held ? .55f : hovered ? .75f : .6f) : ImGui::GetColorU32(held ? ImGuiCol_ButtonActive : hovered ? ImGuiCol_ButtonHovered : ImGuiCol_Button);
	draw->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), bg, 6.f);
	const float s = h * .58f;
	ModernUI::DrawPath(ModernUI::IconPath(icon), ImVec2(pos.x + style.FramePadding.x, pos.y + (h - s) * .5f), s, ImGui::GetColorU32(ImGuiCol_Text), draw);
	draw->AddText(ImVec2(pos.x + style.FramePadding.x * 2.f + s, pos.y + (h - text.y) * .5f), ImGui::GetColorU32(ImGuiCol_Text), label,
		ImGui::FindRenderedTextEnd(label));
	return clicked;
}

void IconText(const char *icon, const char *text, ImU32 color)
{
	const float size = ImGui::GetFontSize();
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	ModernUI::DrawPath(ModernUI::IconPath(icon), ImVec2(pos.x, pos.y + 1), size - 2, color);
	ImGui::Dummy(ImVec2(size + 2, size));
	ImGui::SameLine(0, 4);
	ImGui::PushStyleColor(ImGuiCol_Text, Color(color));
	ImGui::TextUnformatted(text);
	ImGui::PopStyleColor();
}

void Hint(const char *text)
{
	ImGui::PushStyleColor(ImGuiCol_Text, Color(kDimColor));
	ImGui::PushTextWrapPos(0.f);
	ImGui::TextUnformatted(text);
	ImGui::PopTextWrapPos();
	ImGui::PopStyleColor();
}

void SectionCaption(const char *text)
{
	ImGui::Dummy(ImVec2(0, 2));
	ImGui::PushFont(ModernUI::BoldFont());
	ImGui::PushStyleColor(ImGuiCol_Text, Color(kDimColor));
	ImGui::TextUnformatted(text);
	ImGui::PopStyleColor();
	ImGui::PopFont();
}

// ---- std::string in the fields of ImGui
int ResizeString(ImGuiInputTextCallbackData *data)
{
	if (data->EventFlag == ImGuiInputTextFlags_CallbackResize)
	{
		std::string *s = (std::string *)data->UserData;
		s->resize(data->BufTextLen);
		data->Buf = (char *)s->c_str();
	}
	return 0;
}

bool InputString(const char *label, std::string &s, const char *hint = nullptr, ImGuiInputTextFlags flags = 0)
{
	flags |= ImGuiInputTextFlags_CallbackResize;
	if (hint)
		return ImGui::InputTextWithHint(label, hint, (char *)s.c_str(), s.capacity() + 1, flags, ResizeString, &s);
	return ImGui::InputText(label, (char *)s.c_str(), s.capacity() + 1, flags, ResizeString, &s);
}

bool InputMultiline(const char *label, std::string &s, const ImVec2 &size, ImGuiInputTextFlags flags = 0)
{
	flags |= ImGuiInputTextFlags_CallbackResize;
	return ImGui::InputTextMultiline(label, (char *)s.c_str(), s.capacity() + 1, size, flags, ResizeString, &s);
}

std::vector<std::string> *SlotItems(Dlg::Phrase &p, int slot)
{
	switch (slot)
	{
	case 0:
		return &p.preconditions;
	case 1:
		return &p.hasInfo;
	case 2:
		return &p.dontHasInfo;
	case 3:
		return &p.actions;
	case 4:
		return &p.giveInfo;
	case 5:
		return &p.disableInfo;
	default:
		return nullptr;
	}
}

bool IsFunctionSlot(int slot) { return slot == 0 || slot == 3 || slot == 6 || slot == 7; }

const char *SlotHelp(int slot)
{
	switch (slot)
	{
	case 0:
		return "A condition: function(first_speaker, second_speaker, dialog_id, phrase_id). The phrase is shown only when it returns true.";
	case 3:
		return "An action: function(first_speaker, second_speaker, dialog_id, phrase_id). It runs when the phrase is said.";
	case 6:
		return "The text from a script: function(first_speaker, second_speaker, dialog_id, phrase_id) returns the id of a string.";
	case 7:
		return "The init function: function(dialog). It can add phrases to the dialog when it starts.";
	default:
		return "An info portion: a flag of the game the actor has or has not.";
	}
}

bool g_PickNew = false; // the picker makes a new function instead of picking one

// The points of a link between two cards: from the right side of one to the left side of the other
void LinkCurve(const ImVec2 &a, const ImVec2 &b, float zoom, ImVec2 &c1, ImVec2 &c2)
{
	const float dx = b.x - a.x;
	const float bend = dx > 40.f * zoom ? ImMax(40.f * zoom, dx * .45f) : 90.f * zoom + ImFabs(b.y - a.y) * .15f;
	c1 = ImVec2(a.x + bend, a.y);
	c2 = ImVec2(b.x - bend, b.y);
}

ImVec2 Bezier(const ImVec2 &a, const ImVec2 &c1, const ImVec2 &c2, const ImVec2 &b, float t)
{
	const float u = 1.f - t;
	const float w0 = u * u * u, w1 = 3 * u * u * t, w2 = 3 * u * t * t, w3 = t * t * t;
	return ImVec2(a.x * w0 + c1.x * w1 + c2.x * w2 + b.x * w3, a.y * w0 + c1.y * w1 + c2.y * w2 + b.y * w3);
}

float DistanceToCurve(const ImVec2 &p, const ImVec2 &a, const ImVec2 &c1, const ImVec2 &c2, const ImVec2 &b)
{
	float best = FLT_MAX;
	ImVec2 prev = a;
	for (int i = 1; i <= 24; ++i)
	{
		const ImVec2 cur = Bezier(a, c1, c2, b, i / 24.f);
		const ImVec2 d = ImVec2(cur.x - prev.x, cur.y - prev.y);
		const float len = d.x * d.x + d.y * d.y;
		float t = len > 0 ? ((p.x - prev.x) * d.x + (p.y - prev.y) * d.y) / len : 0.f;
		t = ImClamp(t, 0.f, 1.f);
		const ImVec2 q(prev.x + d.x * t, prev.y + d.y * t);
		best = ImMin(best, (p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y));
		prev = cur;
	}
	return sqrtf(best);
}

const float kCardWidth = 264.f;
const float kColumnGap = 96.f;
const float kRowGap = 26.f;
} // namespace

// ================================================================ life

DialogIde::DialogIde() {}

DialogIde::~DialogIde() {}

void DialogIde::Init()
{
	LoadSettings();
	if (m_Root.empty() || !ScriptProject::Exists(m_Root))
		m_Root = DefaultRoot();
	Reload();
}

void DialogIde::Shutdown() { SaveSettings(); }

std::wstring DialogIde::DefaultRoot() const
{
	string_path path = {};
	if (FS.path_exist("$game_config$"))
		FS.update_path(path, "$game_config$", "");
	else if (FS.path_exist("$game_data$"))
		FS.update_path(path, "$game_data$", "configs\\");
	if (!path[0])
		return std::wstring();
	wchar_t wide[MAX_PATH] = {};
	MultiByteToWideChar(CP_ACP, 0, path, -1, wide, MAX_PATH);
	std::wstring root = wide;
	if (!ScriptProject::Exists(root) && FS.path_exist("$game_data$"))
	{
		FS.update_path(path, "$game_data$", "config\\");
		MultiByteToWideChar(CP_ACP, 0, path, -1, wide, MAX_PATH);
		root = wide;
	}
	return ScriptProject::Exists(root) ? root : std::wstring();
}

std::wstring DialogIde::SettingsFolder() const
{
	const std::wstring folder = ModuleFolder() + L"settings\\";
	CreateDirectoryW(folder.c_str(), nullptr);
	return folder;
}

void DialogIde::LoadSettings()
{
	std::string text;
	if (!ScriptProject::ReadBytes(SettingsFolder() + L"dialog_editor.ltx", text))
		return;
	std::istringstream in(text);
	std::string line;
	while (std::getline(in, line))
	{
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		const size_t eq = line.find('=');
		if (eq == std::string::npos)
			continue;
		const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
		if (key == "root")
			m_Root = Widen(value);
		else if (key == "language")
			m_Language = value;
		else if (key == "open")
			m_SavedOpen.push_back(value);
		else if (key == "starter")
		{
			// dialog|npc or dialog|actor
			const size_t bar = value.find('|');
			if (bar != std::string::npos)
				m_Starters[value.substr(0, bar)] = value.substr(bar + 1) == "npc";
		}
		else if (key == "pos")
		{
			// dialog|phrase|x|y
			std::vector<std::string> parts;
			size_t start = 0;
			for (size_t i = 0; i <= value.size(); ++i)
				if (i == value.size() || value[i] == '|')
				{
					parts.push_back(value.substr(start, i - start));
					start = i + 1;
				}
			if (parts.size() == 4)
				m_SavedPos[parts[0]][parts[1]] = ImVec2(float(atof(parts[2].c_str())), float(atof(parts[3].c_str())));
		}
	}
}

void DialogIde::SaveSettings()
{
	// what the views know now is newer than what was read
	for (auto &v : m_Views)
		if (v.second.placed && v.first && !v.first->deleted)
			m_SavedPos[v.first->id] = v.second.pos;
	std::string text = "[dialog_editor]\r\n";
	text += "root=" + Narrow(m_Root) + "\r\n";
	if (!m_Language.empty())
		text += "language=" + m_Language + "\r\n";
	if (m_Project)
	{
		m_SavedOpen.clear();
		for (Dlg::Dialog *d : m_Open)
			m_SavedOpen.push_back(d->id);
	}
	for (const std::string &id : m_SavedOpen)
		text += "open=" + id + "\r\n";
	for (const auto &st : m_Starters)
		text += "starter=" + st.first + (st.second ? "|npc" : "|actor") + "\r\n";
	char number[64];
	for (const auto &d : m_SavedPos)
		for (const auto &p : d.second)
		{
			sprintf_s(number, "%.0f|%.0f", p.second.x, p.second.y);
			text += "pos=" + d.first + "|" + p.first + "|" + number + "\r\n";
		}
	ScriptProject::Encoding encoding;
	encoding.utf8 = true;
	ScriptProject::WriteText(SettingsFolder() + L"dialog_editor.ltx", text, encoding);
}

// ================================================================ the project

void DialogIde::Reload()
{
	if (m_Root.empty())
		return;
	if (m_Project)
		SaveSettings();
	m_Loader.Start(m_Root, m_Language);
	std::wstring root = m_Root;
	while (!root.empty() && (root.back() == L'\\' || root.back() == L'/'))
		root.pop_back();
	const std::wstring scripts = ScriptProject::Folder(root) + L"\\scripts";
	if (ScriptProject::Exists(scripts))
		m_ScriptIndexer.Start(scripts);
}

void DialogIde::TakeProject()
{
	if (std::shared_ptr<ScriptProject::Index> index = m_ScriptIndexer.Take())
	{
		m_Scripts = index;
		m_FileLines.clear();
		Changed();
	}
	std::unique_ptr<Dlg::Project> project = m_Loader.Take();
	if (!project)
		return;
	m_Open.clear();
	m_Views.clear();
	m_UndoStack.clear();
	m_RedoStack.clear();
	m_Sel.clear();
	m_SelFrom.clear();
	m_SelTo.clear();
	m_PreviewDialog = nullptr;
	m_Problems.clear();
	m_Project = std::move(project);
	m_Language = m_Project->language;
	for (const auto &d : m_Project->dialogs)
	{
		auto st = m_Starters.find(d->id);
		if (st != m_Starters.end())
			d->npcFirst = st->second;
	}
	for (const std::string &w : m_Project->warnings)
		ELog.Msg(mtError, "Dialog Editor: %s", w.c_str());
	for (const std::string &id : m_SavedOpen)
		if (Dlg::Dialog *d = m_Project->FindDialog(id))
			OpenDialog(d);
	ELog.Msg(mtInformation, "Dialog Editor: %d dialogs in %d files, %d texts (%s)", int(m_Project->dialogs.size()), int(m_Project->files.size()),
		int(m_Project->strings.size()), m_Project->language.c_str());
	Changed();
}

Dlg::Dialog *DialogIde::Active() { return m_ActiveTab >= 0 && m_ActiveTab < int(m_Open.size()) ? m_Open[m_ActiveTab] : nullptr; }

void DialogIde::OpenDialog(Dlg::Dialog *dialog, const std::string &phrase)
{
	if (!dialog)
		return;
	int index = -1;
	for (size_t i = 0; i < m_Open.size(); ++i)
		if (m_Open[i] == dialog)
			index = int(i);
	if (index < 0)
	{
		m_Open.push_back(dialog);
		index = int(m_Open.size()) - 1;
		View &v = m_Views[dialog];
		auto saved = m_SavedPos.find(dialog->id);
		if (!v.placed && saved != m_SavedPos.end())
		{
			v.pos = saved->second;
			v.placed = true;
		}
	}
	if (m_ActiveTab != index)
	{
		m_Sel.clear();
		m_SelFrom.clear();
		m_SelTo.clear();
	}
	m_ActiveTab = index;
	m_SelectTab = index;
	if (!phrase.empty() && dialog->Find(phrase))
	{
		m_Sel.clear();
		m_Sel.insert(phrase);
		CenterOn(dialog, phrase);
	}
}

void DialogIde::CloseDialog(int index)
{
	if (index < 0 || index >= int(m_Open.size()))
		return;
	m_Open.erase(m_Open.begin() + index);
	if (m_ActiveTab >= int(m_Open.size()))
		m_ActiveTab = int(m_Open.size()) - 1;
	else if (index < m_ActiveTab)
		--m_ActiveTab;
	m_SelectTab = m_ActiveTab;
	m_Sel.clear();
	m_SelFrom.clear();
	m_SelTo.clear();
}

void DialogIde::Changed() { ++m_Version; }

bool DialogIde::AnyModified() const { return m_Project && m_Project->AnyModified(); }

bool DialogIde::AskSaveAll()
{
	if (!AnyModified())
		return true;
	const int answer = ELog.DlgMsg(mtConfirmation, mbYes | mbNo | mbCancel, "The dialogs have been modified.\nDo you want to save your changes?");
	if (answer == mrCancel)
		return false;
	if (answer == mrYes)
		return SaveAll();
	return true;
}

bool DialogIde::SaveAll()
{
	if (!m_Project)
		return true;
	std::string error;
	const bool ok = m_Project->Save(error);
	if (!ok)
		ELog.DlgMsg(mtError, mbOK, "The dialogs are not saved:\n%s", error.c_str());
	else
		ELog.Msg(mtInformation, "Dialog Editor: saved");
	// a dialog removed from its file is gone: nothing can bring it back
	const auto alive = [&](Dlg::Dialog *d) {
		for (const auto &x : m_Project->dialogs)
			if (x.get() == d)
				return true;
		return false;
	};
	const auto stale = [&](const Snapshot &s) { return !alive(s.target); };
	m_UndoStack.erase(std::remove_if(m_UndoStack.begin(), m_UndoStack.end(), stale), m_UndoStack.end());
	m_RedoStack.erase(std::remove_if(m_RedoStack.begin(), m_RedoStack.end(), stale), m_RedoStack.end());
	for (auto it = m_Views.begin(); it != m_Views.end();)
		it = alive(it->first) ? std::next(it) : m_Views.erase(it);
	if (m_PreviewDialog && !alive(m_PreviewDialog))
		m_PreviewDialog = nullptr;
	SaveSettings();
	Changed();
	return ok;
}

bool DialogIde::WantsKeyboard() const { return ImGui::GetIO().WantTextInput || m_CanvasFocused; }

const char *DialogIde::Caption() const
{
	static std::string caption;
	caption = m_ActiveTab >= 0 && m_ActiveTab < int(m_Open.size()) ? m_Open[m_ActiveTab]->id : std::string("dialogs");
	return caption.c_str();
}

// ================================================================ changes

DialogIde::Snapshot DialogIde::Take(Dlg::Dialog *dialog, const char *label)
{
	Snapshot s;
	s.target = dialog;
	s.copy = *dialog;
	s.label = label ? label : "";
	for (const Dlg::Phrase &p : dialog->phrases)
		if (!p.text.empty())
			s.strings[p.text] = m_Project->GetString(p.text);
	auto v = m_Views.find(dialog);
	if (v != m_Views.end())
		s.pos = v->second.pos;
	return s;
}

void DialogIde::Capture(Dlg::Dialog *dialog, const char *label)
{
	if (!dialog || !m_Project)
		return;
	m_UndoStack.push_back(Take(dialog, label));
	if (m_UndoStack.size() > 300)
		m_UndoStack.erase(m_UndoStack.begin());
	m_RedoStack.clear();
}

void DialogIde::Restore(const Snapshot &s)
{
	Dlg::Dialog &d = *s.target;
	// where the dialog is in its file stays as it is now: that is what the next saving needs
	const int file = d.file;
	const size_t start = d.start, end = d.end;
	const int line = d.line;
	const bool added = d.added;
	d = s.copy;
	d.file = file;
	d.start = start;
	d.end = end;
	d.line = line;
	d.added = added;
	if (!added)
		d.modified = true;
	for (const auto &str : s.strings)
		m_Project->RestoreString(str.first, str.second, d.file);
	// the new texts nobody uses any more
	std::set<std::string> used;
	for (const auto &x : m_Project->dialogs)
		if (!x->deleted)
			for (const Dlg::Phrase &p : x->phrases)
				used.insert(p.text);
	for (auto it = m_Project->strings.begin(); it != m_Project->strings.end();)
		it = (it->second.added && !used.count(it->first)) ? m_Project->strings.erase(it) : std::next(it);
	View &v = m_Views[s.target];
	v.pos = s.pos;
	v.placed = !s.pos.empty();
	for (auto it = m_Sel.begin(); it != m_Sel.end();)
		it = d.Find(*it) ? std::next(it) : m_Sel.erase(it);
	m_SelFrom.clear();
	m_SelTo.clear();
	m_EditFor = nullptr;
	if (d.deleted)
	{
		for (size_t i = 0; i < m_Open.size(); ++i)
			if (m_Open[i] == s.target)
			{
				CloseDialog(int(i));
				break;
			}
	}
	else
		OpenDialog(s.target);
	Changed();
}

void DialogIde::Undo()
{
	if (m_UndoStack.empty())
		return;
	Snapshot s = m_UndoStack.back();
	m_UndoStack.pop_back();
	m_RedoStack.push_back(Take(s.target, s.label.c_str()));
	Restore(s);
}

void DialogIde::Redo()
{
	if (m_RedoStack.empty())
		return;
	Snapshot s = m_RedoStack.back();
	m_RedoStack.pop_back();
	m_UndoStack.push_back(Take(s.target, s.label.c_str()));
	Restore(s);
}

void DialogIde::Touch(Dlg::Dialog *dialog)
{
	if (!dialog->added)
		dialog->modified = true;
	Changed();
}

Dlg::Phrase *DialogIde::AddPhrase(Dlg::Dialog *dialog, const ImVec2 &at, const std::string &from)
{
	Dlg::Phrase p;
	p.id = dialog->NewPhraseId();
	const std::string id = p.id;
	dialog->phrases.push_back(p);
	if (!from.empty())
		if (Dlg::Phrase *source = dialog->Find(from))
			source->next.push_back(id);
	View &v = m_Views[dialog];
	v.pos[id] = at;
	v.placed = true;
	Touch(dialog);
	return dialog->Find(id);
}

void DialogIde::DeletePhrases(Dlg::Dialog *dialog, const std::set<std::string> &ids)
{
	if (ids.empty())
		return;
	dialog->phrases.erase(std::remove_if(dialog->phrases.begin(), dialog->phrases.end(), [&](const Dlg::Phrase &p) { return ids.count(p.id) > 0; }),
		dialog->phrases.end());
	for (Dlg::Phrase &p : dialog->phrases)
		p.next.erase(std::remove_if(p.next.begin(), p.next.end(), [&](const std::string &n) { return ids.count(n) > 0; }), p.next.end());
	View &v = m_Views[dialog];
	for (const std::string &id : ids)
		v.pos.erase(id);
	for (const std::string &id : ids)
		m_Sel.erase(id);
	Touch(dialog);
}

void DialogIde::Link(Dlg::Dialog *dialog, const std::string &from, const std::string &to)
{
	Dlg::Phrase *p = dialog->Find(from);
	if (!p || from == to || std::find(p->next.begin(), p->next.end(), to) != p->next.end())
		return;
	p->next.push_back(to);
	Touch(dialog);
}

void DialogIde::Unlink(Dlg::Dialog *dialog, const std::string &from, const std::string &to)
{
	if (Dlg::Phrase *p = dialog->Find(from))
	{
		p->next.erase(std::remove(p->next.begin(), p->next.end(), to), p->next.end());
		Touch(dialog);
	}
}

void DialogIde::DuplicatePhrases(Dlg::Dialog *dialog)
{
	if (m_Sel.empty())
		return;
	Capture(dialog, "Duplicate");
	std::map<std::string, std::string> ids;
	std::vector<Dlg::Phrase> copies;
	for (const Dlg::Phrase &p : dialog->phrases)
		if (m_Sel.count(p.id))
		{
			Dlg::Phrase c = p;
			c.id = dialog->NewPhraseId();
			// a new id must not repeat the ones made in this loop
			while (ids.count(c.id) || std::any_of(copies.begin(), copies.end(), [&](const Dlg::Phrase &x) { return x.id == c.id; }))
				c.id = std::to_string(atoi(c.id.c_str()) + 1);
			ids[p.id] = c.id;
			copies.push_back(c);
		}
	View &v = m_Views[dialog];
	for (Dlg::Phrase &c : copies)
	{
		for (std::string &n : c.next)
			if (ids.count(n))
				n = ids[n];
		// its own text, so the copy can be changed alone
		if (!c.text.empty())
		{
			const std::string text = m_Project->PhraseText(c);
			const std::string id = m_Project->UniqueStringId(dialog->id + "_" + c.id);
			m_Project->SetText(id, text, dialog->file);
			c.text = id;
		}
	}
	m_Sel.clear();
	for (const auto &pair : ids)
	{
		const ImVec2 at = v.pos.count(pair.first) ? v.pos[pair.first] : ImVec2(0, 0);
		v.pos[pair.second] = ImVec2(at.x + 36.f, at.y + 36.f);
		m_Sel.insert(pair.second);
	}
	for (Dlg::Phrase &c : copies)
		dialog->phrases.push_back(c);
	Touch(dialog);
}

Dlg::Dialog *DialogIde::NewDialog(const std::string &id, int file, bool withAnswer)
{
	std::unique_ptr<Dlg::Dialog> d(new Dlg::Dialog());
	d->id = id;
	d->file = file;
	d->added = true;
	d->deleted = true; // the undo brings it back to this
	Dlg::Dialog *dialog = d.get();
	m_Project->dialogs.push_back(std::move(d));
	Capture(dialog, "New dialog");
	dialog->deleted = false;
	Dlg::Phrase first;
	first.id = "0";
	if (withAnswer)
		first.next.push_back("1");
	dialog->phrases.push_back(first);
	View &v = m_Views[dialog];
	v.pos["0"] = ImVec2(0, 0);
	if (withAnswer)
	{
		Dlg::Phrase answer;
		answer.id = "1";
		dialog->phrases.push_back(answer);
		v.pos["1"] = ImVec2(kCardWidth + kColumnGap, 0);
	}
	v.placed = true;
	v.fit = true;
	Changed();
	OpenDialog(dialog, "0");
	m_FocusText = true;
	return dialog;
}

Dlg::Dialog *DialogIde::DuplicateDialog(Dlg::Dialog *source)
{
	const std::string id = m_Project->UniqueDialogId(source->id + "_copy");
	std::unique_ptr<Dlg::Dialog> d(new Dlg::Dialog(*source));
	d->id = id;
	d->added = true;
	d->modified = false;
	d->deleted = true;
	Dlg::Dialog *dialog = d.get();
	m_Project->dialogs.push_back(std::move(d));
	Capture(dialog, "Duplicate dialog");
	dialog->deleted = false;
	for (Dlg::Phrase &p : dialog->phrases)
		if (!p.text.empty())
		{
			const std::string text = m_Project->PhraseText(p);
			const std::string sid = m_Project->UniqueStringId(id + "_" + p.id);
			m_Project->SetText(sid, text, dialog->file);
			p.text = sid;
		}
	auto v = m_Views.find(source);
	if (v != m_Views.end())
		m_Views[dialog] = v->second;
	Changed();
	OpenDialog(dialog);
	return dialog;
}

void DialogIde::DeleteDialog(Dlg::Dialog *dialog)
{
	if (!dialog)
		return;
	if (ELog.DlgMsg(mtConfirmation, mbYes | mbNo, "Delete the dialog '%s'?\nIt can be brought back with Undo until the dialogs are saved.",
			dialog->id.c_str()) != mrYes)
		return;
	Capture(dialog, "Delete dialog");
	dialog->deleted = true;
	Touch(dialog);
	for (size_t i = 0; i < m_Open.size(); ++i)
		if (m_Open[i] == dialog)
		{
			CloseDialog(int(i));
			break;
		}
}

void DialogIde::RenameDialog(Dlg::Dialog *dialog, const std::string &id)
{
	if (id == dialog->id)
		return;
	if (!IsIdent(id, true))
	{
		ELog.DlgMsg(mtError, mbOK, "'%s' can't be the id of a dialog: letters, digits and _ only", id.c_str());
		return;
	}
	if (m_Project->FindDialog(id))
	{
		ELog.DlgMsg(mtError, mbOK, "There is a dialog '%s' already", id.c_str());
		return;
	}
	Capture(dialog, "Rename dialog");
	const auto users = m_Project->users.find(dialog->id);
	if (users != m_Project->users.end() && !users->second.empty())
		ELog.Msg(mtInformation, "Dialog Editor: %d characters still name the dialog '%s' in their character_desc files", int(users->second.size()),
			dialog->id.c_str());
	dialog->id = id;
	Touch(dialog);
}

void DialogIde::SetPhraseText(Dlg::Dialog *dialog, Dlg::Phrase &phrase, const std::string &text)
{
	const bool isString = !phrase.text.empty() && m_Project->Text(phrase.text);
	if (!isString && !(IsIdent(phrase.text, true) && !phrase.text.empty()))
	{
		// no string yet (or the text was written right into the dialog): it gets a string of its own
		phrase.text = m_Project->UniqueStringId(dialog->id + "_" + phrase.id);
		Touch(dialog);
	}
	m_Project->SetText(phrase.text, text, dialog->file);
	Changed();
}

std::string DialogIde::ShownText(const Dlg::Phrase &phrase, bool *found) const
{
	if (phrase.text.empty() && !phrase.scriptText.empty())
	{
		if (found)
			*found = true;
		return "[ the text comes from " + phrase.scriptText + " ]";
	}
	return m_Project->PhraseText(phrase, found);
}

// ================================================================ the canvas

float DialogIde::CardHeight(const Dlg::Phrase &p) const
{
	const float fs = ImGui::GetFontSize();
	const std::string text = ToDisplay(ShownText(p));
	float textHeight = fs;
	if (!text.empty())
		textHeight = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, kCardWidth - 28.f, text.c_str()).y;
	textHeight = ImMin(textHeight, fs * 6.f);
	const bool bindings = !p.preconditions.empty() || !p.hasInfo.empty() || !p.dontHasInfo.empty() || !p.actions.empty() || !p.giveInfo.empty() ||
						  !p.disableInfo.empty() || !p.scriptText.empty();
	return 34.f + textHeight + 14.f + (bindings ? 24.f : 0.f);
}

void DialogIde::Arrange(Dlg::Dialog *d, View &v)
{
	// a tree from phrase 0: every phrase under the first one that leads to it
	std::map<std::string, int> depth;
	std::map<std::string, std::vector<std::string>> children;
	std::vector<std::string> order;
	if (d->Find("0"))
	{
		std::deque<std::string> queue;
		queue.push_back("0");
		depth["0"] = 0;
		while (!queue.empty())
		{
			const std::string id = queue.front();
			queue.pop_front();
			order.push_back(id);
			if (const Dlg::Phrase *p = d->Find(id))
				for (const std::string &n : p->next)
					if (d->Find(n) && !depth.count(n))
					{
						depth[n] = depth[id] + 1;
						children[id].push_back(n);
						queue.push_back(n);
					}
		}
	}
	std::map<std::string, float> y, h;
	for (const Dlg::Phrase &p : d->phrases)
		h[p.id] = CardHeight(p);
	float cursor = 0.f;
	std::function<void(const std::string &)> place = [&](const std::string &id) {
		const auto &kids = children[id];
		if (kids.empty())
		{
			y[id] = cursor;
			cursor += h[id] + kRowGap;
			return;
		}
		for (const std::string &k : kids)
			place(k);
		const float first = y[kids.front()] + h[kids.front()] * .5f, last = y[kids.back()] + h[kids.back()] * .5f;
		y[id] = (first + last) * .5f - h[id] * .5f;
	};
	if (d->Find("0"))
		place("0");
	// the columns must not overlap: what is too high goes down
	int maxDepth = 0;
	for (const auto &x : depth)
		maxDepth = ImMax(maxDepth, x.second);
	for (int col = 0; col <= maxDepth; ++col)
	{
		std::vector<std::string> ids;
		for (const auto &x : depth)
			if (x.second == col)
				ids.push_back(x.first);
		std::sort(ids.begin(), ids.end(), [&](const std::string &a, const std::string &b) { return y[a] < y[b]; });
		float bottom = -FLT_MAX;
		for (const std::string &id : ids)
		{
			if (y[id] < bottom)
				y[id] = bottom;
			bottom = y[id] + h[id] + kRowGap;
		}
	}
	v.pos.clear();
	for (const auto &x : depth)
		v.pos[x.first] = ImVec2(x.second * (kCardWidth + kColumnGap), y[x.first]);
	// the phrases no way leads to: a column of their own
	float lost = 0.f;
	for (const Dlg::Phrase &p : d->phrases)
		if (!depth.count(p.id))
		{
			v.pos[p.id] = ImVec2((maxDepth + 1) * (kCardWidth + kColumnGap) + (depth.empty() ? -float(maxDepth + 1) * (kCardWidth + kColumnGap) : 0.f), lost);
			lost += h[p.id] + kRowGap;
		}
	v.placed = true;
	v.fit = true;
}

void DialogIde::FitView(Dlg::Dialog *d, View &v, const ImVec2 &size)
{
	if (d->phrases.empty())
	{
		v.zoom = 1.f;
		v.pan = ImVec2(60, 60);
		return;
	}
	ImVec2 lo(FLT_MAX, FLT_MAX), hi(-FLT_MAX, -FLT_MAX);
	for (const Dlg::Phrase &p : d->phrases)
	{
		const ImVec2 at = v.pos[p.id];
		lo = ImVec2(ImMin(lo.x, at.x), ImMin(lo.y, at.y));
		hi = ImVec2(ImMax(hi.x, at.x + kCardWidth), ImMax(hi.y, at.y + CardHeight(p)));
	}
	const float margin = 70.f;
	const float zx = (size.x - margin * 2.f) / ImMax(1.f, hi.x - lo.x), zy = (size.y - margin * 2.f - 40.f) / ImMax(1.f, hi.y - lo.y);
	v.zoom = ImClamp(ImMin(zx, zy), 0.3f, 1.f);
	v.pan = ImVec2((size.x - (hi.x - lo.x) * v.zoom) * .5f - lo.x * v.zoom, (size.y + 40.f - (hi.y - lo.y) * v.zoom) * .5f - lo.y * v.zoom);
}

void DialogIde::CenterOn(Dlg::Dialog *d, const std::string &phrase)
{
	View &v = m_Views[d];
	auto it = v.pos.find(phrase);
	if (it == v.pos.end())
		return;
	// done by the canvas on its next frame, which knows its size
	v.fit = false;
	ImGuiStorage *storage = ImGui::GetStateStorage();
	storage->SetInt(ImGui::GetID("##dlgCenter"), 1);
	m_DragNode = phrase; // the canvas reads it below
	storage->SetVoidPtr(ImGui::GetID("##dlgCenterDialog"), d);
}

void DialogIde::DrawCanvasBar(Dlg::Dialog *d, View &v, const ImVec2 &min, const ImVec2 &max)
{
	// the top of the canvas: what this dialog is and what can be done with it
	ImGui::SetCursorScreenPos(ImVec2(min.x + 12.f, min.y + 10.f));
	ImGui::BeginGroup();
	ImGui::PushFont(ModernUI::BoldFont());
	ImGui::TextUnformatted(d->id.c_str());
	ImGui::PopFont();
	ImGui::SameLine();
	const std::string where = d->file >= 0 && d->file < int(m_Project->files.size()) ? m_Project->files[d->file].name + ".xml" : std::string();
	ImGui::TextColored(Color(kDimColor), "%s  |  %d phrases", where.c_str(), int(d->phrases.size()));
	ImGui::EndGroup();

	const float h = ImGui::GetFrameHeight();
	float x = max.x - 12.f;
	const auto button = [&](const char *id, const char *icon, const char *tip) {
		x -= h + 4.f;
		ImGui::SetCursorScreenPos(ImVec2(x, min.y + 8.f));
		return IconButton(id, icon, tip);
	};
	if (button("play", "Chat", "Play the dialog (F5)"))
	{
		PreviewRestart();
		m_PreviewFocus = true;
	}
	if (button("fit", "ZoomSel", "Show the whole dialog (F)"))
		v.fit = true;
	if (button("arrange", "Grid", "Arrange the phrases in a tree"))
	{
		Capture(d, "Arrange");
		Arrange(d, v);
	}
	if (button("add", "Plus", "A new phrase (double-click on the canvas)"))
	{
		Capture(d, "Add phrase");
		const ImVec2 world((min.x + max.x) * .5f - min.x - v.pan.x, (min.y + max.y) * .5f - min.y - v.pan.y);
		Dlg::Phrase *p = AddPhrase(d, ImVec2(world.x / v.zoom - kCardWidth * .5f, world.y / v.zoom - 40.f));
		m_Sel.clear();
		m_Sel.insert(p->id);
		m_FocusText = true;
	}
	char zoom[16];
	sprintf_s(zoom, "%d%%", int(v.zoom * 100.f + .5f));
	const float zw = ImGui::CalcTextSize(zoom).x;
	ImGui::GetWindowDrawList()->AddText(ImVec2(x - zw - 10.f, min.y + 8.f + (h - ImGui::GetFontSize()) * .5f), kDimColor, zoom);

	// the legend and what the mouse does, at the bottom
	ImDrawList *draw = ImGui::GetWindowDrawList();
	const float fy = max.y - ImGui::GetFontSize() - 10.f;
	float lx = min.x + 14.f;
	const auto legend = [&](ImU32 color, const char *text) {
		draw->AddCircleFilled(ImVec2(lx + 5.f, fy + ImGui::GetFontSize() * .5f), 5.f, color);
		draw->AddText(ImVec2(lx + 15.f, fy), kDimColor, text);
		lx += 15.f + ImGui::CalcTextSize(text).x + 16.f;
	};
	(void)legend;
	draw->AddText(ImVec2(lx, fy), WithAlpha(kDimColor, .7f),
		"Drag from the right dot to link or to add a reply  |  Double-click: new phrase  |  Tab: reply  |  Wheel: zoom  |  Right drag: move the view");
}

void DialogIde::DrawCanvas(Dlg::Dialog *d, const ImVec2 &min, const ImVec2 &max)
{
	View &v = m_Views[d];
	ImGuiIO &io = ImGui::GetIO();
	ImDrawList *draw = ImGui::GetWindowDrawList();
	const ImVec2 size(max.x - min.x, max.y - min.y);
	if (size.x < 50 || size.y < 50)
		return;

	// ---- every phrase has a place
	if (!v.placed || v.pos.empty())
		Arrange(d, v);
	for (const Dlg::Phrase &p : d->phrases)
		if (!v.pos.count(p.id))
		{
			// next to the first phrase that leads to it, else under everything
			ImVec2 at(0, 0);
			bool found = false;
			for (const Dlg::Phrase &q : d->phrases)
				if (v.pos.count(q.id) && std::find(q.next.begin(), q.next.end(), p.id) != q.next.end())
				{
					at = ImVec2(v.pos[q.id].x + kCardWidth + kColumnGap, v.pos[q.id].y);
					found = true;
					break;
				}
			if (!found)
			{
				float bottom = 0.f;
				for (const Dlg::Phrase &q : d->phrases)
					if (v.pos.count(q.id))
						bottom = ImMax(bottom, v.pos[q.id].y + CardHeight(q) + kRowGap);
				at = ImVec2(0, bottom);
			}
			v.pos[p.id] = at;
		}
	if (v.fit)
	{
		FitView(d, v, size);
		v.fit = false;
	}
	// a phrase to show (from the problems, the preview, the inspector)
	ImGuiStorage *storage = ImGui::GetStateStorage();
	if (storage->GetInt(ImGui::GetID("##dlgCenter")) && storage->GetVoidPtr(ImGui::GetID("##dlgCenterDialog")) == d)
	{
		storage->SetInt(ImGui::GetID("##dlgCenter"), 0);
		auto it = v.pos.find(m_DragNode);
		if (it != v.pos.end() && m_Drag == kNone)
		{
			const Dlg::Phrase *p = d->Find(m_DragNode);
			const float hh = p ? CardHeight(*p) : 80.f;
			v.pan = ImVec2(size.x * .5f - (it->second.x + kCardWidth * .5f) * v.zoom, size.y * .5f - (it->second.y + hh * .5f) * v.zoom);
		}
		m_DragNode.clear();
	}

	const float zoom = v.zoom;
	const auto toScreen = [&](const ImVec2 &w) { return ImVec2(min.x + v.pan.x + w.x * zoom, min.y + v.pan.y + w.y * zoom); };
	const auto toWorld = [&](const ImVec2 &s) { return ImVec2((s.x - min.x - v.pan.x) / zoom, (s.y - min.y - v.pan.y) / zoom); };

	// ---- the input: one button over the whole canvas, the cards are found by the mouse
	ImGui::SetCursorScreenPos(min);
	ImGui::InvisibleButton("##canvas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
	const bool hovered = ImGui::IsItemHovered();
	if (hovered && (ImGui::IsMouseClicked(0) || ImGui::IsMouseClicked(1) || ImGui::IsMouseClicked(2)))
		m_CanvasFocused = true;
	else if (!hovered && (ImGui::IsMouseClicked(0) || ImGui::IsMouseClicked(1)))
		m_CanvasFocused = false;

	draw->PushClipRect(min, max, true);
	// the dots of the grid
	{
		const float step = 28.f * zoom;
		if (step > 9.f)
		{
			const ImU32 dot = IM_COL32(255, 255, 255, 16);
			for (float x = fmodf(v.pan.x, step); x < size.x; x += step)
				for (float y = fmodf(v.pan.y, step); y < size.y; y += step)
					draw->AddRectFilled(ImVec2(min.x + x, min.y + y), ImVec2(min.x + x + 1.5f, min.y + y + 1.5f), dot);
		}
	}

	std::map<std::string, Dlg::ESpeaker> speakers;
	Dlg::Speakers(*d, speakers);
	std::map<std::string, ImRect> rects;
	for (const Dlg::Phrase &p : d->phrases)
	{
		const ImVec2 a = toScreen(v.pos[p.id]);
		rects[p.id] = ImRect(a, ImVec2(a.x + kCardWidth * zoom, a.y + CardHeight(p) * zoom));
	}
	const float portY = 17.f * zoom;
	const auto outPort = [&](const std::string &id) { const ImRect &r = rects[id]; return ImVec2(r.Max.x, r.Min.y + portY); };
	const auto inPort = [&](const std::string &id) { const ImRect &r = rects[id]; return ImVec2(r.Min.x, r.Min.y + portY); };

	// what the mouse is over
	const ImVec2 mouse = io.MousePos;
	std::string overNode, overPort, overLinkFrom, overLinkTo;
	if (hovered)
	{
		for (auto it = d->phrases.rbegin(); it != d->phrases.rend() && overPort.empty(); ++it)
		{
			const ImVec2 o = outPort(it->id);
			if ((mouse.x - o.x) * (mouse.x - o.x) + (mouse.y - o.y) * (mouse.y - o.y) < 100.f * ImMax(.6f, zoom))
				overPort = it->id;
		}
		if (overPort.empty())
			for (auto it = d->phrases.rbegin(); it != d->phrases.rend(); ++it)
				if (rects[it->id].Contains(mouse))
				{
					overNode = it->id;
					break;
				}
		if (overPort.empty() && overNode.empty())
			for (const Dlg::Phrase &p : d->phrases)
				for (const std::string &n : p.next)
					if (rects.count(n))
					{
						ImVec2 c1, c2;
						const ImVec2 a = outPort(p.id), b = inPort(n);
						LinkCurve(a, b, zoom, c1, c2);
						if (DistanceToCurve(mouse, a, c1, c2, b) < 6.f)
						{
							overLinkFrom = p.id;
							overLinkTo = n;
						}
					}
	}

	// ---- the mouse
	if (hovered && io.MouseWheel != 0.f && !io.KeyCtrl)
	{
		const float nz = ImClamp(zoom * powf(1.15f, io.MouseWheel), 0.2f, 2.f);
		const ImVec2 rel(mouse.x - min.x - v.pan.x, mouse.y - min.y - v.pan.y);
		v.pan = ImVec2(mouse.x - min.x - rel.x * (nz / zoom), mouse.y - min.y - rel.y * (nz / zoom));
		v.zoom = nz;
	}
	static bool rightDragged = false;
	if (ImGui::IsItemActive() && (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 3.f) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 3.f)))
	{
		v.pan = ImVec2(v.pan.x + io.MouseDelta.x, v.pan.y + io.MouseDelta.y);
		rightDragged = true;
	}
	if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
		rightDragged = false;
	const bool space = ImGui::IsKeyDown(ImGuiKey_Space) && !io.WantTextInput;

	if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
	{
		m_DragStart = mouse;
		m_DragCaptured = false;
		if (space)
			m_Drag = kPan;
		else if (!overPort.empty())
		{
			m_Drag = kLink;
			m_DragNode = overPort;
		}
		else if (!overNode.empty())
		{
			if (io.KeyCtrl)
			{
				if (!m_Sel.erase(overNode))
					m_Sel.insert(overNode);
			}
			else if (!m_Sel.count(overNode))
			{
				m_Sel.clear();
				m_Sel.insert(overNode);
			}
			m_SelFrom.clear();
			m_SelTo.clear();
			m_Drag = kMoveNodes;
			m_DragNode = overNode;
		}
		else if (!overLinkFrom.empty())
		{
			m_SelFrom = overLinkFrom;
			m_SelTo = overLinkTo;
			m_Sel.clear();
			m_Drag = kNone;
		}
		else
		{
			if (!io.KeyCtrl)
				m_Sel.clear();
			m_SelFrom.clear();
			m_SelTo.clear();
			m_Drag = kBox;
			m_BoxStart = mouse;
		}
	}
	if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
	{
		if (!overNode.empty())
			m_FocusText = true;
		else if (overPort.empty() && overLinkFrom.empty())
		{
			Capture(d, "Add phrase");
			const ImVec2 w = toWorld(mouse);
			Dlg::Phrase *p = AddPhrase(d, ImVec2(w.x - kCardWidth * .5f, w.y - 20.f));
			m_Sel.clear();
			m_Sel.insert(p->id);
			m_FocusText = true;
			m_Drag = kNone;
		}
	}
	const bool leftDown = ImGui::IsMouseDown(ImGuiMouseButton_Left);
	if (m_Drag == kPan && leftDown)
		v.pan = ImVec2(v.pan.x + io.MouseDelta.x, v.pan.y + io.MouseDelta.y);
	if (m_Drag == kMoveNodes && leftDown && (io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f) &&
		(m_DragCaptured || ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.f)))
	{
		if (!m_DragCaptured)
		{
			Capture(d, "Move");
			m_DragCaptured = true;
		}
		for (const std::string &id : m_Sel)
			v.pos[id] = ImVec2(v.pos[id].x + io.MouseDelta.x / zoom, v.pos[id].y + io.MouseDelta.y / zoom);
		for (const std::string &id : m_Sel)
		{
			const ImVec2 a = toScreen(v.pos[id]);
			rects[id] = ImRect(a, ImVec2(a.x + (rects[id].Max.x - rects[id].Min.x), a.y + (rects[id].Max.y - rects[id].Min.y)));
		}
	}
	std::string linkTarget;
	if (m_Drag == kLink)
		for (auto it = d->phrases.rbegin(); it != d->phrases.rend(); ++it)
			if (it->id != m_DragNode && rects[it->id].Contains(mouse))
			{
				linkTarget = it->id;
				break;
			}
	if (!leftDown && m_Drag != kNone)
	{
		const float moved = ImFabs(mouse.x - m_DragStart.x) + ImFabs(mouse.y - m_DragStart.y);
		if (m_Drag == kLink && rects.count(m_DragNode))
		{
			const std::string from = m_DragNode;
			if (!linkTarget.empty())
			{
				Dlg::Phrase *src = d->Find(from);
				if (src && std::find(src->next.begin(), src->next.end(), linkTarget) == src->next.end())
				{
					Capture(d, "Link");
					Link(d, from, linkTarget);
				}
			}
			else if (hovered)
			{
				// a reply: where the mouse was let go, or next to the phrase after a click on its dot
				Capture(d, "Add reply");
				ImVec2 at;
				if (moved < 6.f)
				{
					const Dlg::Phrase *src = d->Find(from);
					float y = v.pos[from].y;
					if (src)
						for (const std::string &n : src->next)
							if (v.pos.count(n) && const_cast<Dlg::Dialog *>(d)->Find(n))
								y = ImMax(y, v.pos[n].y + CardHeight(*d->Find(n)) + kRowGap);
					at = ImVec2(v.pos[from].x + kCardWidth + kColumnGap, src && !src->next.empty() ? y : v.pos[from].y);
				}
				else
				{
					const ImVec2 w = toWorld(mouse);
					at = ImVec2(w.x, w.y - portY / zoom);
				}
				Dlg::Phrase *p = AddPhrase(d, at, from);
				m_Sel.clear();
				m_Sel.insert(p->id);
				m_FocusText = true;
			}
		}
		else if (m_Drag == kBox && moved > 4.f)
		{
			const ImRect box(ImMin(m_BoxStart, mouse), ImMax(m_BoxStart, mouse));
			for (const auto &r : rects)
				if (box.Overlaps(r.second))
					m_Sel.insert(r.first);
		}
		m_Drag = kNone;
		m_DragNode.clear();
	}
	if (hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && !rightDragged)
	{
		m_ContextAt = toWorld(mouse);
		m_ContextNode = overNode;
		if (!overNode.empty() && !m_Sel.count(overNode))
		{
			m_Sel.clear();
			m_Sel.insert(overNode);
		}
		ImGui::OpenPopup("##dlgContext");
	}

	// ---- the links
	const ImU32 accent = Accent();
	for (const Dlg::Phrase &p : d->phrases)
	{
		const ImU32 base = PhraseColor(speakers[p.id]);
		for (size_t k = 0; k < p.next.size(); ++k)
		{
			const std::string &n = p.next[k];
			const ImVec2 a = outPort(p.id);
			if (!rects.count(n))
			{
				// to a phrase that is not there
				draw->AddLine(a, ImVec2(a.x + 30.f * zoom, a.y), kErrorColor, 2.f);
				draw->AddText(ImVec2(a.x + 34.f * zoom, a.y - ImGui::GetFontSize() * .5f), kErrorColor, ("? " + n).c_str());
				continue;
			}
			const ImVec2 b = inPort(n);
			ImVec2 c1, c2;
			LinkCurve(a, b, zoom, c1, c2);
			const bool selected = m_SelFrom == p.id && m_SelTo == n;
			const bool over = overLinkFrom == p.id && overLinkTo == n;
			const bool lit = m_Sel.count(p.id) || m_Sel.count(n);
			const ImU32 color = selected ? accent : WithAlpha(base, over ? .95f : lit ? .8f : .45f);
			const float thick = (selected ? 3.f : over || lit ? 2.4f : 1.8f) * ImMax(.7f, zoom);
			draw->AddBezierCubic(a, c1, c2, b, color, thick);
			// the arrow
			const float s = 7.f * ImMax(.6f, zoom);
			draw->AddTriangleFilled(ImVec2(b.x, b.y), ImVec2(b.x - s * 1.4f, b.y - s * .75f), ImVec2(b.x - s * 1.4f, b.y + s * .75f), color);
			// the order of the answers matters: the character says the first one that may be said
			if (p.next.size() > 1 && zoom > .5f)
			{
				const ImVec2 at = Bezier(a, c1, c2, b, .18f);
				char num[8];
				sprintf_s(num, "%d", int(k + 1));
				const float r = 8.f * zoom;
				draw->AddCircleFilled(at, r, IM_COL32(28, 30, 36, 255));
				draw->AddCircle(at, r, color, 0, 1.2f);
				const ImVec2 ts = ImGui::CalcTextSize(num);
				draw->AddText(ImGui::GetFont(), ImGui::GetFontSize() * .8f * zoom, ImVec2(at.x - ts.x * .4f * zoom, at.y - ts.y * .4f * zoom), kTextColor, num);
			}
		}
	}

	// ---- the cards
	const float fs = ImGui::GetFontSize() * zoom;
	ImFont *font = ImGui::GetFont();
	ImFont *bold = ModernUI::BoldFont();
	std::map<std::string, std::pair<int, int>> problems; // errors, warnings
	auto pr = m_Problems.find(d);
	if (pr != m_Problems.end())
		for (const Dlg::Problem &x : pr->second)
			if (!x.phrase.empty())
				++(x.error ? problems[x.phrase].first : problems[x.phrase].second);
	const std::set<std::string> said(m_PreviewDialog == d ? m_PreviewSaid.begin() : m_PreviewSaid.end(), m_PreviewSaid.end());
	for (const Dlg::Phrase &p : d->phrases)
	{
		const ImRect r = rects[p.id];
		if (r.Max.x < min.x - 40 || r.Min.x > max.x + 40 || r.Max.y < min.y - 40 || r.Min.y > max.y + 40)
			continue;
		const Dlg::ESpeaker sp = speakers[p.id];
		const ImU32 col = PhraseColor(sp);
		const bool selected = m_Sel.count(p.id) > 0;
		const bool over = overNode == p.id || linkTarget == p.id;
		const float round = 10.f * zoom;
		if (zoom > .45f)
			ModernUI::Shadow(draw, r.Min, r.Max, round, 8.f * zoom, selected ? 1.f : .6f);
		draw->AddRectFilled(r.Min, r.Max, selected ? IM_COL32(38, 41, 50, 252) : IM_COL32(31, 33, 40, 250), round);
		// the bar of the speaker: the card itself cut to a strip, so its corners follow the card's own
		draw->PushClipRect(r.Min, ImVec2(r.Min.x + ImMax(3.f, 4.f * zoom), r.Max.y), true);
		draw->AddRectFilled(r.Min, r.Max, col, round);
		draw->PopClipRect();
		if (said.count(p.id))
			draw->AddRect(ImVec2(r.Min.x - 3, r.Min.y - 3), ImVec2(r.Max.x + 3, r.Max.y + 3), WithAlpha(kOkColor, .6f), round + 3, 0, 1.5f);
		draw->AddRect(r.Min, r.Max, selected ? accent : linkTarget == p.id ? accent : over ? IM_COL32(255, 255, 255, 60) : IM_COL32(255, 255, 255, 20),
			round, 0, selected || linkTarget == p.id ? 2.f : 1.f);
		const float pad = 14.f * zoom;
		// the header: who says it, its id, the start and the end
		const float hy = r.Min.y + (portY - fs * .42f);
		draw->AddText(bold, fs * .8f, ImVec2(r.Min.x + pad, hy), sp == Dlg::kUnreached ? kLostColor : kDimColor, ("#" + p.id).c_str());
		float chipX = r.Max.x - pad;
		const auto chip = [&](const char *text, ImU32 color) {
			const float w = bold->CalcTextSizeA(fs * .7f, FLT_MAX, 0.f, text).x + 10.f * zoom;
			chipX -= w;
			draw->AddRectFilled(ImVec2(chipX, hy - 2.f * zoom), ImVec2(chipX + w, hy + fs * .8f + 2.f * zoom), WithAlpha(color, .22f), 4.f * zoom);
			draw->AddText(bold, fs * .7f, ImVec2(chipX + 5.f * zoom, hy + fs * .05f), color, text);
			chipX -= 5.f * zoom;
		};
		if (p.id == "0")
			chip("START", accent);
		if (sp == Dlg::kUnreached)
			chip("UNREACHED", kWarnColor);
		if (p.next.empty() || p.isFinal)
			chip("END", kDimColor);
		auto pp = problems.find(p.id);
		if (pp != problems.end())
		{
			const ImU32 c = pp->second.first ? kErrorColor : kWarnColor;
			draw->AddCircleFilled(ImVec2(r.Max.x - 2.f * zoom, r.Min.y + 2.f * zoom), 5.5f * zoom, c);
		}
		// the text
		if (zoom > .35f)
		{
			bool found = true;
			std::string text = ToDisplay(ShownText(p, &found));
			ImU32 ink = kTextColor;
			if (text.empty())
			{
				text = p.next.empty() ? "Double-click to write the phrase" : "Silent: the game says it without showing it. Double-click to write it";
				ink = WithAlpha(kDimColor, .7f);
			}
			else if (!found && IsIdent(p.text, true))
			{
				text = "No text: " + p.text;
				ink = kErrorColor;
			}
			const float ty = r.Min.y + 34.f * zoom;
			const bool bindings = !p.preconditions.empty() || !p.hasInfo.empty() || !p.dontHasInfo.empty() || !p.actions.empty() ||
								  !p.giveInfo.empty() || !p.disableInfo.empty() || !p.scriptText.empty();
			const float bottom = r.Max.y - (bindings ? 30.f : 10.f) * zoom;
			draw->PushClipRect(ImVec2(r.Min.x, ty), ImVec2(r.Max.x, bottom), true);
			draw->AddText(font, fs, ImVec2(r.Min.x + pad, ty), ink, text.c_str(), nullptr, (kCardWidth - 28.f) * zoom);
			draw->PopClipRect();
			// what the phrase checks and does
			if (bindings && zoom > .5f)
			{
				float bx = r.Min.x + pad;
				const float by = r.Max.y - 24.f * zoom, is = 13.f * zoom;
				const auto badge = [&](const char *icon, int count, ImU32 color, const char *word) {
					if (!count)
						return;
					ModernUI::DrawPath(ModernUI::IconPath(icon), ImVec2(bx, by + 2.f * zoom), is, color, draw);
					char text[32];
					sprintf_s(text, "%d %s", count, word);
					draw->AddText(font, fs * .8f, ImVec2(bx + is + 4.f * zoom, by + 1.f * zoom), color, text);
					bx += is + 10.f * zoom + font->CalcTextSizeA(fs * .8f, FLT_MAX, 0.f, text).x;
				};
				badge("Filter", int(p.preconditions.size() + p.hasInfo.size() + p.dontHasInfo.size()), kInfoColor, "if");
				badge("Wand", int(p.actions.size() + p.giveInfo.size() + p.disableInfo.size()), kFuncColor, "does");
				badge("Script", p.scriptText.empty() ? 0 : 1, kFuncColor, "text");
			}
		}
		// the dots: in on the left, out on the right
		const ImVec2 in = inPort(p.id), out = outPort(p.id);
		const float pr0 = 5.f * ImMax(.6f, zoom);
		draw->AddCircleFilled(in, pr0, IM_COL32(28, 30, 36, 255));
		draw->AddCircle(in, pr0, col, 0, 1.6f);
		const bool portHot = overPort == p.id || (m_Drag == kLink && m_DragNode == p.id);
		draw->AddCircleFilled(out, portHot ? pr0 * 1.6f : pr0, portHot ? accent : col);
		if (portHot)
		{
			const float s = pr0 * .9f;
			draw->AddLine(ImVec2(out.x - s, out.y), ImVec2(out.x + s, out.y), IM_COL32(20, 20, 24, 255), 2.f);
			draw->AddLine(ImVec2(out.x, out.y - s), ImVec2(out.x, out.y + s), IM_COL32(20, 20, 24, 255), 2.f);
		}
	}
	if (overPort.size() && m_Drag == kNone)
		ImGui::SetTooltip("Click: add a reply\nDrag: link to another phrase or add a reply there");

	// ---- what is being done
	if (m_Drag == kLink && rects.count(m_DragNode))
	{
		const ImVec2 a = outPort(m_DragNode);
		const ImVec2 b = linkTarget.empty() ? mouse : inPort(linkTarget);
		ImVec2 c1, c2;
		LinkCurve(a, b, zoom, c1, c2);
		draw->AddBezierCubic(a, c1, c2, b, accent, 2.5f);
		if (linkTarget.empty() && hovered)
		{
			draw->AddCircleFilled(b, 5.f, accent);
			draw->AddText(ImVec2(b.x + 10.f, b.y - ImGui::GetFontSize() - 4.f), WithAlpha(kTextColor, .8f), "Let go: a new reply here");
		}
	}
	if (m_Drag == kBox)
	{
		const ImRect box(ImMin(m_BoxStart, mouse), ImMax(m_BoxStart, mouse));
		draw->AddRectFilled(box.Min, box.Max, Accent(.12f), 4.f);
		draw->AddRect(box.Min, box.Max, Accent(.7f), 4.f);
	}
	if (d->phrases.empty())
	{
		const char *text = "An empty dialog: double-click to write its first phrase";
		const ImVec2 ts = ImGui::CalcTextSize(text);
		draw->AddText(ImVec2((min.x + max.x - ts.x) * .5f, (min.y + max.y - ts.y) * .5f), kDimColor, text);
	}
	draw->PopClipRect();

	// ---- the menu of the right button
	if (ImGui::BeginPopup("##dlgContext"))
	{
		if (!m_ContextNode.empty() && d->Find(m_ContextNode))
		{
			ImGui::TextColored(Color(kDimColor), "Phrase #%s", m_ContextNode.c_str());
			ImGui::Separator();
			if (ImGui::MenuItem("Add a reply", "Tab"))
			{
				Capture(d, "Add reply");
				const ImVec2 at(v.pos[m_ContextNode].x + kCardWidth + kColumnGap, v.pos[m_ContextNode].y);
				Dlg::Phrase *p = AddPhrase(d, at, m_ContextNode);
				m_Sel.clear();
				m_Sel.insert(p->id);
				m_FocusText = true;
			}
			if (ImGui::MenuItem("Edit the text", "Enter"))
				m_FocusText = true;
			if (ImGui::MenuItem("Duplicate", "Ctrl+D"))
				DuplicatePhrases(d);
			if (ImGui::MenuItem("Copy the id of the text", nullptr, false, !d->Find(m_ContextNode)->text.empty()))
				ImGui::SetClipboardText(d->Find(m_ContextNode)->text.c_str());
			ImGui::Separator();
			if (ImGui::MenuItem("Delete", "Del"))
			{
				Capture(d, "Delete");
				DeletePhrases(d, m_Sel);
			}
		}
		else
		{
			if (ImGui::MenuItem("A new phrase here"))
			{
				Capture(d, "Add phrase");
				Dlg::Phrase *p = AddPhrase(d, ImVec2(m_ContextAt.x - kCardWidth * .5f, m_ContextAt.y - 20.f));
				m_Sel.clear();
				m_Sel.insert(p->id);
				m_FocusText = true;
			}
			if (ImGui::MenuItem("Arrange in a tree"))
			{
				Capture(d, "Arrange");
				Arrange(d, v);
			}
			if (ImGui::MenuItem("Show everything", "F"))
				v.fit = true;
			if (ImGui::MenuItem("Select all", "Ctrl+A"))
				for (const Dlg::Phrase &p : d->phrases)
					m_Sel.insert(p.id);
			ImGui::Separator();
			if (ImGui::MenuItem("Play the dialog", "F5"))
			{
				PreviewRestart();
				m_PreviewFocus = true;
			}
		}
		ImGui::EndPopup();
	}

	// ---- the keys of the canvas
	if (m_CanvasFocused && !io.WantTextInput)
	{
		const auto pressed = [](ImGuiKey k) { return ImGui::IsKeyPressed(k, false); };
		if ((pressed(ImGuiKey_Delete) || pressed(ImGuiKey_Backspace)))
		{
			if (!m_SelFrom.empty())
			{
				Capture(d, "Unlink");
				Unlink(d, m_SelFrom, m_SelTo);
				m_SelFrom.clear();
				m_SelTo.clear();
			}
			else if (!m_Sel.empty())
			{
				Capture(d, "Delete");
				DeletePhrases(d, std::set<std::string>(m_Sel));
			}
		}
		else if (io.KeyCtrl && pressed(ImGuiKey_D))
			DuplicatePhrases(d);
		else if (io.KeyCtrl && pressed(ImGuiKey_A))
			for (const Dlg::Phrase &p : d->phrases)
				m_Sel.insert(p.id);
		else if (!io.KeyCtrl && pressed(ImGuiKey_F))
			v.fit = true;
		else if (pressed(ImGuiKey_Tab) && m_Sel.size() == 1)
		{
			const std::string from = *m_Sel.begin();
			Capture(d, "Add reply");
			float y = v.pos[from].y;
			if (const Dlg::Phrase *src = d->Find(from))
				for (const std::string &n : src->next)
					if (const Dlg::Phrase *q = d->Find(n))
						y = ImMax(y, v.pos[n].y + CardHeight(*q) + kRowGap);
			Dlg::Phrase *p = AddPhrase(d, ImVec2(v.pos[from].x + kCardWidth + kColumnGap, y), from);
			m_Sel.clear();
			m_Sel.insert(p->id);
			m_FocusText = true;
		}
		else if ((pressed(ImGuiKey_Enter) || pressed(ImGuiKey_KeypadEnter)) && m_Sel.size() == 1)
			m_FocusText = true;
		else if (pressed(ImGuiKey_Escape))
		{
			m_Sel.clear();
			m_SelFrom.clear();
			m_SelTo.clear();
		}
	}

	DrawCanvasBar(d, v, min, max);
}

// ================================================================ the frame

void DialogIde::HandleShortcuts()
{
	ImGuiIO &io = ImGui::GetIO();
	const auto pressed = [](ImGuiKey k) { return ImGui::IsKeyPressed(k, false); };
	if (io.KeyCtrl && pressed(ImGuiKey_S))
		SaveAll();
	else if (io.KeyCtrl && pressed(ImGuiKey_N) && m_Project)
		m_NewDialogOpen = true;
	else if (pressed(ImGuiKey_F5) && Active())
	{
		PreviewRestart();
		m_PreviewFocus = true;
	}
	else if (!io.WantTextInput && io.KeyCtrl && (pressed(ImGuiKey_Y) || (io.KeyShift && pressed(ImGuiKey_Z))))
		Redo();
	else if (!io.WantTextInput && io.KeyCtrl && pressed(ImGuiKey_Z))
		Undo();
	else if (io.KeyCtrl && pressed(ImGuiKey_W) && Active())
		CloseDialog(m_ActiveTab);
}

void DialogIde::DrawWelcome(const ImVec2 &min, const ImVec2 &max)
{
	const float width = ImMin(560.f, max.x - min.x - 40.f);
	const float x = min.x + (max.x - min.x - width) * .5f;
	ImGui::SetCursorScreenPos(ImVec2(x, min.y + ImMax(30.f, (max.y - min.y) * .16f)));
	ImGui::BeginGroup();
	ImGui::PushFont(ModernUI::BoldFont());
	ImGui::SetWindowFontScale(1.9f);
	ImGui::TextUnformatted("Dialog Editor");
	ImGui::SetWindowFontScale(1.f);
	ImGui::PopFont();
	ImGui::PushTextWrapPos(x + width);
	Hint("The conversations of the game as trees of phrases: who says what, when a phrase may be said and what it does.");
	ImGui::PopTextWrapPos();
	ImGui::Dummy(ImVec2(0, 14));
	if (m_Loader.Busy())
	{
		IconText("Clock", "Reading the dialogs, the texts and the scripts...", kDimColor);
		ImGui::EndGroup();
		return;
	}
	if (!m_Project)
	{
		Hint("Choose the folder of the configs of the game or of the mod: gamedata\\configs.");
		ImGui::Dummy(ImVec2(0, 6));
		if (ActionButton("Choose the configs folder...", "Folder", width, true))
		{
			const std::wstring folder = PickFolder(m_Root);
			if (!folder.empty())
			{
				m_Root = folder;
				Reload();
			}
		}
		ImGui::EndGroup();
		return;
	}
	if (ActionButton("New dialog", "Plus", width, true))
		m_NewDialogOpen = true;
	ImGui::Dummy(ImVec2(0, 6));
	Hint("Or open one from the list on the left: the search there finds the dialogs by their ids and by the words of their phrases.");
	ImGui::Dummy(ImVec2(0, 16));
	SectionCaption("HOW IT WORKS");
	ImGui::PushTextWrapPos(x + width);
	const auto point = [&](ImU32 color, const char *text) {
		const ImVec2 p = ImGui::GetCursorScreenPos();
		ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + 5.f, p.y + ImGui::GetFontSize() * .55f), 4.f, color);
		ImGui::SetCursorScreenPos(ImVec2(p.x + 16.f, p.y));
		ImGui::TextUnformatted(text);
	};
	point(kPhraseColor, "Phrase 0 begins the dialog: the player says it when a character has the dialog as <actor_dialog>, the character when it is its <start_dialog>.");
	point(kPhraseColor, "Then the sides take turns. A character says the first of its answers which may be said, the player picks one of them.");
	point(kPhraseColor, "A phrase without text is silent: the game says it by itself when all the answers are silent. It is the way to branch on conditions.");
	point(Accent(), "A phrase may be said when its script conditions return true and the actor has (or has not) the info portions it names.");
	point(kFuncColor, "A said phrase runs its script actions and gives or takes the info portions. Bind them to any function of the scripts, or make a new one.");
	ImGui::PopTextWrapPos();
	ImGui::EndGroup();
}

void DialogIde::DrawCentral(const ImVec2 &min, const ImVec2 &max)
{
	TakeProject();
	if (m_Project && m_CheckedVersion != m_Version)
	{
		// the problems of every dialog, once per change
		m_CheckedVersion = m_Version;
		m_Problems.clear();
		m_ProblemCount = m_ErrorCount = 0;
		for (const auto &d : m_Project->dialogs)
			if (!d->deleted)
			{
				std::vector<Dlg::Problem> &out = m_Problems[d.get()];
				Dlg::Check(*m_Project, *d, m_Scripts.get(), out);
				for (const Dlg::Problem &p : out)
					++(p.error ? m_ErrorCount : m_ProblemCount);
			}
		m_ProblemCount += m_ErrorCount;
	}
	if (max.x - min.x < 50 || max.y - min.y < 50)
		return;
	ImGui::SetNextWindowPos(min);
	ImGui::SetNextWindowSize(ImVec2(max.x - min.x, max.y - min.y));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
	// the whole work area in the colour of the editor: the margins kept free for the drawers and their tabs too
	if (ImGuiWindow *area = ImGui::FindWindowByName("Master DockSpace"))
		ImGui::GetBackgroundDrawList()->AddRectFilled(area->Pos, ImVec2(area->Pos.x + area->Size.x, area->Pos.y + area->Size.y),
			ImGui::ColorConvertFloat4ToU32(ImVec4(0.078f, 0.082f, 0.098f, 1.f)));
	ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.078f, 0.082f, 0.098f, 1.f));
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
								   ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoScrollWithMouse |
								   ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoNav;
	ImGui::Begin("###DialogCentral", nullptr, flags);
	ImGui::PopStyleVar(3);
	HandleShortcuts();
	DrawNewDialogPopup();

	if (m_Open.empty() || !m_Project)
	{
		m_CanvasFocused = false;
		DrawWelcome(min, max);
		ImGui::End();
		ImGui::PopStyleColor();
		return;
	}
	ImGui::SetCursorPos(ImVec2(6, 4));
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 6));
	int closeRequest = -1;
	if (ImGui::BeginTabBar("##dialogs", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll | ImGuiTabBarFlags_TabListPopupButton))
	{
		for (int i = 0; i < int(m_Open.size()); ++i)
		{
			Dlg::Dialog *d = m_Open[i];
			bool open = true;
			ImGuiTabItemFlags tabFlags = (d->modified || d->added) ? ImGuiTabItemFlags_UnsavedDocument : 0;
			if (m_SelectTab == i)
				tabFlags |= ImGuiTabItemFlags_SetSelected;
			char label[300];
			sprintf_s(label, "%s###dlg%p", d->id.c_str(), (void *)d);
			const bool selected = ImGui::BeginTabItem(label, &open, tabFlags);
			if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Middle))
				closeRequest = i;
			if (selected)
			{
				if (m_SelectTab < 0 && m_ActiveTab != i)
				{
					m_ActiveTab = i;
					m_Sel.clear();
					m_SelFrom.clear();
					m_SelTo.clear();
				}
				ImGui::EndTabItem();
			}
			if (!open)
				closeRequest = i;
		}
		ImGui::EndTabBar();
	}
	ImGui::PopStyleVar();
	m_SelectTab = -1;
	if (Dlg::Dialog *d = Active())
	{
		const ImVec2 top(min.x, ImGui::GetCursorScreenPos().y);
		DrawCanvas(d, top, max);
	}
	ImGui::End();
	ImGui::PopStyleColor();
	if (closeRequest >= 0)
		CloseDialog(closeRequest);
}

// ================================================================ the menus

void DialogIde::DrawMenu()
{
	if (!ImGui::BeginMainMenuBar())
		return;
	Dlg::Dialog *d = Active();
	if (ImGui::BeginMenu("File"))
	{
		if (ImGui::MenuItem("Save", "Ctrl+S", false, AnyModified()))
			SaveAll();
		if (ImGui::MenuItem("Read everything again", nullptr, false, !m_Loader.Busy()) && AskSaveAll())
			Reload();
		ImGui::Separator();
		if (ImGui::MenuItem("Configs folder..."))
		{
			const std::wstring folder = PickFolder(m_Root);
			if (!folder.empty() && AskSaveAll())
			{
				m_Root = folder;
				Reload();
			}
		}
		if (m_Project && ImGui::BeginMenu("Language of the texts"))
		{
			for (const std::string &l : m_Project->languages)
				if (ImGui::MenuItem(l.c_str(), nullptr, l == m_Language) && l != m_Language && AskSaveAll())
				{
					m_Language = l;
					Reload();
				}
			ImGui::EndMenu();
		}
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("Edit"))
	{
		if (ImGui::MenuItem(m_UndoStack.empty() ? "Undo" : ("Undo " + m_UndoStack.back().label).c_str(), "Ctrl+Z", false, !m_UndoStack.empty()))
			Undo();
		if (ImGui::MenuItem(m_RedoStack.empty() ? "Redo" : ("Redo " + m_RedoStack.back().label).c_str(), "Ctrl+Y", false, !m_RedoStack.empty()))
			Redo();
		ImGui::Separator();
		if (ImGui::MenuItem("Duplicate the phrases", "Ctrl+D", false, d && !m_Sel.empty()))
			DuplicatePhrases(d);
		if (ImGui::MenuItem("Delete the phrases", "Del", false, d && !m_Sel.empty()))
		{
			Capture(d, "Delete");
			DeletePhrases(d, std::set<std::string>(m_Sel));
		}
		if (ImGui::MenuItem("Select all", "Ctrl+A", false, d != nullptr))
			for (const Dlg::Phrase &p : d->phrases)
				m_Sel.insert(p.id);
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("Dialog"))
	{
		if (ImGui::MenuItem("New dialog...", "Ctrl+N", false, m_Project != nullptr))
			m_NewDialogOpen = true;
		if (ImGui::MenuItem("Duplicate this dialog", nullptr, false, d != nullptr))
			DuplicateDialog(d);
		if (ImGui::MenuItem("Delete this dialog", nullptr, false, d != nullptr))
			DeleteDialog(d);
		ImGui::Separator();
		if (ImGui::MenuItem("Arrange in a tree", nullptr, false, d != nullptr))
		{
			Capture(d, "Arrange");
			Arrange(d, m_Views[d]);
		}
		if (ImGui::MenuItem("Show everything", "F", false, d != nullptr))
			m_Views[d].fit = true;
		ImGui::Separator();
		if (ImGui::MenuItem("Play", "F5", false, d != nullptr))
		{
			PreviewRestart();
			m_PreviewFocus = true;
		}
		ImGui::EndMenu();
	}
	ImGui::EndMainMenuBar();
}

void DialogIde::DrawToolbarExtras()
{
	Dlg::Dialog *d = Active();
	if (Workspaces::ToolbarButton("New", "Plus", false, "New dialog (Ctrl+N)", m_Project != nullptr))
		m_NewDialogOpen = true;
	if (Workspaces::ToolbarButton("Save", "Save", false, "Save the dialogs and their texts (Ctrl+S)", AnyModified()))
		SaveAll();
	if (Workspaces::ToolbarButton("Undo", "Undo", false, "Undo (Ctrl+Z)", !m_UndoStack.empty()))
		Undo();
	if (Workspaces::ToolbarButton("Redo", "Redo", false, "Redo (Ctrl+Y)", !m_RedoStack.empty()))
		Redo();
	if (Workspaces::ToolbarButton("Arrange", "Grid", false, "Arrange the phrases in a tree", d != nullptr))
	{
		Capture(d, "Arrange");
		Arrange(d, m_Views[d]);
	}
	if (Workspaces::ToolbarButton("Play", "Chat", false, "Play the dialog (F5)", d != nullptr))
	{
		PreviewRestart();
		m_PreviewFocus = true;
	}
	std::string status;
	if (m_Loader.Busy())
		status = "Reading the dialogs...";
	else if (m_Project)
	{
		int count = 0;
		for (const auto &x : m_Project->dialogs)
			count += !x->deleted;
		status = std::to_string(count) + " dialogs  |  " + std::to_string(m_Project->strings.size()) + " texts (" + m_Project->language + ")";
		if (!m_Scripts)
			status += "  |  reading the scripts";
		status += m_ProblemCount ? "  |  " + std::to_string(m_ProblemCount) + " problems" : "  |  no problems";
	}
	else
		status = "No configs folder";
	Workspaces::ToolbarStatus(status.c_str());
}

// ================================================================ panels

void DialogIde::DrawPanels()
{
	DrawList();
	DrawInspector();
	DrawProblems();
	DrawPreview();
}

void DialogIde::DrawNewDialogPopup()
{
	if (m_NewDialogOpen && m_Project)
	{
		ImGui::OpenPopup("New dialog###DlgNew");
		m_NewDialogOpen = false;
		if (!m_NewDialogId[0])
			strcpy_s(m_NewDialogId, "my_dialog");
		const std::string unique = m_Project->UniqueDialogId(m_NewDialogId);
		strncpy_s(m_NewDialogId, unique.c_str(), _TRUNCATE);
		if (Dlg::Dialog *d = Active())
			m_NewDialogFile = d->file;
		if (m_NewDialogFile < 0 || m_NewDialogFile >= int(m_Project->files.size()))
			m_NewDialogFile = 0;
	}
	ImGui::SetNextWindowSize(ImVec2(440, 0));
	if (!ImGui::BeginPopupModal("New dialog###DlgNew", nullptr, ImGuiWindowFlags_NoResize))
		return;
	SectionCaption("ID");
	ImGui::SetNextItemWidth(-1);
	if (ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();
	ImGui::InputText("##id", m_NewDialogId, sizeof(m_NewDialogId), ImGuiInputTextFlags_CharsNoBlank);
	const std::string id = m_NewDialogId;
	const bool exists = m_Project->FindDialog(id) != nullptr;
	const bool valid = IsIdent(id, true);
	if (exists)
		ImGui::TextColored(Color(kErrorColor), "There is a dialog with this id already");
	else if (!id.empty() && !valid)
		ImGui::TextColored(Color(kErrorColor), "Letters, digits and _ only");
	SectionCaption("FILE");
	const bool newFile = m_NewDialogFile >= int(m_Project->files.size());
	const std::string preview = newFile ? std::string("A new file...") : m_Project->files[m_NewDialogFile].name + ".xml";
	ImGui::SetNextItemWidth(-1);
	if (ImGui::BeginCombo("##file", preview.c_str(), ImGuiComboFlags_HeightLarge))
	{
		for (int i = 0; i < int(m_Project->files.size()); ++i)
			if (ImGui::Selectable((m_Project->files[i].name + ".xml").c_str(), i == m_NewDialogFile))
				m_NewDialogFile = i;
		ImGui::Separator();
		if (ImGui::Selectable("A new file...", newFile))
			m_NewDialogFile = int(m_Project->files.size());
		ImGui::EndCombo();
	}
	bool fileOk = true;
	if (newFile)
	{
		if (!m_NewFileName[0])
			strcpy_s(m_NewFileName, "dialogs_my");
		ImGui::SetNextItemWidth(-1);
		ImGui::InputText("##newfile", m_NewFileName, sizeof(m_NewFileName), ImGuiInputTextFlags_CharsNoBlank);
		fileOk = IsIdent(m_NewFileName);
		for (const Dlg::DialogFile &f : m_Project->files)
			fileOk &= Lower(f.name) != Lower(m_NewFileName);
		Hint("gameplay\\<name>.xml. It is added to [dialogs] files of system.ltx when the dialogs are saved.");
	}
	ImGui::Dummy(ImVec2(0, 4));
	ImGui::Checkbox("Start with an answer of the character", &m_NewDialogAnswer);
	ImGui::Dummy(ImVec2(0, 8));
	const bool ok = valid && !exists && fileOk;
	ImGui::BeginDisabled(!ok);
	const bool create = ActionButton("Create", "Plus", 140.f, true) || (ok && ImGui::IsKeyPressed(ImGuiKey_Enter));
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ActionButton("Cancel", "Close", 120.f) || ImGui::IsKeyPressed(ImGuiKey_Escape))
		ImGui::CloseCurrentPopup();
	if (create && ok)
	{
		int file = m_NewDialogFile;
		if (newFile)
			file = m_Project->AddFile(m_NewFileName);
		NewDialog(id, file, m_NewDialogAnswer);
		m_NewDialogId[0] = 0;
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

void DialogIde::DrawList()
{
	if (!ImGui::Begin("Dialogs###DialogList"))
	{
		ImGui::End();
		return;
	}
	if (!m_Project)
	{
		if (m_Loader.Busy())
			IconText("Clock", "Reading the dialogs...", kDimColor);
		else
		{
			Hint("Choose the folder of the configs: gamedata\\configs of the game or of the mod.");
			if (ActionButton("Choose the folder...", "Folder", -1.f))
			{
				const std::wstring folder = PickFolder(m_Root);
				if (!folder.empty())
				{
					m_Root = folder;
					Reload();
				}
			}
		}
		ImGui::End();
		return;
	}
	const float h = ImGui::GetFrameHeight();
	ImGui::SetNextItemWidth(-(h * 2 + 8));
	ImGui::InputTextWithHint("##filter", "Search: id or words of a phrase", m_Filter, sizeof(m_Filter));
	ImGui::SameLine(0, 4);
	if (IconButton("new", "Plus", "New dialog (Ctrl+N)"))
		m_NewDialogOpen = true;
	ImGui::SameLine(0, 2);
	if (IconButton("reload", "Refresh", "Read everything again", !m_Loader.Busy()) && AskSaveAll())
		Reload();
	if (m_Project->languages.size() > 1)
	{
		ImGui::AlignTextToFramePadding();
		ImGui::TextColored(Color(kDimColor), "Texts in");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-1);
		if (ImGui::BeginCombo("##language", m_Language.c_str()))
		{
			for (const std::string &l : m_Project->languages)
				if (ImGui::Selectable(l.c_str(), l == m_Language) && l != m_Language && AskSaveAll())
				{
					m_Language = l;
					Reload();
				}
			ImGui::EndCombo();
		}
	}
	ImGui::Separator();

	// what the search finds: kept until the search or the dialogs change
	static std::string lastFilter;
	static unsigned lastVersion = 0;
	static std::set<const Dlg::Dialog *> hits;
	const std::string filter = Lower(m_Filter);
	if (filter != lastFilter || lastVersion != m_Version)
	{
		lastFilter = filter;
		lastVersion = m_Version;
		hits.clear();
		if (!filter.empty())
			for (const auto &d : m_Project->dialogs)
			{
				if (d->deleted)
					continue;
				bool hit = Lower(d->id).find(filter) != std::string::npos;
				if (!hit && filter.size() >= 3)
					for (const Dlg::Phrase &p : d->phrases)
						if (Lower(m_Project->PhraseText(p)).find(filter) != std::string::npos)
						{
							hit = true;
							break;
						}
				if (hit)
					hits.insert(d.get());
			}
	}
	ImGui::BeginChild("##dialogList");
	const Dlg::Dialog *active = Active();
	int shown = 0;
	for (int f = 0; f < int(m_Project->files.size()); ++f)
	{
		std::vector<Dlg::Dialog *> list;
		for (const auto &d : m_Project->dialogs)
			if (d->file == f && !d->deleted && (filter.empty() || hits.count(d.get())))
				list.push_back(d.get());
		if (list.empty() && !filter.empty())
			continue;
		ImGui::PushID(f);
		char head[200];
		sprintf_s(head, "%s  (%d)", m_Project->files[f].name.c_str(), int(list.size()));
		ImGuiTreeNodeFlags tf = ImGuiTreeNodeFlags_SpanAvailWidth;
		if (!filter.empty() || (active && active->file == f))
			ImGui::SetNextItemOpen(true, filter.empty() ? ImGuiCond_Once : ImGuiCond_Always);
		const bool open = ImGui::TreeNodeEx(head, tf);
		if (!m_Project->files[f].listed && ImGui::IsItemHovered())
			ImGui::SetTooltip("Not in [dialogs] files of system.ltx yet: it is added when the dialogs are saved");
		if (open)
		{
			for (Dlg::Dialog *d : list)
			{
				++shown;
				ImGui::PushID(d);
				const ImVec2 pos = ImGui::GetCursorScreenPos();
				const float lh = ImGui::GetTextLineHeight();
				if (ImGui::Selectable("##d", d == active, 0, ImVec2(0, lh)))
					OpenDialog(d);
				if (ImGui::BeginPopupContextItem("##ctx"))
				{
					if (ImGui::MenuItem("Open"))
						OpenDialog(d);
					if (ImGui::MenuItem("Duplicate"))
						DuplicateDialog(d);
					if (ImGui::MenuItem("Copy the id"))
						ImGui::SetClipboardText(d->id.c_str());
					ImGui::Separator();
					if (ImGui::MenuItem("Delete"))
						DeleteDialog(d);
					ImGui::EndPopup();
				}
				ImDrawList *draw = ImGui::GetWindowDrawList();
				auto pr = m_Problems.find(d);
				bool error = false, warning = false;
				if (pr != m_Problems.end())
					for (const Dlg::Problem &x : pr->second)
						(x.error ? error : warning) = true;
				const ImU32 dot = error ? kErrorColor : warning ? kWarnColor : 0;
				float x = pos.x + 2.f;
				if (dot)
					draw->AddCircleFilled(ImVec2(x + 3.f, pos.y + lh * .5f), 3.f, dot);
				x += 10.f;
				char count[16];
				sprintf_s(count, "%d", int(d->phrases.size()));
				const float cw = ImGui::CalcTextSize(count).x;
				const float right = pos.x + ImGui::GetContentRegionAvail().x;
				draw->PushClipRect(ImVec2(x, pos.y), ImVec2(right - cw - 10.f, pos.y + lh), true);
				draw->AddText(ImVec2(x, pos.y), (d->modified || d->added) ? Accent() : kTextColor, d->id.c_str());
				draw->PopClipRect();
				draw->AddText(ImVec2(right - cw - 2.f, pos.y), kDimColor, count);
				ImGui::PopID();
			}
			ImGui::TreePop();
		}
		ImGui::PopID();
	}
	if (!filter.empty() && !shown)
		Hint("Nothing found");
	ImGui::EndChild();
	ImGui::End();
}

// ================================================================ the inspector

void DialogIde::DrawInspector()
{
	if (!ImGui::Begin("Inspector###DialogInspector"))
	{
		ImGui::End();
		return;
	}
	Dlg::Dialog *d = Active();
	if (!d || !m_Project)
	{
		Hint("Open a dialog: what is selected in it is shown here.");
		ImGui::End();
		return;
	}
	if (m_Sel.size() == 1)
	{
		if (Dlg::Phrase *p = d->Find(*m_Sel.begin()))
			DrawPhraseInspector(d, *p);
	}
	else if (m_Sel.size() > 1)
	{
		ImGui::PushFont(ModernUI::BoldFont());
		ImGui::Text("%d phrases", int(m_Sel.size()));
		ImGui::PopFont();
		ImGui::Dummy(ImVec2(0, 6));
		if (ActionButton("Duplicate", "Copy", -1.f))
			DuplicatePhrases(d);
		if (ActionButton("Delete", "Delete", -1.f))
		{
			Capture(d, "Delete");
			DeletePhrases(d, std::set<std::string>(m_Sel));
		}
	}
	else
		DrawDialogInspector(d);
	ImGui::End();
}

void DialogIde::DrawPhraseInspector(Dlg::Dialog *d, Dlg::Phrase &p)
{
	std::map<std::string, Dlg::ESpeaker> speakers;
	Dlg::Speakers(*d, speakers);
	const Dlg::ESpeaker sp = speakers[p.id];
	const std::string pid = p.id; // p may move when phrases are added

	// ---- what it is
	ImGui::PushFont(ModernUI::BoldFont());
	ImGui::Text("Phrase #%s", p.id.c_str());
	ImGui::PopFont();
	if (sp == Dlg::kUnreached)
		Hint("No way leads here from phrase 0: link a phrase to it.");
	else if (p.id == "0")
		Hint("The first phrase. The player says it when a character has the dialog as <actor_dialog>, the character says it when it is its <start_dialog>.");
	else if (sp == Dlg::kBoth)
		Hint("One way brings it on the turn of one side, another way on the turn of the other side.");
	auto pr = m_Problems.find(d);
	if (pr != m_Problems.end())
		for (const Dlg::Problem &x : pr->second)
			if (x.phrase == p.id)
			{
				ImGui::PushTextWrapPos(0.f);
				IconText(x.error ? "Error" : "Warning", x.message.c_str(), x.error ? kErrorColor : kWarnColor);
				ImGui::PopTextWrapPos();
			}

	// ---- the text
	ImGui::Dummy(ImVec2(0, 4));
	if (ImGui::CollapsingHeader("Text", ImGuiTreeNodeFlags_DefaultOpen))
	{
		const bool same = m_EditDialogId == d->id && m_EditFor == (const void *)d && m_EditId == p.id;
		if (!same || !m_TextActive)
		{
			m_EditText = ToDisplay(m_Project->PhraseText(p));
			if (!p.text.empty() && !m_Project->Text(p.text) && IsIdent(p.text, true))
				m_EditText.clear(); // a missing string: written anew
			m_EditDialogId = d->id;
			m_EditFor = d;
			m_EditId = p.id;
		}
		if (m_FocusText)
		{
			ImGui::SetKeyboardFocusHere();
			m_FocusText = false;
		}
		const float lines = ImClamp(float(std::count(m_EditText.begin(), m_EditText.end(), '\n') + 1), 3.f, 10.f);
		const bool changed = InputMultiline("##text", m_EditText, ImVec2(-1, lines * ImGui::GetTextLineHeight() + 16.f));
		if (ImGui::IsItemActivated())
			Capture(d, "Text");
		m_TextActive = ImGui::IsItemActive();
		if (changed)
			SetPhraseText(d, p, FromDisplay(m_EditText));
		// how it looks: the field does not wrap the lines
		if (!m_EditText.empty() && ImGui::CalcTextSize(m_EditText.c_str()).x > ImGui::GetContentRegionAvail().x - 20.f)
		{
			ImGui::PushStyleColor(ImGuiCol_Text, Color(WithAlpha(kTextColor, .75f)));
			ImGui::PushTextWrapPos(0.f);
			ImGui::TextUnformatted(m_EditText.c_str());
			ImGui::PopTextWrapPos();
			ImGui::PopStyleColor();
		}
		// the string it is kept in
		static std::string idEdit;
		static const void *idFor = nullptr;
		if (idFor != (const void *)&p || !ImGui::IsAnyItemActive())
			idEdit = p.text;
		idFor = &p;
		ImGui::AlignTextToFramePadding();
		ImGui::TextColored(Color(kDimColor), "String");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-1);
		if (InputString("##sid", idEdit, "made when the text is written", ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsNoBlank) &&
			idEdit != p.text)
		{
			Capture(d, "String id");
			const std::string current = m_Project->PhraseText(p);
			if (!idEdit.empty() && !m_Project->Text(idEdit) && !current.empty())
				m_Project->SetText(idEdit, current, d->file); // the text goes along under the new id
			p.text = idEdit;
			Touch(d);
			m_EditFor = nullptr;
		}
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("The id of the string in text\\%s. Another id shows its text; a new id takes this text along (Enter).", m_Language.c_str());
		if (!p.text.empty())
		{
			auto s = m_Project->strings.find(p.text);
			if (s != m_Project->strings.end() && s->second.file >= 0 && s->second.file < int(m_Project->stringFiles.size()))
			{
				const std::string where = m_Project->stringFiles[s->second.file].name + ".xml" + (s->second.added ? "  (new)" : "");
				ImGui::TextColored(Color(kDimColor), "in text\\%s\\%s", m_Language.c_str(), where.c_str());
			}
		}
		DrawFunctionSlot(d, "Text from a script", kScriptText, d->Find(pid)->scriptText, pid);
	}
	if (!d->Find(pid))
		return;

	// ---- when it may be said
	if (ImGui::CollapsingHeader("Shown only if", ImGuiTreeNodeFlags_DefaultOpen))
	{
		DrawSlotList(d, "Script conditions", "Every function must return true", kPrecondition, d->Find(pid)->preconditions, pid);
		DrawSlotList(d, "The actor has", "Every one of these info portions", kHasInfo, d->Find(pid)->hasInfo, pid);
		DrawSlotList(d, "The actor has not", "None of these info portions", kDontHasInfo, d->Find(pid)->dontHasInfo, pid);
	}
	if (ImGui::CollapsingHeader("When said", ImGuiTreeNodeFlags_DefaultOpen))
	{
		DrawSlotList(d, "Script actions", "Run one after another", kAction, d->Find(pid)->actions, pid);
		DrawSlotList(d, "Gives the infos", "The actor gets these info portions", kGiveInfo, d->Find(pid)->giveInfo, pid);
		DrawSlotList(d, "Takes the infos", "The actor loses these info portions", kDisableInfo, d->Find(pid)->disableInfo, pid);
	}

	// ---- what comes next
	if (ImGui::CollapsingHeader("Answers", ImGuiTreeNodeFlags_DefaultOpen))
	{
		Dlg::Phrase *ph = d->Find(pid);
		Hint("The other side answers with one of them: the player picks among those which may be said, a character says the first which may be said, so the order matters. A silent answer (no text) is said by itself when all the answers are silent.");
		int remove = -1, up = -1;
		for (int i = 0; i < int(ph->next.size()); ++i)
		{
			const std::string n = ph->next[i];
			const Dlg::Phrase *q = d->Find(n);
			ImGui::PushID(i);
			const ImVec2 pos = ImGui::GetCursorScreenPos();
			const float rowH = ImGui::GetFrameHeight();
			const float w = ImGui::GetContentRegionAvail().x - (rowH + 2.f) * 3.f;
			if (ImGui::InvisibleButton("##row", ImVec2(w, rowH)) && q)
			{
				m_Sel.clear();
				m_Sel.insert(n);
				CenterOn(d, n);
			}
			ImDrawList *draw = ImGui::GetWindowDrawList();
			if (ImGui::IsItemHovered())
				draw->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + rowH), IM_COL32(255, 255, 255, 14), 5.f);
			draw->AddCircleFilled(ImVec2(pos.x + 8.f, pos.y + rowH * .5f), 4.f, q ? PhraseColor(speakers[n]) : kErrorColor);
			char num[16];
			sprintf_s(num, "%d.", i + 1);
			draw->AddText(ImVec2(pos.x + 18.f, pos.y + (rowH - ImGui::GetFontSize()) * .5f), kDimColor, num);
			const std::string text = q ? OneLine(ShownText(*q), 80) : "phrase " + n + " is not in the dialog";
			draw->PushClipRect(pos, ImVec2(pos.x + w - 4.f, pos.y + rowH), true);
			draw->AddText(ImVec2(pos.x + 40.f, pos.y + (rowH - ImGui::GetFontSize()) * .5f), q ? kTextColor : kErrorColor, ("#" + n + "  " + text).c_str());
			draw->PopClipRect();
			ImGui::SameLine(0, 2);
			if (IconButton("up", "ArrowUp", "Earlier", i > 0))
				up = i;
			ImGui::SameLine(0, 2);
			if (IconButton("down", "ArrowDown", "Later", i + 1 < int(ph->next.size())))
				up = i + 1;
			ImGui::SameLine(0, 2);
			if (IconButton("unlink", "Unlink", "Remove the link"))
				remove = i;
			ImGui::PopID();
		}
		if (up > 0)
		{
			Capture(d, "Order");
			std::swap(ph->next[up - 1], ph->next[up]);
			Touch(d);
		}
		if (remove >= 0)
		{
			Capture(d, "Unlink");
			ph->next.erase(ph->next.begin() + remove);
			Touch(d);
		}
		if (ActionButton("Add an answer", "Plus"))
		{
			Capture(d, "Add reply");
			View &v = m_Views[d];
			float y = v.pos[pid].y;
			for (const std::string &n : d->Find(pid)->next)
				if (const Dlg::Phrase *q = d->Find(n))
					y = ImMax(y, v.pos[n].y + CardHeight(*q) + kRowGap);
			Dlg::Phrase *np = AddPhrase(d, ImVec2(v.pos[pid].x + kCardWidth + kColumnGap, y), pid);
			const std::string nid = np->id;
			m_Sel.clear();
			m_Sel.insert(nid);
			m_FocusText = true;
			return;
		}
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-1);
		if (ImGui::BeginCombo("##linkto", "Link to a phrase...", ImGuiComboFlags_HeightLarge))
		{
			for (const Dlg::Phrase &q : d->phrases)
			{
				if (q.id == pid)
					continue;
				const Dlg::Phrase *cur = d->Find(pid);
				if (std::find(cur->next.begin(), cur->next.end(), q.id) != cur->next.end())
					continue;
				const std::string label = "#" + q.id + "  " + OneLine(ShownText(q), 60);
				if (ImGui::Selectable(label.c_str()))
				{
					Capture(d, "Link");
					Link(d, pid, q.id);
				}
			}
			ImGui::EndCombo();
		}
		bool final = d->Find(pid)->isFinal;
		if (ImGui::Checkbox("The dialog ends after it", &final))
		{
			Capture(d, "Final");
			d->Find(pid)->isFinal = final;
			Touch(d);
		}
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("<is_final>: the dialog window closes after this phrase even when it has answers");
	}
}

void DialogIde::DrawDialogInspector(Dlg::Dialog *d)
{
	ImGui::PushFont(ModernUI::BoldFont());
	ImGui::TextUnformatted(d->id.c_str());
	ImGui::PopFont();
	if (d->file >= 0 && d->file < int(m_Project->files.size()))
		ImGui::TextColored(Color(kDimColor), "gameplay\\%s.xml%s", m_Project->files[d->file].name.c_str(), d->added ? "  (new)" : "");
	Hint("Click a phrase on the canvas to edit it.");
	ImGui::Dummy(ImVec2(0, 4));

	if (ImGui::CollapsingHeader("Dialog", ImGuiTreeNodeFlags_DefaultOpen))
	{
		static std::string idEdit, priorityEdit;
		static const void *editFor = nullptr;
		if (editFor != d || !ImGui::IsAnyItemActive())
		{
			idEdit = d->id;
			priorityEdit = d->priority;
		}
		editFor = d;
		ImGui::AlignTextToFramePadding();
		ImGui::TextColored(Color(kDimColor), "ID      ");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-1);
		if (InputString("##did", idEdit, nullptr, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsNoBlank))
			RenameDialog(d, idEdit);
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("Enter renames the dialog. The characters which have it name it by its id.");
		ImGui::AlignTextToFramePadding();
		ImGui::TextColored(Color(kDimColor), "Priority");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-1);
		if (InputString("##prio", priorityEdit, "0", ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsDecimal) &&
			priorityEdit != d->priority)
		{
			Capture(d, "Priority");
			d->priority = priorityEdit;
			Touch(d);
		}
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("The place of the dialog in the list of the topics: the higher, the earlier");
	}
	if (ImGui::CollapsingHeader("Available only if", ImGuiTreeNodeFlags_DefaultOpen))
	{
		DrawSlotList(d, "Script conditions", "Every function must return true", kPrecondition, d->preconditions, std::string());
		DrawSlotList(d, "The actor has", "Every one of these info portions", kHasInfo, d->hasInfo, std::string());
		DrawSlotList(d, "The actor has not", "None of these info portions", kDontHasInfo, d->dontHasInfo, std::string());
		DrawFunctionSlot(d, "Init function", kInitFunc, d->initFunc, std::string());
	}
	if (ImGui::CollapsingHeader("Spoken by", ImGuiTreeNodeFlags_DefaultOpen))
	{
		auto users = m_Project->users.find(d->id);
		if (users == m_Project->users.end() || users->second.empty())
		{
			Hint("No character has this dialog yet. Give it to one in gameplay\\character_desc_*.xml:");
			const std::string line = "<actor_dialog>" + d->id + "</actor_dialog>";
			ImGui::PushFont(ModernUI::MonoFont());
			ImGui::TextColored(Color(kFuncColor), "%s", line.c_str());
			ImGui::PopFont();
			if (ActionButton("Copy the line", "Copy"))
				ImGui::SetClipboardText(line.c_str());
		}
		else
			for (const Dlg::CharacterUse &u : users->second)
			{
				const std::string *name = m_Project->Text(u.name);
				ImGui::TextColored(Color(kNpcColor), "%s", name ? name->c_str() : u.character.c_str());
				ImGui::SameLine();
				ImGui::TextColored(Color(kDimColor), "%s  |  %s:%d%s", u.character.c_str(), u.file.c_str(), u.line + 1, u.start ? "  |  starts it" : "");
			}
	}
	ImGui::Dummy(ImVec2(0, 4));
	ImGui::TextColored(Color(kDimColor), "%d phrases", int(d->phrases.size()));
	ImGui::Dummy(ImVec2(0, 6));
	if (ActionButton("Duplicate the dialog", "Copy"))
		DuplicateDialog(d);
	ImGui::SameLine();
	if (ActionButton("Delete", "Delete"))
		DeleteDialog(d);
}

// ================================================================ the bindings

bool DialogIde::FunctionKnown(const std::string &name, const ScriptProject::File **fileOut, const ScriptProject::Symbol **symbolOut) const
{
	if (!m_Scripts)
		return false;
	const size_t dot = name.rfind('.');
	if (dot == std::string::npos)
		return false;
	const ScriptProject::File *file = m_Scripts->FindModule(name.substr(0, dot));
	if (!file)
		return false;
	if (fileOut)
		*fileOut = file;
	const std::string func = name.substr(dot + 1);
	for (const ScriptProject::Symbol &s : file->symbols)
		if (s.kind == ScriptProject::Symbol::kFunction && s.name == func && s.owner.empty())
		{
			if (symbolOut)
				*symbolOut = &s;
			return true;
		}
	return file->globals.count(func) > 0;
}

const std::vector<std::string> &DialogIde::FileLines(const std::wstring &path)
{
	auto it = m_FileLines.find(path);
	if (it != m_FileLines.end())
		return it->second;
	std::vector<std::string> &lines = m_FileLines[path];
	std::string text;
	ScriptProject::Encoding e;
	if (ScriptProject::ReadText(path, text, e))
	{
		std::istringstream in(text);
		std::string line;
		while (std::getline(in, line))
		{
			if (!line.empty() && line.back() == '\r')
				line.pop_back();
			lines.push_back(line);
		}
	}
	return lines;
}

void DialogIde::DrawFunctionTip(const std::string &name)
{
	const ScriptProject::File *file = nullptr;
	const ScriptProject::Symbol *symbol = nullptr;
	const bool known = FunctionKnown(name, &file, &symbol);
	ImGui::PushFont(ModernUI::MonoFont());
	ImGui::TextColored(Color(known ? kFuncColor : kWarnColor), "%s%s", name.c_str(), symbol ? symbol->params.c_str() : "");
	ImGui::PopFont();
	if (!m_Scripts)
	{
		ImGui::TextColored(Color(kDimColor), "The scripts are being read");
		return;
	}
	if (!file)
	{
		ImGui::TextColored(Color(kWarnColor), "There is no such script");
		return;
	}
	if (!symbol)
	{
		ImGui::TextColored(Color(known ? kDimColor : kWarnColor), known ? "%s.script: not a plain function" : "%s.script has no such function",
			file->module.c_str());
		return;
	}
	ImGui::TextColored(Color(kDimColor), "%s:%d   |   click to open it", file->relative.c_str(), symbol->line + 1);
	ImGui::Separator();
	const std::vector<std::string> &lines = FileLines(file->path);
	ImGui::PushFont(ModernUI::MonoFont());
	for (int i = symbol->line; i < int(lines.size()) && i < symbol->line + 14; ++i)
	{
		std::string l = lines[i];
		for (char &c : l)
			if (c == '\t')
				c = ' ';
		ImGui::TextColored(Color(i == symbol->line ? kTextColor : WithAlpha(kTextColor, .7f)), "%s", l.c_str());
		if (i > symbol->line && l.compare(0, 3, "end") == 0)
			break;
	}
	ImGui::PopFont();
}

void DialogIde::DrawInfoTip(const std::string &info)
{
	ImGui::PushFont(ModernUI::MonoFont());
	ImGui::TextColored(Color(kInfoColor), "%s", info.c_str());
	ImGui::PopFont();
	// where the dialogs give it and check it
	int shown = 0, gives = 0, checks = 0;
	for (const auto &d : m_Project->dialogs)
	{
		if (d->deleted)
			continue;
		for (const Dlg::Phrase &p : d->phrases)
		{
			const bool give = std::find(p.giveInfo.begin(), p.giveInfo.end(), info) != p.giveInfo.end();
			const bool check = std::find(p.hasInfo.begin(), p.hasInfo.end(), info) != p.hasInfo.end() ||
							   std::find(p.dontHasInfo.begin(), p.dontHasInfo.end(), info) != p.dontHasInfo.end();
			gives += give;
			checks += check;
			if (give && shown++ < 6)
				ImGui::TextColored(Color(kDimColor), "given by %s #%s", d->id.c_str(), p.id.c_str());
		}
	}
	ImGui::TextColored(Color(kDimColor), "%d phrases give it, %d check it%s", gives, checks,
		m_Project->infos.count(info) ? "" : "  |  not known anywhere else");
}

void DialogIde::OpenFunction(const std::string &name)
{
	const ScriptProject::File *file = nullptr;
	const ScriptProject::Symbol *symbol = nullptr;
	FunctionKnown(name, &file, &symbol);
	if (!file)
	{
		ELog.Msg(mtError, "Dialog Editor: there is no script for %s", name.c_str());
		return;
	}
	ScriptIde::RequestOpen(file->path, symbol ? symbol->line : 0);
	Workspaces::Activate("script");
}

std::string DialogIde::DefaultModule(Dlg::Dialog *dialog) const
{
	// the script the dialogs of this file use the most
	std::map<std::string, int> votes;
	const auto vote = [&](const std::string &f) {
		const size_t dot = f.rfind('.');
		if (dot != std::string::npos)
			++votes[f.substr(0, dot)];
	};
	for (const auto &d : m_Project->dialogs)
		if (d->file == dialog->file && !d->deleted)
		{
			for (const std::string &f : d->preconditions)
				vote(f);
			for (const Dlg::Phrase &p : d->phrases)
			{
				for (const std::string &f : p.preconditions)
					vote(f);
				for (const std::string &f : p.actions)
					vote(f);
			}
		}
	std::string best;
	int count = 0;
	for (const auto &v : votes)
		if (v.second > count && (!m_Scripts || m_Scripts->FindModule(v.first)))
			best = v.first, count = v.second;
	if (!best.empty())
		return best;
	if (m_Scripts && m_Scripts->FindModule("dialogs"))
		return "dialogs";
	return "dialogs";
}

std::string DialogIde::SuggestFunctionName(Dlg::Dialog *dialog, ESlot slot, const std::string &phraseId) const
{
	static const char *suffix[] = {"precond", "", "", "action", "", "", "text", "init"};
	std::string base = dialog->id + (phraseId.empty() ? "" : "_" + phraseId) + "_" + suffix[slot];
	return base;
}

bool DialogIde::CreateFunction(const std::string &module, const std::string &name, ESlot slot, const std::string &dialogId, bool open)
{
	if (!IsIdent(module) || !IsIdent(name))
	{
		ELog.DlgMsg(mtError, mbOK, "'%s.%s' can't be a function: letters, digits and _ only", module.c_str(), name.c_str());
		return false;
	}
	std::wstring root = m_Root;
	while (!root.empty() && (root.back() == L'\\' || root.back() == L'/'))
		root.pop_back();
	const std::wstring scripts = ScriptProject::Folder(root) + L"\\scripts";
	std::wstring path = scripts + L"\\" + Widen(module) + L".script";
	if (m_Scripts)
		if (const ScriptProject::File *f = m_Scripts->FindModule(module))
			path = f->path;
	std::string text;
	ScriptProject::Encoding encoding;
	const bool exists = ScriptProject::Exists(path);
	if (exists && !ScriptProject::ReadText(path, text, encoding))
	{
		ELog.DlgMsg(mtError, mbOK, "Can't read %s", Narrow(path).c_str());
		return false;
	}
	const std::string nl = encoding.crlf ? "\r\n" : "\n";
	std::string stub;
	switch (slot)
	{
	case kPrecondition:
		stub = "-- A condition of the dialog " + dialogId + ": the phrase is shown when it returns true" + nl +
			   "function " + name + "(first_speaker, second_speaker, dialog_id, phrase_id)" + nl + "\treturn true" + nl + "end";
		break;
	case kAction:
		stub = "-- An action of the dialog " + dialogId + ": runs when the phrase is said" + nl + "function " + name +
			   "(first_speaker, second_speaker, dialog_id, phrase_id)" + nl + "\t" + nl + "end";
		break;
	case kScriptText:
		stub = "-- The text of a phrase of the dialog " + dialogId + ": returns the id of a string" + nl + "function " + name +
			   "(first_speaker, second_speaker, dialog_id, phrase_id)" + nl + "\treturn \"" + dialogId + "_text\"" + nl + "end";
		break;
	default:
		stub = "-- The init function of the dialog " + dialogId + nl + "-- dialog:AddPhrase(text_id, phrase_id, prev_phrase_id, -10000)" + nl +
			   "function " + name + "(dialog)" + nl + "\t" + nl + "end";
		break;
	}
	while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ' || text.back() == '\t'))
		text.pop_back();
	if (!text.empty())
		text += nl + nl;
	const int line = int(std::count(text.begin(), text.end(), '\n')) + 1; // the line of "function", under the comment
	text += stub + nl;
	if (!ScriptProject::WriteText(path, text, encoding))
	{
		ELog.DlgMsg(mtError, mbOK, "Can't write %s", Narrow(path).c_str());
		return false;
	}
	ELog.Msg(mtInformation, "Dialog Editor: %s.%s is added to %s", module.c_str(), name.c_str(), Narrow(path).c_str());
	m_FileLines.erase(path);
	m_ScriptIndexer.Start(scripts);
	if (open)
	{
		ScriptIde::RequestOpen(path, line);
		Workspaces::Activate("script");
	}
	return true;
}

bool DialogIde::DrawPicker(Dlg::Dialog *d, ESlot slot, const std::string &phraseId, std::string &picked)
{
	const bool function = IsFunctionSlot(slot);
	if (ImGui::IsWindowAppearing())
	{
		m_PickFilter[0] = 0;
		m_PickIndex = 0;
		m_PickFocus = true;
		g_PickNew = false;
		m_NewModule = DefaultModule(d);
		strncpy_s(m_NewName, SuggestFunctionName(d, slot, phraseId).c_str(), _TRUNCATE);
	}
	ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 420.f);
	Hint(SlotHelp(slot));
	ImGui::PopTextWrapPos();
	if (function)
	{
		// pick one of the scripts or make a new one
		if (ImGui::RadioButton("Pick a function", !g_PickNew))
			g_PickNew = false;
		ImGui::SameLine();
		if (ImGui::RadioButton("Make a new one", g_PickNew))
			g_PickNew = true;
	}
	if (function && g_PickNew)
	{
		SectionCaption("SCRIPT");
		ImGui::SetNextItemWidth(420.f);
		InputString("##module", m_NewModule, "the name of the script, without .script", ImGuiInputTextFlags_CharsNoBlank);
		const bool moduleExists = m_Scripts && m_Scripts->FindModule(m_NewModule);
		if (ImGui::IsItemActive() && m_Scripts && !m_NewModule.empty())
		{
			// the scripts with such a name
			int shown = 0;
			ImGui::BeginChild("##modules", ImVec2(420.f, ImGui::GetTextLineHeightWithSpacing() * 6.f), true);
			for (const ScriptProject::File &f : m_Scripts->files)
				if (Score(f.module, m_NewModule) >= 150 && shown++ < 30)
					if (ImGui::Selectable(f.module.c_str()))
						m_NewModule = f.module;
			ImGui::EndChild();
		}
		ImGui::TextColored(Color(moduleExists ? kDimColor : kWarnColor), moduleExists ? "The function goes to the end of %s.script" : "A new script: %s.script",
			m_NewModule.c_str());
		SectionCaption("FUNCTION");
		ImGui::SetNextItemWidth(420.f);
		ImGui::InputText("##fname", m_NewName, sizeof(m_NewName), ImGuiInputTextFlags_CharsNoBlank);
		const std::string full = m_NewModule + "." + m_NewName;
		const bool exists = FunctionKnown(full);
		if (exists)
			ImGui::TextColored(Color(kWarnColor), "%s exists already: it is bound as it is", full.c_str());
		ImGui::Checkbox("Open it in the Script Editor", &m_NewOpen);
		ImGui::Dummy(ImVec2(0, 4));
		const bool ok = IsIdent(m_NewModule) && IsIdent(m_NewName);
		ImGui::BeginDisabled(!ok);
		if (ActionButton(exists ? "Bind it" : "Make it and bind it", "Plus", 420.f, true))
		{
			if (exists || CreateFunction(m_NewModule, m_NewName, slot, d->id, m_NewOpen))
			{
				picked = full;
				ImGui::EndDisabled();
				return true;
			}
		}
		ImGui::EndDisabled();
		return false;
	}

	// ---- the search
	if (m_PickFocus)
	{
		ImGui::SetKeyboardFocusHere();
		m_PickFocus = false;
	}
	ImGui::SetNextItemWidth(420.f);
	const bool enter = ImGui::InputTextWithHint("##pick", function ? "Search: script.function" : "Search the info portions", m_PickFilter,
		sizeof(m_PickFilter), ImGuiInputTextFlags_EnterReturnsTrue);
	const std::string typed = m_PickFilter;
	struct Item
	{
		std::string name, params, where;
		int score;
	};
	std::vector<Item> items;
	if (function)
	{
		if (m_Scripts)
			for (const ScriptProject::File &f : m_Scripts->files)
				for (const ScriptProject::Symbol &s : f.symbols)
				{
					if (s.kind != ScriptProject::Symbol::kFunction || !s.owner.empty())
						continue;
					const std::string name = f.module + "." + s.name;
					const int score = Score(name, typed);
					if (score)
						items.push_back(Item{name, s.params, f.relative, score});
				}
	}
	else
		for (const std::string &info : m_Project->infos)
		{
			const int score = Score(info, typed);
			if (score)
				items.push_back(Item{info, std::string(), std::string(), score});
		}
	std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) { return a.score != b.score ? a.score > b.score : a.name < b.name; });
	if (items.size() > 300)
		items.resize(300);
	// what is typed may be used as it is
	const bool exact = std::any_of(items.begin(), items.end(), [&](const Item &i) { return i.name == typed; });
	if (!typed.empty() && !exact && IsIdent(typed, function))
		items.insert(items.begin(), Item{typed, std::string(), function ? "as typed" : "a new info portion", 0});
	const int count = int(items.size());
	if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
		m_PickIndex = ImMin(count - 1, m_PickIndex + 1);
	if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
		m_PickIndex = ImMax(0, m_PickIndex - 1);
	m_PickIndex = ImClamp(m_PickIndex, 0, ImMax(0, count - 1));
	if (function && !m_Scripts)
		Hint("The scripts are being read...");
	ImGui::BeginChild("##picklist", ImVec2(420.f, ImGui::GetTextLineHeightWithSpacing() * 12.f), true);
	ImGuiListClipper clipper;
	clipper.Begin(count);
	bool chosen = false;
	while (clipper.Step())
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
		{
			const Item &it = items[i];
			ImGui::PushID(i);
			const ImVec2 pos = ImGui::GetCursorScreenPos();
			if (ImGui::Selectable("##it", i == m_PickIndex))
			{
				picked = it.name;
				chosen = true;
			}
			if (i == m_PickIndex && (ImGui::IsKeyPressed(ImGuiKey_DownArrow) || ImGui::IsKeyPressed(ImGuiKey_UpArrow)))
				ImGui::SetScrollHereY();
			if (ImGui::IsItemHovered() && function && FunctionKnown(it.name))
			{
				ImGui::BeginTooltip();
				DrawFunctionTip(it.name);
				ImGui::EndTooltip();
			}
			ImDrawList *draw = ImGui::GetWindowDrawList();
			ImFont *mono = ModernUI::MonoFont();
			const float fs = ImGui::GetFontSize();
			const size_t dot = it.name.rfind('.');
			float x = pos.x + 4.f;
			if (function && dot != std::string::npos)
			{
				const std::string mod = it.name.substr(0, dot + 1);
				draw->AddText(mono, fs, ImVec2(x, pos.y), kDimColor, mod.c_str());
				x += mono->CalcTextSizeA(fs, FLT_MAX, 0.f, mod.c_str()).x;
				draw->AddText(mono, fs, ImVec2(x, pos.y), kFuncColor, it.name.c_str() + dot + 1);
				x += mono->CalcTextSizeA(fs, FLT_MAX, 0.f, it.name.c_str() + dot + 1).x;
				draw->AddText(mono, fs, ImVec2(x, pos.y), kDimColor, it.params.c_str());
			}
			else
				draw->AddText(mono, fs, ImVec2(x, pos.y), function ? kFuncColor : kInfoColor, it.name.c_str());
			if (!it.where.empty() && it.score == 0)
			{
				const float w = ImGui::CalcTextSize(it.where.c_str()).x;
				draw->AddText(ImVec2(pos.x + ImGui::GetContentRegionAvail().x - w, pos.y), kWarnColor, it.where.c_str());
			}
			ImGui::PopID();
		}
	ImGui::EndChild();
	if (enter && count > 0)
	{
		picked = items[m_PickIndex].name;
		chosen = true;
	}
	if (!count)
		Hint(function ? "No function: make a new one above" : "No info portion with such a name");
	return chosen;
}

bool DialogIde::DrawSlotList(Dlg::Dialog *d, const char *title, const char *hint, ESlot slot, std::vector<std::string> &items, const std::string &phraseId)
{
	const bool function = IsFunctionSlot(slot);
	ImGui::PushID(slot);
	ImGui::PushID(title);
	ImGui::TextColored(Color(kDimColor), "%s", title);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s\n%s", hint, SlotHelp(slot));
	bool changed = false;
	int remove = -1;
	const std::string dialogId = d->id;
	for (int i = 0; i < int(items.size()); ++i)
	{
		const std::string value = items[i];
		ImGui::PushID(i);
		const float rowH = ImGui::GetFrameHeight();
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const float w = ImGui::GetContentRegionAvail().x - (rowH + 2.f) * 2.f;
		const bool clicked = ImGui::InvisibleButton("##chip", ImVec2(w, rowH));
		const bool hovered = ImGui::IsItemHovered();
		const bool known = function ? FunctionKnown(value) : m_Project->infos.count(value) > 0;
		const ImU32 color = function ? (known || !m_Scripts ? kFuncColor : kWarnColor) : kInfoColor;
		ImDrawList *draw = ImGui::GetWindowDrawList();
		draw->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + rowH), hovered ? WithAlpha(color, .2f) : WithAlpha(color, .1f), 6.f);
		const float is = rowH * .55f;
		ModernUI::DrawPath(ModernUI::IconPath(function ? "Script" : "Info"), ImVec2(pos.x + 6.f, pos.y + (rowH - is) * .5f), is, color, draw);
		draw->PushClipRect(pos, ImVec2(pos.x + w - 4.f, pos.y + rowH), true);
		draw->AddText(ModernUI::MonoFont(), ImGui::GetFontSize(), ImVec2(pos.x + 12.f + is, pos.y + (rowH - ImGui::GetFontSize()) * .5f), color,
			value.c_str());
		draw->PopClipRect();
		if (hovered)
		{
			ImGui::BeginTooltip();
			if (function)
				DrawFunctionTip(value);
			else
				DrawInfoTip(value);
			ImGui::EndTooltip();
		}
		if (clicked && function && known)
			OpenFunction(value);
		ImGui::SameLine(0, 2);
		if (function && !known && m_Scripts)
		{
			// a name nobody wrote yet: it can be made right away
			if (IconButton("make", "Plus", "Make this function in its script and open it", true, false, kWarnColor))
			{
				const size_t dot = value.rfind('.');
				if (dot != std::string::npos)
					CreateFunction(value.substr(0, dot), value.substr(dot + 1), slot, dialogId, true);
			}
		}
		else if (IconButton("open", function ? "Script" : "Search", function ? "Open in the Script Editor" : "Copy the id", function ? known : true))
		{
			if (function)
				OpenFunction(value);
			else
				ImGui::SetClipboardText(value.c_str());
		}
		ImGui::SameLine(0, 2);
		if (IconButton("remove", "Close", "Remove"))
			remove = i;
		ImGui::PopID();
	}
	if (remove >= 0)
	{
		Capture(d, "Remove");
		items.erase(items.begin() + remove);
		Touch(d);
		changed = true;
	}
	// the new one
	if (ImGui::Button(function ? "+ function" : "+ info", ImVec2(0, 0)))
		ImGui::OpenPopup("##picker");
	ImGui::SetNextWindowSize(ImVec2(440.f, 0.f));
	if (ImGui::BeginPopup("##picker"))
	{
		std::string picked;
		if (DrawPicker(d, slot, phraseId, picked) && !picked.empty())
		{
			if (std::find(items.begin(), items.end(), picked) == items.end())
			{
				Capture(d, "Bind");
				items.push_back(picked);
				Touch(d);
				changed = true;
			}
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	ImGui::Dummy(ImVec2(0, 4));
	ImGui::PopID();
	ImGui::PopID();
	return changed;
}

bool DialogIde::DrawFunctionSlot(Dlg::Dialog *d, const char *label, ESlot slot, std::string &value, const std::string &phraseId)
{
	ImGui::PushID(label);
	ImGui::TextColored(Color(kDimColor), "%s", label);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", SlotHelp(slot));
	bool changed = false;
	if (!value.empty())
	{
		// a list of one: the same rows as the others
		std::vector<std::string> one(1, value);
		const size_t before = one.size();
		ImGui::PushID("one");
		const float rowH = ImGui::GetFrameHeight();
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const float w = ImGui::GetContentRegionAvail().x - (rowH + 2.f) * 2.f;
		const bool clicked = ImGui::InvisibleButton("##chip", ImVec2(w, rowH));
		const bool hovered = ImGui::IsItemHovered();
		const bool known = FunctionKnown(value);
		const ImU32 color = known || !m_Scripts ? kFuncColor : kWarnColor;
		ImDrawList *draw = ImGui::GetWindowDrawList();
		draw->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + rowH), hovered ? WithAlpha(color, .2f) : WithAlpha(color, .1f), 6.f);
		const float is = rowH * .55f;
		ModernUI::DrawPath(ModernUI::IconPath("Script"), ImVec2(pos.x + 6.f, pos.y + (rowH - is) * .5f), is, color, draw);
		draw->AddText(ModernUI::MonoFont(), ImGui::GetFontSize(), ImVec2(pos.x + 12.f + is, pos.y + (rowH - ImGui::GetFontSize()) * .5f), color,
			value.c_str());
		if (hovered)
		{
			ImGui::BeginTooltip();
			DrawFunctionTip(value);
			ImGui::EndTooltip();
		}
		if (clicked && known)
			OpenFunction(value);
		ImGui::SameLine(0, 2);
		if (!known && m_Scripts)
		{
			if (IconButton("make", "Plus", "Make this function in its script and open it", true, false, kWarnColor))
			{
				const size_t dot = value.rfind('.');
				if (dot != std::string::npos)
					CreateFunction(value.substr(0, dot), value.substr(dot + 1), slot, d->id, true);
			}
		}
		else if (IconButton("open", "Script", "Open in the Script Editor", known))
			OpenFunction(value);
		ImGui::SameLine(0, 2);
		if (IconButton("remove", "Close", "Remove"))
		{
			Capture(d, "Remove");
			value.clear();
			Touch(d);
			changed = true;
		}
		ImGui::PopID();
		(void)before;
	}
	else if (ImGui::Button("+ function"))
		ImGui::OpenPopup("##picker");
	ImGui::SetNextWindowSize(ImVec2(440.f, 0.f));
	if (ImGui::BeginPopup("##picker"))
	{
		std::string picked;
		if (DrawPicker(d, slot, phraseId, picked) && !picked.empty())
		{
			Capture(d, "Bind");
			value = picked;
			Touch(d);
			changed = true;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	ImGui::Dummy(ImVec2(0, 4));
	ImGui::PopID();
	return changed;
}

// ================================================================ the problems

void DialogIde::DrawProblems()
{
	char title[64];
	sprintf_s(title, m_ProblemCount ? "Problems (%d)###DialogProblems" : "Problems###DialogProblems", m_ProblemCount);
	if (!ImGui::Begin(title))
	{
		ImGui::End();
		return;
	}
	if (!m_Project)
	{
		ImGui::End();
		return;
	}
	ImGui::Checkbox("Every dialog", &m_ProblemsAll);
	ImGui::SameLine();
	ImGui::TextColored(Color(kDimColor), m_ProblemsAll ? "%d errors, %d warnings in all the dialogs" : "the open dialogs only", m_ErrorCount,
		m_ProblemCount - m_ErrorCount);
	ImGui::Separator();
	ImGui::BeginChild("##problems");
	struct Row
	{
		Dlg::Dialog *dialog;
		const Dlg::Problem *problem;
	};
	std::vector<Row> rows;
	for (auto &x : m_Problems)
	{
		if (!m_ProblemsAll && std::find(m_Open.begin(), m_Open.end(), x.first) == m_Open.end())
			continue;
		for (const Dlg::Problem &p : x.second)
			rows.push_back(Row{x.first, &p});
	}
	std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) { return a.problem->error > b.problem->error; });
	if (rows.empty())
		IconText("Check", m_ProblemsAll ? "No problems in the dialogs" : "No problems in the open dialogs", kOkColor);
	ImGuiListClipper clipper;
	clipper.Begin(int(rows.size()));
	while (clipper.Step())
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
		{
			const Row &r = rows[i];
			ImGui::PushID(i);
			const ImVec2 pos = ImGui::GetCursorScreenPos();
			const float h = ImGui::GetTextLineHeight();
			if (ImGui::Selectable("##p", false, 0, ImVec2(0, h)))
				OpenDialog(r.dialog, r.problem->phrase);
			ModernUI::DrawPath(ModernUI::IconPath(r.problem->error ? "Error" : "Warning"), pos, h, r.problem->error ? kErrorColor : kWarnColor);
			ImGui::SameLine(0, 0);
			ImGui::SetCursorScreenPos(ImVec2(pos.x + h + 6.f, pos.y));
			ImGui::TextColored(Color(kDimColor), "%s%s%s", r.dialog->id.c_str(), r.problem->phrase.empty() ? "" : " #", r.problem->phrase.c_str());
			ImGui::SameLine();
			ImGui::TextUnformatted(r.problem->message.c_str());
			ImGui::PopID();
		}
	ImGui::EndChild();
	ImGui::End();
}

// ================================================================ the preview

void DialogIde::PreviewRestart()
{
	m_PreviewDialog = Active();
	m_PreviewSaid.clear();
	m_PreviewInfos = m_PreviewStartInfos;
	if (m_PreviewDialog && m_PreviewDialog->Find("0"))
		PreviewSay("0");
	m_PreviewScroll = true;
}

bool DialogIde::PreviewAvailable(const Dlg::Phrase &p, std::string *why) const
{
	for (const std::string &i : p.hasInfo)
		if (!m_PreviewInfos.count(i))
		{
			if (why)
				*why = "the actor has not " + i;
			return false;
		}
	for (const std::string &i : p.dontHasInfo)
		if (m_PreviewInfos.count(i))
		{
			if (why)
				*why = "the actor has " + i;
			return false;
		}
	for (const std::string &f : p.preconditions)
	{
		auto it = m_PreviewFunctions.find(f);
		if (it != m_PreviewFunctions.end() && !it->second)
		{
			if (why)
				*why = f + " returns false";
			return false;
		}
	}
	return true;
}

void DialogIde::PreviewSay(const std::string &id)
{
	Dlg::Dialog *d = m_PreviewDialog;
	const Dlg::Phrase *p = d ? d->Find(id) : nullptr;
	if (!p)
		return;
	m_PreviewSaid.push_back(id);
	for (const std::string &i : p->giveInfo)
		m_PreviewInfos.insert(i);
	for (const std::string &i : p->disableInfo)
		m_PreviewInfos.erase(i);
	m_PreviewScroll = true;
	if (p->isFinal || m_PreviewSaid.size() > 200)
		return;
	// after the actor the character answers by itself: the first answer which may be said
	if (PreviewByActor(m_PreviewSaid.size() - 1))
	{
		for (const std::string &n : p->next)
			if (const Dlg::Phrase *q = d->Find(n))
				if (PreviewAvailable(*q, nullptr))
				{
					PreviewSay(n);
					return;
				}
		return;
	}
	// the player's turn: when every answer that may be said is silent (no text), the game says one by itself
	const Dlg::Phrase *first = nullptr;
	for (const std::string &n : p->next)
		if (const Dlg::Phrase *q = d->Find(n))
			if (PreviewAvailable(*q, nullptr))
			{
				if (!Silent(*q))
					return;
				if (!first)
					first = q;
			}
	if (first)
		PreviewSay(first->id);
}

bool DialogIde::PreviewByActor(size_t index) const
{
	const bool npcFirst = m_PreviewDialog && m_PreviewDialog->npcFirst;
	return (index % 2 == 0) != npcFirst;
}

bool DialogIde::Silent(const Dlg::Phrase &p) { return p.text.empty() && p.scriptText.empty(); }

void DialogIde::DrawPreview()
{
	if (m_PreviewFocus)
	{
		ImGui::SetNextWindowFocus();
		m_PreviewFocus = false;
	}
	if (!ImGui::Begin("Preview###DialogPreview"))
	{
		ImGui::End();
		return;
	}
	Dlg::Dialog *d = m_PreviewDialog;
	if (!d || d->deleted)
	{
		Hint("Play a dialog to see it as the player will: F5, or the button on the canvas.");
		if (Active() && ActionButton("Play", "Chat"))
			PreviewRestart();
		ImGui::End();
		return;
	}
	// ---- the conditions to play with
	if (ActionButton("Again", "Refresh"))
		PreviewRestart();
	ImGui::SameLine();
	ImGui::PushFont(ModernUI::BoldFont());
	ImGui::TextUnformatted(d->id.c_str());
	ImGui::PopFont();
	ImGui::SameLine();
	ImGui::Checkbox("Show what can't be said", &m_PreviewShowHidden);
	{
		// the same dialog may be begun by either side: the player picks it (<actor_dialog>) or the character starts it (<start_dialog>)
		ImGui::AlignTextToFramePadding();
		ImGui::TextColored(Color(kDimColor), "Begins");
		ImGui::SameLine();
		int starter = d->npcFirst ? 1 : 0;
		bool set = ImGui::RadioButton("the player (actor_dialog)", &starter, 0);
		ImGui::SameLine();
		set |= ImGui::RadioButton("the character (start_dialog)", &starter, 1);
		if (set && (starter == 1) != d->npcFirst)
		{
			d->npcFirst = starter == 1;
			if (d->npcFirst == d->npcFirstAuto)
				m_Starters.erase(d->id);
			else
				m_Starters[d->id] = d->npcFirst;
			SaveSettings();
			PreviewRestart();
		}
	}
	std::set<std::string> infos, functions;
	for (const Dlg::Phrase &p : d->phrases)
	{
		infos.insert(p.hasInfo.begin(), p.hasInfo.end());
		infos.insert(p.dontHasInfo.begin(), p.dontHasInfo.end());
		functions.insert(p.preconditions.begin(), p.preconditions.end());
	}
	if (!infos.empty() || !functions.empty())
	{
		if (ImGui::TreeNodeEx("What the game says", ImGuiTreeNodeFlags_SpanAvailWidth))
		{
			for (const std::string &f : functions)
			{
				bool pass = m_PreviewFunctions.count(f) ? m_PreviewFunctions[f] : true;
				if (ImGui::Checkbox((f + " returns true").c_str(), &pass))
				{
					m_PreviewFunctions[f] = pass;
					PreviewRestart();
				}
			}
			for (const std::string &i : infos)
			{
				bool has = m_PreviewStartInfos.count(i) > 0;
				if (ImGui::Checkbox(("the actor has " + i).c_str(), &has))
				{
					if (has)
						m_PreviewStartInfos.insert(i);
					else
						m_PreviewStartInfos.erase(i);
					PreviewRestart();
				}
			}
			ImGui::TreePop();
		}
	}
	ImGui::Separator();

	// ---- the talk
	ImGui::BeginChild("##talk");
	const float width = ImGui::GetContentRegionAvail().x;
	ImDrawList *draw = ImGui::GetWindowDrawList();
	for (size_t i = 0; i < m_PreviewSaid.size(); ++i)
	{
		const Dlg::Phrase *p = d->Find(m_PreviewSaid[i]);
		if (!p)
			continue;
		const bool actor = PreviewByActor(i);
		if (Silent(*p))
		{
			// the game does not show it: only where the talk went
			ImGui::PushID(int(i));
			const ImVec2 at = ImGui::GetCursorScreenPos();
			char line[96];
			sprintf_s(line, "%s #%s: a silent phrase, not shown in the game", actor ? "actor" : "character", p->id.c_str());
			const ImVec2 ts = ImGui::CalcTextSize(line);
			const float lx = actor ? at.x + width - ts.x - 8.f : at.x + 8.f;
			ImGui::SetCursorScreenPos(ImVec2(lx, at.y));
			if (ImGui::InvisibleButton("##silent", ts))
				OpenDialog(d, p->id);
			draw->AddText(ImVec2(lx, at.y), WithAlpha(actor ? kActorColor : kNpcColor, ImGui::IsItemHovered() ? .9f : .55f), line);
			ImGui::PopID();
			ImGui::Dummy(ImVec2(0, 4));
			continue;
		}
		const std::string text = ToDisplay(ShownText(*p));
		const float wrap = width * .72f;
		const ImVec2 ts = ImGui::CalcTextSize(text.c_str(), nullptr, false, wrap - 24.f);
		const float bw = ImMin(wrap, ts.x + 24.f), bh = ts.y + 30.f;
		const ImVec2 start = ImGui::GetCursorScreenPos();
		const float x = actor ? start.x + width - bw - 4.f : start.x + 4.f;
		ImGui::PushID(int(i));
		ImGui::SetCursorScreenPos(ImVec2(x, start.y));
		if (ImGui::InvisibleButton("##bubble", ImVec2(bw, bh)))
		{
			OpenDialog(d, p->id);
		}
		const bool over = ImGui::IsItemHovered();
		ImGui::PopID();
		const ImU32 col = actor ? kActorColor : kNpcColor;
		draw->AddRectFilled(ImVec2(x, start.y), ImVec2(x + bw, start.y + bh), WithAlpha(col, over ? .26f : .16f), 10.f);
		draw->AddText(ModernUI::BoldFont(), ImGui::GetFontSize() * .8f, ImVec2(x + 12.f, start.y + 5.f), col,
			(std::string(actor ? "ACTOR" : "CHARACTER") + "  #" + p->id).c_str());
		draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(x + 12.f, start.y + 22.f), kTextColor, text.c_str(), nullptr, wrap - 24.f);
		ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + bh + 2.f));
		// what it does
		for (const std::string &f : p->actions)
		{
			ImGui::SetCursorScreenPos(ImVec2(actor ? x : x + 12.f, ImGui::GetCursorScreenPos().y));
			ImGui::TextColored(Color(kFuncColor), "runs %s", f.c_str());
		}
		for (const std::string &f : p->giveInfo)
		{
			ImGui::SetCursorScreenPos(ImVec2(actor ? x : x + 12.f, ImGui::GetCursorScreenPos().y));
			ImGui::TextColored(Color(kInfoColor), "gives %s", f.c_str());
		}
		for (const std::string &f : p->disableInfo)
		{
			ImGui::SetCursorScreenPos(ImVec2(actor ? x : x + 12.f, ImGui::GetCursorScreenPos().y));
			ImGui::TextColored(Color(kInfoColor), "takes %s", f.c_str());
		}
		ImGui::Dummy(ImVec2(0, 6));
	}
	// ---- what the player can answer
	const Dlg::Phrase *last = m_PreviewSaid.empty() ? nullptr : d->Find(m_PreviewSaid.back());
	const bool lastByActor = !m_PreviewSaid.empty() && PreviewByActor(m_PreviewSaid.size() - 1);
	bool any = false;
	if (last && !last->isFinal && !lastByActor)
	{
		ImGui::Dummy(ImVec2(0, 4));
		SectionCaption("THE PLAYER ANSWERS");
		for (const std::string &n : last->next)
		{
			const Dlg::Phrase *q = d->Find(n);
			if (!q)
				continue;
			std::string why;
			const bool can = PreviewAvailable(*q, &why);
			if (!can && !m_PreviewShowHidden)
				continue;
			any |= can;
			ImGui::PushID(n.c_str());
			ImGui::BeginDisabled(!can);
			const std::string label = OneLine(ShownText(*q), 120);
			ImGui::PushStyleColor(ImGuiCol_Button, Color(WithAlpha(kActorColor, .18f)));
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Color(WithAlpha(kActorColor, .32f)));
			ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.f, .5f));
			if (ImGui::Button(("#" + q->id + "  " + label).c_str(), ImVec2(-1, 0)) && can)
				PreviewSay(n);
			ImGui::PopStyleVar();
			ImGui::PopStyleColor(2);
			ImGui::EndDisabled();
			if (!can)
				ImGui::TextColored(Color(kWarnColor), "   hidden: %s", why.c_str());
			ImGui::PopID();
		}
	}
	if (!last || last->isFinal || (last->next.empty()) || (!lastByActor && !any) || (lastByActor && !last->next.empty()))
	{
		const bool waiting = last && !last->isFinal && !lastByActor && any;
		if (!waiting)
		{
			ImGui::Dummy(ImVec2(0, 8));
			const char *end = last && lastByActor && !last->next.empty() && !last->isFinal
								  ? "The character has nothing to answer: none of the answers may be said"
								  : "The dialog ends here";
			const float tw = ImGui::CalcTextSize(end).x;
			ImGui::SetCursorPosX(ImMax(0.f, (width - tw) * .5f));
			ImGui::TextColored(Color(kDimColor), "%s", end);
		}
	}
	if (m_PreviewScroll)
	{
		ImGui::SetScrollHereY(1.f);
		m_PreviewScroll = false;
	}
	ImGui::EndChild();
	ImGui::End();
}
