#include "stdafx.h"
#include "ConfigIde.h"
#include "ScriptLint.h"
#include "ExternalFileStamp.h"
#include "../XrECore/Editor/Workspace.h"
#include "../XrEUI/ModernUI.h"
#include "../XrEUI/imgui_internal.h"
#include <commdlg.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <algorithm>
#include <cctype>
#include <set>
#include <map>
#include <sstream>

ConfigIde *CfgIde = nullptr;

using ScriptProject::Narrow;
using ScriptProject::Widen;
using Ltx::Lower;

namespace
{
// ================================================================ helpers

bool Contains(const std::string &hay, const std::string &lowerNeedle) { return lowerNeedle.empty() || Lower(hay).find(lowerNeedle) != std::string::npos; }

int Score(const std::string &name, const std::string &typed)
{
	if (typed.empty())
		return 1;
	const std::string n = Lower(name), t = Lower(typed);
	if (n.compare(0, t.size(), t) == 0)
		return name.compare(0, typed.size(), typed) == 0 ? 400 : 300;
	const size_t at = n.find(t);
	if (at != std::string::npos)
		return (n[at - 1] == '_') ? 200 : 100;
	size_t k = 0;
	for (char c : n)
		if (k < t.size() && c == t[k])
			++k;
	return k == t.size() && t.size() >= 2 ? 20 : 0;
}

const ImU32 kClassColor = IM_COL32(86, 201, 176, 255);
const ImU32 kMemberColor = IM_COL32(226, 208, 150, 255);
const ImU32 kSectionColor = IM_COL32(130, 178, 255, 255);
const ImU32 kKeywordColor = IM_COL32(224, 108, 150, 255);
const ImU32 kDimColor = IM_COL32(140, 144, 154, 255);
const ImU32 kTextColor = IM_COL32(218, 220, 226, 255);
const ImU32 kValueColor = IM_COL32(181, 206, 168, 255);
const ImU32 kWarnColor = IM_COL32(230, 190, 70, 255);
const ImU32 kErrorColor = IM_COL32(240, 100, 100, 255);
const ImU32 kOkColor = IM_COL32(110, 200, 130, 255);

ImVec4 Color(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

ImU32 Accent(float alpha = 1.f)
{
	ImVec4 c = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
	c.w *= alpha;
	return ImGui::GetColorU32(c);
}

// k: a parameter, ! a parameter the engine needs, C: a class, S: a section, v: a value
void KindBadge(ImDrawList *draw, ImVec2 pos, float size, int kind)
{
	static const struct
	{
		const char *letter;
		ImU32 color;
	} badges[] = {{"k", kMemberColor}, {"!", kWarnColor}, {"C", kClassColor}, {"S", kSectionColor}, {"v", kValueColor}};
	const auto &b = badges[kind];
	ImVec4 bg = Color(b.color);
	bg.w = 0.18f;
	draw->AddRectFilled(pos, ImVec2(pos.x + size, pos.y + size), ImGui::GetColorU32(bg), size * 0.28f);
	const ImVec2 t = ImGui::CalcTextSize(b.letter);
	draw->AddText(ImVec2(pos.x + (size - t.x) * 0.5f, pos.y + (size - t.y) * 0.5f), b.color, b.letter);
}

std::wstring ModuleFolder()
{
	wchar_t path[MAX_PATH] = {};
	HMODULE runtime = GetModuleHandleW(L"SDKRuntime.dll");
	GetModuleFileNameW(runtime ? runtime : GetModuleHandleW(nullptr), path, MAX_PATH);
	std::wstring p = path;
	return p.substr(0, p.find_last_of(L"\\/") + 1);
}

void OpenUrl(const std::string &url) { ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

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

std::wstring PickFile(bool save, const std::wstring &folder, const std::wstring &name)
{
	wchar_t file[MAX_PATH] = {};
	wcsncpy_s(file, name.c_str(), _TRUNCATE);
	OPENFILENAMEW ofn = {};
	ofn.lStructSize = sizeof(ofn);
	ofn.hwndOwner = EDevice.m_hWnd;
	ofn.lpstrFilter = L"Configs (*.ltx)\0*.ltx\0All files\0*.*\0";
	ofn.lpstrFile = file;
	ofn.nMaxFile = MAX_PATH;
	ofn.lpstrInitialDir = folder.empty() ? nullptr : folder.c_str();
	ofn.lpstrDefExt = L"ltx";
	ofn.Flags = OFN_NOCHANGEDIR | OFN_EXPLORER | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
	const BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
	return ok ? std::wstring(file) : std::wstring();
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

bool IconButton(const char *id, const char *icon, const char *tip, bool enabled = true, bool on = false)
{
	const float size = ImGui::GetFrameHeight();
	ImGui::PushID(id);
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	const bool clicked = ImGui::InvisibleButton("##b", ImVec2(size, size)) && enabled;
	const bool hovered = ImGui::IsItemHovered();
	ImDrawList *draw = ImGui::GetWindowDrawList();
	if (on || (hovered && enabled))
		draw->AddRectFilled(pos, ImVec2(pos.x + size, pos.y + size), on ? Accent(0.28f) : ImGui::GetColorU32(ImGuiCol_ButtonHovered), 5.f);
	const ImU32 ink = !enabled ? ImGui::GetColorU32(ImGuiCol_TextDisabled) : on ? Accent() : ImGui::GetColorU32(ImGuiCol_Text);
	const float icon_size = size * 0.62f;
	ModernUI::DrawPath(ModernUI::IconPath(icon), ImVec2(pos.x + (size - icon_size) * 0.5f, pos.y + (size - icon_size) * 0.5f), icon_size, ink, draw);
	if (hovered && tip)
		ImGui::SetTooltip("%s", tip);
	ImGui::PopID();
	return clicked;
}

bool Toggle(const char *label, bool &value, const char *tip)
{
	ImGui::PushStyleColor(ImGuiCol_Button, value ? Color(Accent(0.35f)) : ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
	const bool clicked = ImGui::Button(label);
	ImGui::PopStyleColor();
	if (clicked)
		value = !value;
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", tip);
	return clicked;
}

bool IsNumber(const std::string &s)
{
	if (s.empty())
		return false;
	char *end = nullptr;
	strtod(s.c_str(), &end);
	return end && *end == 0;
}

bool IsBool(const std::string &s)
{
	const std::string l = Lower(s);
	return l == "true" || l == "false" || l == "on" || l == "off" || l == "yes" || l == "no";
}

// A value to start a new parameter with
std::string Template(const ConfigApi::Key &k)
{
	if (!k.def.empty())
	{
		std::string d = k.def;
		if (d.size() >= 2 && d.front() == '"' && d.back() == '"')
			d = d.substr(1, d.size() - 2);
		if (!d.empty() && d.back() == 'f' && IsNumber(d.substr(0, d.size() - 1)))
			d.pop_back();
		if (d == "TRUE")
			d = "true";
		else if (d == "FALSE")
			d = "false";
		bool plain = true;
		for (char c : d)
			plain &= std::isalnum((unsigned char)c) || c == '.' || c == '_' || c == '-' || c == ',' || c == ' ';
		if (plain)
			return d;
	}
	if (k.type == "float" || k.type == "int")
		return "0";
	if (k.type == "bool")
		return "false";
	if (k.type == "vector3")
		return "0, 0, 0";
	if (k.type == "vector2")
		return "0, 0";
	if (k.type == "color")
		return "1, 1, 1, 1";
	return "";
}

std::string Owners(const ConfigApi::Key &k, size_t most = 2)
{
	std::string out;
	std::set<std::string> seen;
	for (const ConfigApi::Read *r : k.reads)
	{
		const std::string who = (r->owner.empty() ? std::string() : r->owner + "::") + r->function;
		if (who.empty() || !seen.insert(who).second)
			continue;
		if (seen.size() > most)
		{
			out += ", ...";
			break;
		}
		out += (out.empty() ? "" : ", ") + who;
	}
	return out;
}
} // namespace

// ================================================================ life

ConfigIde::ConfigIde() {}

ConfigIde::~ConfigIde() {}

void ConfigIde::Init()
{
	LoadSettings();
	if (m_Root.empty() || !ScriptProject::Exists(m_Root))
		m_Root = DefaultRoot();
	Reindex();
	LoadApi();
}

void ConfigIde::Shutdown()
{
	SaveSettings();
	m_Fetcher.Cancel();
	m_Searcher.Cancel();
}

std::wstring ConfigIde::DefaultRoot() const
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
		// Shadow of Chernobyl: gamedata\config
		FS.update_path(path, "$game_data$", "config\\");
		MultiByteToWideChar(CP_ACP, 0, path, -1, wide, MAX_PATH);
		root = wide;
	}
	return ScriptProject::Exists(root) ? root : std::wstring();
}

std::wstring ConfigIde::ScriptsFolder() const
{
	if (m_Root.empty())
		return std::wstring();
	std::wstring root = m_Root;
	while (!root.empty() && (root.back() == L'\\' || root.back() == L'/'))
		root.pop_back();
	const std::wstring scripts = ScriptProject::Folder(root) + L"\\scripts";
	return ScriptProject::Exists(scripts) ? scripts : std::wstring();
}

void ConfigIde::SetRoot(const std::wstring &root)
{
	m_Root = root;
	Reindex();
	SaveSettings();
}

void ConfigIde::Reindex() { m_Indexer.Start(m_Root, ScriptsFolder()); }

std::wstring ConfigIde::SettingsFolder() const
{
	const std::wstring folder = ModuleFolder() + L"settings\\";
	CreateDirectoryW(folder.c_str(), nullptr);
	return folder;
}

void ConfigIde::LoadSettings()
{
	const auto read = [&](const wchar_t *name, bool own) {
		std::string text;
		if (!ScriptProject::ReadBytes(SettingsFolder() + name, text))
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
			if (key == "token" && (own || m_Token.empty()))
				m_Token = value;
			if (!own)
				continue;
			if (key == "engine" && ScriptApi::FindEngine(value))
				m_Engine = value;
			else if (key == "root")
				m_Root = Widen(value);
			else if (key == "font")
				m_FontScale = std::max(0.6f, std::min(2.5f, float(atof(value.c_str()))));
			else if (key == "recent" && m_Recent.size() < 12)
				m_Recent.push_back(Widen(value));
		}
	};
	m_Recent.clear();
	read(L"config_editor.ltx", true);
	// the GitHub token of the Script Editor serves here too
	read(L"script_editor.ltx", false);
}

void ConfigIde::SaveSettings()
{
	std::string text = "[config_editor]\r\n";
	text += "engine=" + m_Engine + "\r\n";
	text += "root=" + Narrow(m_Root) + "\r\n";
	if (!m_Token.empty())
		text += "token=" + m_Token + "\r\n";
	char font[32];
	sprintf_s(font, "%.2f", m_FontScale);
	text += std::string("font=") + font + "\r\n";
	for (const std::wstring &r : m_Recent)
		text += "recent=" + Narrow(r) + "\r\n";
	ScriptProject::Encoding encoding;
	encoding.utf8 = true;
	ScriptProject::WriteText(SettingsFolder() + L"config_editor.ltx", text, encoding);
}

void ConfigIde::Remember(const std::wstring &path)
{
	if (path.empty())
		return;
	m_Recent.erase(std::remove_if(m_Recent.begin(), m_Recent.end(), [&](const std::wstring &p) { return _wcsicmp(p.c_str(), path.c_str()) == 0; }),
		m_Recent.end());
	m_Recent.insert(m_Recent.begin(), path);
	if (m_Recent.size() > 12)
		m_Recent.resize(12);
}

// ================================================================ the API

std::wstring ConfigIde::ApiCache(const std::string &id) const
{
	const std::wstring folder = SettingsFolder() + L"config_api\\";
	CreateDirectoryW(folder.c_str(), nullptr);
	return folder + Widen(id) + L".cfg";
}

void ConfigIde::LoadApi()
{
	std::unique_ptr<ConfigApi::Api> api(new ConfigApi::Api());
	if (!ConfigApi::Load(*api, ApiCache(m_Engine)))
		api.reset();
	m_ApiData = std::move(api);
	m_Api.Build(m_ApiData.get());
	m_SelClsid.clear();
	m_SelKey.clear();
	RecolorAll();
}

void ConfigIde::SelectEngine(const std::string &id)
{
	if (id == m_Engine)
		return;
	if (m_Fetcher.Busy())
		m_Fetcher.Cancel();
	m_Engine = id;
	m_FetchError.clear();
	LoadApi();
	SaveSettings();
}

void ConfigIde::FetchApi()
{
	const ScriptApi::Engine *engine = ScriptApi::FindEngine(m_Engine);
	if (!engine || m_Fetcher.Busy())
		return;
	m_FetchError.clear();
	m_Fetcher.Start(*engine, ApiCache(m_Engine), m_Token, true);
}

void ConfigIde::RecolorAll()
{
	// what the kinds point to is gone: everything is read again
	for (auto &doc : m_Docs)
	{
		doc->parsedVersion = ~0u;
		doc->kinds.clear();
		doc->world = LtxLint::World();
		doc->checked = ~0u;
		doc->editor.Recolor();
	}
}

// ================================================================ documents

void ConfigIde::Setup(Document &doc)
{
	doc.id = m_NextId++;
	doc.editor.FontScale = m_FontScale;
	doc.editor.WordChars = ".-";
	doc.editor.CommentPrefix = ";";
	doc.editor.LuaIndent = false;
	Document *d = &doc;
	doc.editor.ColorizeLine = [this, d](int line, const std::string &text, std::vector<unsigned char> &colors) { ColorLine(*d, line, text, colors); };
	doc.editor.OnGoTo = [this, d](const std::string &w, const std::string &) { GoTo(*d, w); };
	doc.lastVersion = doc.editor.Version();
}

void ConfigIde::Parse(Document &doc)
{
	const ConfigApi::Index *api = HasApi() ? &m_Api : nullptr;
	if (doc.parsedVersion == doc.editor.Version() && doc.world.api == api && doc.world.project == m_Project.get())
		return;
	std::vector<std::string> lines;
	lines.reserve(doc.editor.LineCount());
	for (int i = 0; i < doc.editor.LineCount(); ++i)
		lines.push_back(doc.editor.Line(i));
	doc.parsed = Ltx::Parse(lines);
	doc.world = LtxLint::World();
	doc.world.api = api;
	doc.world.project = m_Project.get();
	doc.world.docPath = doc.path;
	doc.world.docFolder = doc.path.empty() ? m_Root : ScriptProject::Folder(doc.path);
	doc.world.Bind(&doc.parsed);
	doc.lineSection.assign(lines.size(), -1);
	doc.kinds.clear();
	for (int i = 0; i < int(doc.parsed.sections.size()); ++i)
	{
		const Ltx::Section &s = doc.parsed.sections[i];
		for (int l = s.line; l <= s.endLine && l < int(lines.size()); ++l)
			doc.lineSection[l] = i;
		doc.kinds.push_back(doc.world.KindOf(s));
	}
	doc.parsedVersion = doc.editor.Version();
	doc.editor.Recolor();
}

const LtxLint::Kind *ConfigIde::KindAt(Document &doc, int line)
{
	if (line < 0 || line >= int(doc.lineSection.size()))
		return nullptr;
	const int s = doc.lineSection[line];
	return s >= 0 && s < int(doc.kinds.size()) ? &doc.kinds[s] : nullptr;
}

const Ltx::Section *ConfigIde::SectionAt(Document &doc, int line)
{
	if (line < 0 || line >= int(doc.lineSection.size()))
		return nullptr;
	const int s = doc.lineSection[line];
	return s >= 0 && s < int(doc.parsed.sections.size()) ? &doc.parsed.sections[s] : nullptr;
}

void ConfigIde::ColorLine(Document &doc, int line, const std::string &s, std::vector<unsigned char> &colors)
{
	const Ltx::Line p = Ltx::Split(s);
	const auto fill = [&](int a, int b, CodeEditor::EColor c) {
		a = std::max(0, a);
		b = std::min(int(colors.size()), b);
		for (int i = a; i < b; ++i)
			colors[i] = (unsigned char)c;
	};
	const int end = p.commentCol >= 0 ? p.commentCol : int(s.size());
	if (p.commentCol >= 0)
		fill(p.commentCol, int(s.size()), CodeEditor::cComment);
	const bool fresh = doc.parsedVersion == doc.editor.Version();
	switch (p.kind)
	{
	case Ltx::Line::kComment:
		fill(0, int(s.size()), CodeEditor::cComment);
		break;
	case Ltx::Line::kInclude:
		fill(0, end, CodeEditor::cKeyword);
		if (p.valueCol >= 0)
			fill(p.valueCol - 1, p.valueEnd + 1, CodeEditor::cString);
		break;
	case Ltx::Line::kSection:
	{
		fill(0, end, CodeEditor::cPunct);
		const int bracket = int(s.find('['));
		if (bracket > 0)
			fill(bracket - 1, bracket, CodeEditor::cKeyword); // ! and @ of DLTX
		fill(p.nameCol, p.nameEnd, CodeEditor::cClass);
		if (p.colonCol >= 0)
		{
			int start = p.valueCol;
			for (int i = p.valueCol; i <= p.valueEnd; ++i)
				if (i == p.valueEnd || s[i] == ',' || std::isspace((unsigned char)s[i]))
				{
					if (i > start)
					{
						const std::string name = s.substr(start, i - start);
						fill(start, i, fresh && doc.world.Exists(name) ? CodeEditor::cScript : CodeEditor::cText);
					}
					start = i + 1;
				}
		}
		break;
	}
	case Ltx::Line::kEntry:
	{
		std::string key = s.substr(p.nameCol, p.nameEnd - p.nameCol);
		int keyCol = p.nameCol;
		if (!key.empty() && key[0] == '!')
		{
			fill(keyCol, keyCol + 1, CodeEditor::cKeyword);
			key.erase(0, 1);
			++keyCol;
		}
		CodeEditor::EColor keyColor = CodeEditor::cText;
		const LtxLint::Kind *kind = fresh ? KindAt(doc, line) : nullptr;
		if (key == "class")
			keyColor = CodeEditor::cKeyword;
		else if (kind && kind->FindKey(key))
			keyColor = CodeEditor::cMember;
		else if (fresh && HasApi() && m_Project && !doc.world.Known(key))
			keyColor = CodeEditor::cUnused;
		fill(keyCol, p.nameEnd, keyColor);
		if (p.valueCol < 0)
			break;
		const size_t eq = s.find('=', p.nameEnd);
		if (eq != std::string::npos)
			fill(int(eq), int(eq) + 1, CodeEditor::cPunct);
		// the value by its parts
		int i = p.valueCol;
		while (i < p.valueEnd)
		{
			const char c = s[i];
			if (c == '"')
			{
				size_t q = s.find('"', i + 1);
				const int stop = q == std::string::npos ? p.valueEnd : std::min(p.valueEnd, int(q) + 1);
				fill(i, stop, CodeEditor::cString);
				i = stop;
				continue;
			}
			if (c == ',' || c == ':' || c == '|' || c == '(' || c == ')')
			{
				fill(i, i + 1, CodeEditor::cPunct);
				++i;
				continue;
			}
			if (std::isspace((unsigned char)c))
			{
				++i;
				continue;
			}
			int k = i;
			while (k < p.valueEnd && s[k] != ',' && s[k] != '"' && !std::isspace((unsigned char)s[k]) && s[k] != '|' && s[k] != ':' &&
				   s[k] != '(' && s[k] != ')')
				++k;
			const std::string token = s.substr(i, k - i);
			CodeEditor::EColor color = CodeEditor::cText;
			if (IsNumber(token) || (token.size() > 1 && token.back() == 'f' && IsNumber(token.substr(0, token.size() - 1))))
				color = CodeEditor::cNumber;
			else if (IsBool(token))
				color = CodeEditor::cConstant;
			else if (key == "class")
				color = HasApi() && (m_Api.FindClsid(token) || (m_Project && m_Project->FindScriptClass(token))) ? CodeEditor::cClass : CodeEditor::cText;
			else if (fresh && doc.world.Exists(token))
				color = CodeEditor::cScript;
			fill(i, k, color);
			i = k;
		}
		break;
	}
	default:
		break;
	}
}

ConfigIde::Document *ConfigIde::Open(const std::wstring &path, int line, int col)
{
	for (size_t i = 0; i < m_Docs.size(); ++i)
		if (_wcsicmp(m_Docs[i]->path.c_str(), path.c_str()) == 0)
		{
			Activate(int(i));
			if (line >= 0)
				m_Docs[i]->editor.GoToLine(line, col);
			return m_Docs[i].get();
		}
	std::string text;
	ScriptProject::Encoding encoding;
	if (!ScriptProject::ReadText(path, text, encoding))
	{
		ELog.Msg(mtError, "Config Editor: can't read %s", Narrow(path).c_str());
		return nullptr;
	}
	std::unique_ptr<Document> doc(new Document());
	doc->path = path;
	doc->diskWriteTime = ExternalFileStamp(path);
	doc->title = Narrow(ScriptProject::FileName(path));
	doc->encoding = encoding;
	doc->editor.SetText(text);
	Setup(*doc);
	m_Docs.push_back(std::move(doc));
	Document *opened = m_Docs.back().get();
	Activate(int(m_Docs.size()) - 1);
	Check(*opened, true);
	if (line >= 0)
		opened->editor.GoToLine(line, col);
	Remember(path);
	SaveSettings();
	return opened;
}

void ConfigIde::NewDocument()
{
	std::unique_ptr<Document> doc(new Document());
	int number = 1;
	for (;; ++number)
	{
		const std::string title = "untitled_" + std::to_string(number) + ".ltx";
		bool used = false;
		for (auto &d : m_Docs)
			used |= d->title == title;
		if (!used)
		{
			doc->title = title;
			break;
		}
	}
	doc->encoding.utf8 = false; // the configs of the game are in Windows-1251
	doc->editor.SetText("; " + doc->title + "\n\n[new_section]\n");
	Setup(*doc);
	doc->editor.SetCursor(CodeEditor::Coord{3, 0});
	m_Docs.push_back(std::move(doc));
	Activate(int(m_Docs.size()) - 1);
}

void ConfigIde::Activate(int index)
{
	if (index < 0 || index >= int(m_Docs.size()))
		return;
	m_Active = index;
	m_SelectTab = index;
	m_CompleteOpen = false;
	m_Docs[index]->editor.Focus();
}

bool ConfigIde::Save(Document &doc, bool as)
{
	std::wstring path = doc.path;
	if (path.empty() || as)
	{
		path = PickFile(true, doc.path.empty() ? m_Root : ScriptProject::Folder(doc.path), Widen(doc.title));
		if (path.empty())
			return false;
	}
	if (!ScriptProject::WriteText(path, doc.editor.GetText(), doc.encoding))
	{
		ELog.DlgMsg(mtError, mbOK, "Can't save %s", Narrow(path).c_str());
		return false;
	}
	doc.path = path;
	doc.diskWriteTime = ExternalFileStamp(path);
	doc.title = Narrow(ScriptProject::FileName(path));
	doc.editor.SetSaved();
	doc.parsedVersion = ~0u;
	Remember(path);
	Reindex();
	return true;
}

bool ConfigIde::SaveActive()
{
	Document *doc = Active();
	return doc ? Save(*doc) : false;
}

bool ConfigIde::SaveAll()
{
	bool ok = true;
	for (auto &doc : m_Docs)
		if (doc->editor.IsModified())
			ok &= Save(*doc);
	return ok;
}

bool ConfigIde::AnyModified() const
{
	for (auto &doc : m_Docs)
		if (doc->editor.IsModified())
			return true;
	return false;
}

bool ConfigIde::AskSaveAll()
{
	for (auto &doc : m_Docs)
	{
		if (!doc->editor.IsModified())
			continue;
		const int answer = ELog.DlgMsg(mtConfirmation, mbYes | mbNo | mbCancel, "The config '%s' has been modified.\nDo you want to save your changes?",
			doc->title.c_str());
		if (answer == mrCancel)
			return false;
		if (answer == mrYes && !Save(*doc))
			return false;
		if (answer == mrNo)
			doc->editor.SetSaved();
	}
	return true;
}

bool ConfigIde::Close(int index)
{
	if (index < 0 || index >= int(m_Docs.size()))
		return true;
	Document &doc = *m_Docs[index];
	if (doc.editor.IsModified())
	{
		const int answer = ELog.DlgMsg(mtConfirmation, mbYes | mbNo | mbCancel, "Save changes to '%s'?", doc.title.c_str());
		if (answer == mrCancel)
			return false;
		if (answer == mrYes && !Save(doc))
			return false;
	}
	m_Docs.erase(m_Docs.begin() + index);
	m_CompleteOpen = false;
	if (m_Active >= int(m_Docs.size()))
		m_Active = int(m_Docs.size()) - 1;
	else if (index < m_Active)
		--m_Active;
	if (m_Active >= 0)
		Activate(m_Active);
	return true;
}

void ConfigIde::Undo()
{
	if (Document *doc = Active())
		doc->editor.Undo();
}

void ConfigIde::Redo()
{
	if (Document *doc = Active())
		doc->editor.Redo();
}

bool ConfigIde::WantsKeyboard() const
{
	for (auto &doc : m_Docs)
		if (doc->editor.Focused())
			return true;
	return ImGui::GetIO().WantTextInput;
}

const char *ConfigIde::Caption() const
{
	static std::string caption;
	caption = m_Active >= 0 && m_Active < int(m_Docs.size()) ? m_Docs[m_Active]->title : std::string("configs");
	return caption.c_str();
}

void ConfigIde::Check(Document &doc, bool now)
{
	const unsigned version = doc.editor.Version();
	if (version != doc.lastVersion)
	{
		doc.lastVersion = version;
		doc.changedAt = ImGui::GetTime();
	}
	if (doc.checked == version || (!now && ImGui::GetTime() - doc.changedAt < 0.45))
		return;
	Parse(doc);
	doc.checked = version;
	std::vector<std::string> lines;
	lines.reserve(doc.editor.LineCount());
	for (int i = 0; i < doc.editor.LineCount(); ++i)
		lines.push_back(doc.editor.Line(i));
	doc.errors.clear();
	for (const LtxLint::Issue &issue : LtxLint::Check(lines, doc.world))
	{
		CodeEditor::Marker marker{issue.line, issue.message};
		marker.col = issue.col;
		marker.length = issue.length;
		marker.warning = !issue.error;
		doc.errors.push_back(marker);
	}
	doc.editor.SetMarkers(doc.errors);
}

// ================================================================ go to

void ConfigIde::OpenSource(const std::string &file, int line)
{
	if (!m_ApiData || file.empty())
		return;
	OpenUrl("https://github.com/" + m_ApiData->repo + "/blob/" + m_ApiData->ref + "/" + file + (line > 0 ? "#L" + std::to_string(line) : std::string()));
}

bool ConfigIde::GoToSection(const std::string &name)
{
	const std::string low = Lower(name);
	for (size_t i = 0; i < m_Docs.size(); ++i)
	{
		Document &d = *m_Docs[i];
		Parse(d);
		for (const Ltx::Section &s : d.parsed.sections)
			if (Lower(s.name) == low)
			{
				Activate(int(i));
				d.editor.GoToLine(s.line, s.nameCol);
				return true;
			}
	}
	if (!m_Project)
		return false;
	const Ltx::File *file = nullptr;
	const Ltx::Section *s = m_Project->Find(name, &file);
	if (!s || !file)
		return false;
	return Open(file->path, s->line, s->nameCol) != nullptr;
}

void ConfigIde::GoTo(Document &doc, const std::string &word)
{
	Parse(doc);
	if (doc.world.Exists(word) && GoToSection(word))
		return;
	if (!HasApi())
		return;
	if (const ConfigApi::ClassId *id = m_Api.FindClsid(word))
	{
		OpenSource(id->file, id->line);
		return;
	}
	if (m_Project)
		if (const Ltx::ScriptClass *sc = m_Project->FindScriptClass(word))
		{
			const std::wstring scripts = ScriptsFolder();
			ELog.Msg(mtInformation, "Config Editor: %s is registered in %s:%d", word.c_str(), sc->file.c_str(), sc->line);
			(void)scripts;
			return;
		}
	// a parameter: where the engine reads it, the class of the section first
	const LtxLint::Kind *kind = KindAt(doc, doc.editor.Cursor().line);
	if (kind)
		if (const ConfigApi::Key *k = kind->FindKey(word))
			if (!k->reads.empty())
			{
				OpenSource(k->reads.front()->file, k->reads.front()->line);
				return;
			}
	if (const std::vector<const ConfigApi::Read *> *reads = m_Api.ReadsOf(word))
		if (!reads->empty())
			OpenSource(reads->front()->file, reads->front()->line);
}

// ================================================================ completion

void ConfigIde::Collect(Document &doc)
{
	m_Candidates.clear();
	Parse(doc);
	CodeEditor &e = doc.editor;
	const CodeEditor::Coord c = e.Cursor();
	const std::string &s = e.Line(c.line);
	const std::string word = e.WordAtCursor();
	const Ltx::Line p = Ltx::Split(s);
	const size_t eq = s.find('=');
	const auto add = [&](Candidate::EKind kind, const std::string &text, const std::string &detail, int bonus = 0) -> Candidate * {
		const int score = Score(text, word);
		if (!score)
			return nullptr;
		Candidate cand;
		cand.kind = kind;
		cand.text = text;
		cand.detail = detail;
		cand.score = score + bonus;
		m_Candidates.push_back(cand);
		return &m_Candidates.back();
	};
	const auto sections = [&](const std::string &except) {
		if (word.size() < 2 && !m_CompleteForced)
			return;
		int count = 0;
		std::set<std::string> seen;
		for (const Ltx::Section &sec : doc.parsed.sections)
			if (sec.name != except && seen.insert(Lower(sec.name)).second)
				add(Candidate::kSection, sec.name, "this file");
		if (m_Project)
			for (const std::string &name : m_Project->sectionNames)
			{
				if (name == except || seen.count(Lower(name)))
					continue;
				if (Score(name, word) >= 100 && add(Candidate::kSection, name, std::string()) && ++count > 400)
					break;
			}
	};
	const Ltx::Section *section = SectionAt(doc, c.line);
	const LtxLint::Kind *kind = KindAt(doc, c.line);

	if (p.kind == Ltx::Line::kSection || (!s.empty() && s.find_first_not_of(" \t") != std::string::npos && s[s.find_first_not_of(" \t")] == '['))
	{
		// the parents after ":"
		if (p.colonCol >= 0 && c.col > p.colonCol)
			sections(section ? section->name : std::string());
	}
	else if (eq != std::string::npos && c.col > int(eq))
	{
		// a value
		std::string key = s.substr(0, eq);
		key.erase(0, key.find_first_not_of(" \t!"));
		key.erase(key.find_last_not_of(" \t") + 1);
		const ConfigApi::Key *info = kind ? kind->FindKey(key) : nullptr;
		if (key == "class")
		{
			if (HasApi())
				for (const ConfigApi::ClassId &id : m_ApiData->clsids)
					add(Candidate::kClass, id.id, id.client + (id.server.empty() ? "" : " / " + id.server));
			if (m_Project)
				for (const Ltx::ScriptClass &sc : m_Project->scriptClasses)
					add(Candidate::kClass, sc.clsid, "the scripts: " + (sc.server.empty() ? sc.client : sc.server));
		}
		else if (info && info->type == "bool")
		{
			add(Candidate::kValue, "true", "");
			add(Candidate::kValue, "false", "");
		}
		else
			sections(std::string());
	}
	else if (section)
	{
		// a parameter of the section
		std::map<std::string, const Ltx::Section *> all;
		doc.world.AllKeys(*section, all);
		std::set<std::string> own;
		for (const Ltx::Entry &en : section->entries)
			if (en.line != c.line)
				own.insert(en.key);
		std::set<std::string> offered;
		if (kind && kind->keys)
			for (const ConfigApi::Key &k : *kind->keys)
			{
				if (own.count(k.name))
					continue;
				const bool missing = k.required && !all.count(k.name);
				std::string detail = ConfigApi::TypeLabel(k.type.empty() ? std::string("string") : k.type);
				if (k.required)
					detail += missing ? "  |  needed" : "  |  required";
				if (!k.def.empty())
					detail += "  |  default " + k.def;
				Candidate *cand = add(missing ? Candidate::kRequired : Candidate::kKey, k.name, detail, (missing ? 60 : 0) - k.depth);
				if (!cand)
					continue;
				offered.insert(k.name);
				cand->value = Template(k);
				cand->note = Owners(k, 3);
				auto inherited = all.find(k.name);
				if (inherited != all.end())
				{
					const Ltx::Entry *v = inherited->second->Find(k.name);
					cand->note += "\nNow [" + inherited->second->name + "]: " + (v ? v->value : std::string());
				}
			}
		// what the parents have
		for (const auto &k : all)
			if (!own.count(k.first) && !offered.count(k.first))
				if (Candidate *cand = add(Candidate::kKey, k.first, "in [" + k.second->name + "]", -5))
				{
					const Ltx::Entry *v = k.second->Find(k.first);
					cand->value = v ? v->value : std::string();
					offered.insert(k.first);
				}
		// anything the engine reads, for the sections it knows nothing about
		if ((!kind || !kind->keys) && HasApi() && word.size() >= 2)
		{
			int count = 0;
			for (const std::string &k : m_Api.AllKeys())
				if (!own.count(k) && !offered.count(k) && Score(k, word) >= 100)
				{
					add(Candidate::kKey, k, "read by the engine", -10);
					if (++count > 300)
						break;
				}
		}
	}
	std::stable_sort(m_Candidates.begin(), m_Candidates.end(), [](const Candidate &a, const Candidate &b) {
		if (a.score != b.score)
			return a.score > b.score;
		return a.text < b.text;
	});
	if (m_Candidates.size() > 400)
		m_Candidates.resize(400);
	// the word is typed whole already: nothing to offer
	if (m_Candidates.size() == 1 && m_Candidates[0].text == word && !m_CompleteForced)
		m_Candidates.clear();
}

void ConfigIde::UpdateCompletion(Document &doc)
{
	CodeEditor &e = doc.editor;
	const CodeEditor::Coord cursor = e.Cursor();
	const bool forced = m_CompleteForced;
	const int color = cursor.col > 0 ? e.ColorAt(cursor.line, cursor.col - 1) : CodeEditor::cText;
	if (color == CodeEditor::cComment || color == CodeEditor::cString)
	{
		m_CompleteOpen = false;
		m_CompleteForced = false;
		return;
	}
	bool refresh = forced;
	const std::string word = e.WordAtCursor();
	if (e.TypedThisFrame())
	{
		const char c = e.LastTyped();
		if (std::isalnum((unsigned char)c) || c == '_' || c == '.' || c == '-')
			refresh = !word.empty() && !std::isdigit((unsigned char)word[0]) && word[0] != '-';
		else
			m_CompleteOpen = false;
	}
	else if (m_CompleteOpen && e.Version() != m_CompleteVersion)
		refresh = true;
	else if (m_CompleteOpen && cursor.col != m_CompleteCol)
		m_CompleteOpen = false;
	if (m_CompleteOpen && cursor.line != m_CompleteLine)
		m_CompleteOpen = false;
	if (refresh)
	{
		Collect(doc);
		m_CompleteOpen = !m_Candidates.empty();
		m_CompleteIndex = 0;
		m_CompleteScroll = 0;
		m_CompleteLine = cursor.line;
	}
	m_CompleteForced = false;
	m_CompleteVersion = e.Version();
	m_CompleteCol = cursor.col;
	e.m_PopupOpen = m_CompleteOpen;
}

void ConfigIde::Accept(Document &doc, const Candidate &c)
{
	CodeEditor &e = doc.editor;
	e.ReplaceWordAtCursor(c.text);
	if (c.kind == Candidate::kKey || c.kind == Candidate::kRequired)
	{
		const CodeEditor::Coord at = e.Cursor();
		const std::string &line = e.Line(at.line);
		if (line.find('=', at.col) == std::string::npos)
		{
			e.Insert(" = " + c.value);
			// the value is selected: it is written over
			const CodeEditor::Coord end = e.Cursor();
			if (!c.value.empty())
				e.Select(CodeEditor::Coord{end.line, end.col - int(c.value.size())}, end);
		}
	}
	m_CompleteOpen = false;
	e.m_PopupOpen = false;
	e.Focus();
}

void ConfigIde::DrawCompletion(Document &doc)
{
	if (!m_CompleteOpen || m_Candidates.empty())
		return;
	CodeEditor &e = doc.editor;
	const int count = int(m_Candidates.size());
	const int visible = std::min(count, 12);
	if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
		m_CompleteIndex = (m_CompleteIndex + 1) % count;
	if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
		m_CompleteIndex = (m_CompleteIndex + count - 1) % count;
	if (ImGui::IsKeyPressed(ImGuiKey_PageDown))
		m_CompleteIndex = std::min(count - 1, m_CompleteIndex + visible);
	if (ImGui::IsKeyPressed(ImGuiKey_PageUp))
		m_CompleteIndex = std::max(0, m_CompleteIndex - visible);
	if (ImGui::IsKeyPressed(ImGuiKey_Escape))
	{
		m_CompleteOpen = false;
		e.m_PopupOpen = false;
		return;
	}
	if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter) || ImGui::IsKeyPressed(ImGuiKey_Tab))
	{
		Accept(doc, m_Candidates[m_CompleteIndex]);
		return;
	}

	ImFont *mono = ModernUI::MonoFont();
	const float fontSize = ImGui::GetFontSize() * 0.95f * e.FontScale;
	const float row = std::floor(fontSize * 1.55f);
	float width = 280.f;
	for (int i = 0; i < count && i < 60; ++i)
		width = std::max(width, mono->CalcTextSizeA(fontSize, FLT_MAX, 0.f, m_Candidates[i].text.c_str()).x + row * 2.4f);
	width = std::min(width, 480.f);
	const float height = row * visible + 8.f;
	ImVec2 pos = e.CursorScreen();
	pos.x -= mono->CalcTextSizeA(fontSize, FLT_MAX, 0.f, e.WordAtCursor().c_str()).x + row + 6.f;
	pos.y += 4.f;
	const ImVec2 display = ImGui::GetIO().DisplaySize;
	if (pos.y + height > display.y - 30.f)
		pos.y -= height + e.LineHeight() + 8.f;
	pos.x = std::max(4.f, std::min(pos.x, display.x - width - 340.f));

	const float target = m_CompleteIndex * row;
	if (target < m_CompleteScroll)
		m_CompleteScroll = target;
	if (target + row > m_CompleteScroll + row * visible)
		m_CompleteScroll = target + row - row * visible;

	ImDrawList *draw = ImGui::GetForegroundDrawList();
	const ImVec2 max(pos.x + width, pos.y + height);
	m_CompleteMin = pos;
	m_CompleteMax = max;
	draw->AddRectFilled(ImVec2(pos.x + 3, pos.y + 5), ImVec2(max.x + 5, max.y + 7), IM_COL32(0, 0, 0, 90), 8.f);
	draw->AddRectFilled(pos, max, IM_COL32(30, 31, 37, 252), 7.f);
	draw->AddRect(pos, max, IM_COL32(255, 255, 255, 26), 7.f);

	ImGuiIO &io = ImGui::GetIO();
	const bool inside = io.MousePos.x >= pos.x && io.MousePos.x < max.x && io.MousePos.y >= pos.y && io.MousePos.y < max.y;
	if (inside && io.MouseWheel != 0.f)
	{
		m_CompleteScroll = std::max(0.f, std::min(m_CompleteScroll - io.MouseWheel * row * 3, row * (count - visible)));
		io.MouseWheel = 0.f;
	}
	draw->PushClipRect(ImVec2(pos.x, pos.y + 4), ImVec2(max.x, max.y - 4), true);
	const int first = int(m_CompleteScroll / row);
	const std::string typed = Lower(e.WordAtCursor());
	for (int i = first; i < count && i < first + visible + 1; ++i)
	{
		const Candidate &c = m_Candidates[i];
		const float y = pos.y + 4 + i * row - m_CompleteScroll;
		const ImVec2 a(pos.x + 4, y), b(max.x - 4, y + row);
		const bool hovered = inside && io.MousePos.y >= a.y && io.MousePos.y < b.y;
		if (i == m_CompleteIndex)
			draw->AddRectFilled(a, b, Accent(0.32f), 5.f);
		else if (hovered)
			draw->AddRectFilled(a, b, IM_COL32(255, 255, 255, 14), 5.f);
		const float badge = row * 0.72f;
		KindBadge(draw, ImVec2(a.x + 4, y + (row - badge) * 0.5f), badge, c.kind);
		const float tx = a.x + badge + 12.f, ty = y + (row - fontSize) * 0.5f;
		const size_t at = typed.empty() ? std::string::npos : Lower(c.text).find(typed);
		draw->AddText(mono, fontSize, ImVec2(tx, ty), kTextColor, c.text.c_str());
		if (at != std::string::npos)
		{
			const float x0 = mono->CalcTextSizeA(fontSize, FLT_MAX, 0.f, c.text.c_str(), c.text.c_str() + at).x;
			draw->AddText(mono, fontSize, ImVec2(tx + x0, ty), Accent(), c.text.c_str() + at, c.text.c_str() + at + typed.size());
		}
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		{
			draw->PopClipRect();
			io.MouseClicked[0] = false;
			Accept(doc, c);
			return;
		}
	}
	draw->PopClipRect();
	if (count > visible)
	{
		const float track = height - 12.f, thumb = std::max(18.f, track * visible / count);
		const float t = m_CompleteScroll / (row * (count - visible));
		const float y = pos.y + 6.f + (track - thumb) * t;
		draw->AddRectFilled(ImVec2(max.x - 5, y), ImVec2(max.x - 2, y + thumb), IM_COL32(255, 255, 255, 50), 2.f);
	}
	const Candidate &c = m_Candidates[m_CompleteIndex];
	if (!c.detail.empty() || !c.note.empty())
	{
		const float wrap = 340.f;
		const ImVec2 size = ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), FLT_MAX, wrap, c.detail.c_str());
		const ImVec2 noteSize = c.note.empty() ? ImVec2(0, 0) : ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), FLT_MAX, wrap, c.note.c_str());
		const ImVec2 p(max.x + 6.f, pos.y);
		const ImVec2 q(p.x + std::max(size.x, noteSize.x) + 20.f, p.y + size.y + (c.note.empty() ? 0 : noteSize.y + 8.f) + 16.f);
		draw->AddRectFilled(p, q, IM_COL32(30, 31, 37, 248), 7.f);
		draw->AddRect(p, q, IM_COL32(255, 255, 255, 22), 7.f);
		draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(p.x + 10, p.y + 8), c.kind == Candidate::kRequired ? kWarnColor : kMemberColor,
			c.detail.c_str(), nullptr, wrap);
		if (!c.note.empty())
			draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(p.x + 10, p.y + 16 + size.y), kDimColor, c.note.c_str(), nullptr, wrap);
	}
}

// ================================================================ hints

void ConfigIde::DescribeSection(Document &doc, const std::string &name)
{
	std::string file;
	int line = 0;
	const Ltx::Section *s = doc.world.Find(name, &file, &line);
	ImGui::PushFont(ModernUI::BoldFont());
	ImGui::TextColored(Color(kSectionColor), "[%s]", name.c_str());
	ImGui::PopFont();
	if (!s)
	{
		ImGui::TextColored(Color(kErrorColor), "No such section in the configs");
		return;
	}
	ImGui::TextColored(Color(kDimColor), "%s:%d", file.empty() ? doc.title.c_str() : file.c_str(), line + 1);
	// the parents up
	std::string chain;
	const Ltx::Section *at = s;
	for (int depth = 0; at && !at->parents.empty() && depth < 6; ++depth)
	{
		chain += (chain.empty() ? "" : "  <-  ") + at->parents.front();
		if (at->parents.size() > 1)
			chain += " (+" + std::to_string(at->parents.size() - 1) + ")";
		at = doc.world.Find(at->parents.front());
	}
	if (!chain.empty())
		ImGui::TextColored(Color(kDimColor), "inherits  %s", chain.c_str());
	const LtxLint::Kind kind = doc.world.KindOf(*s);
	if (!kind.clsid.empty() || kind.hud || kind.fixed)
	{
		ImGui::TextColored(Color(kClassColor), "%s", kind.Title().c_str());
		if (!kind.clsidFrom.empty() && Lower(kind.clsidFrom) != Lower(name))
		{
			ImGui::SameLine();
			ImGui::TextColored(Color(kDimColor), "(class of [%s])", kind.clsidFrom.c_str());
		}
	}
	std::map<std::string, const Ltx::Section *> all;
	doc.world.AllKeys(*s, all);
	int children = 0;
	if (m_Project)
	{
		auto c = m_Project->children.find(Lower(name));
		if (c != m_Project->children.end())
			children = int(c->second.size());
	}
	ImGui::TextColored(Color(kDimColor), "%d parameters (%d own)%s", int(all.size()), int(s->entries.size()),
		children ? ("  |  " + std::to_string(children) + " sections inherit it").c_str() : "");
}

void ConfigIde::DescribeKey(const LtxLint::Kind *kind, const std::string &key)
{
	ImGui::PushFont(ModernUI::BoldFont());
	ImGui::TextColored(Color(kMemberColor), "%s", key.c_str());
	ImGui::PopFont();
	if (!HasApi())
	{
		ImGui::TextColored(Color(kDimColor), "Download the classes of the engine to know who reads it");
		return;
	}
	const auto readLine = [&](const ConfigApi::Read *r) {
		std::string who = (r->owner.empty() ? std::string() : r->owner + "::") + r->function;
		ImGui::TextColored(Color(kClassColor), "%s", who.empty() ? "?" : who.c_str());
		ImGui::SameLine();
		std::string more = ConfigApi::TypeLabel(r->type);
		if (!r->target.empty())
			more += "  ->  " + r->target;
		if (!r->section.empty())
			more += "  from [" + r->section + "]";
		else if (!r->from.empty() && r->from != "section")
			more += "  from " + r->from;
		ImGui::TextColored(Color(kDimColor), "%s", more.c_str());
	};
	const ConfigApi::Key *k = kind ? kind->FindKey(key) : nullptr;
	if (k)
	{
		std::string line = ConfigApi::TypeLabel(k->type.empty() ? std::string("string") : k->type);
		if (k->required)
			line += "  |  required: read without a check";
		else if (k->optional)
			line += "  |  optional";
		if (!k->def.empty())
			line += "  |  default " + k->def;
		ImGui::TextColored(Color(k->required ? kWarnColor : kDimColor), "%s", line.c_str());
		std::set<std::string> seen;
		int shown = 0;
		for (const ConfigApi::Read *r : k->reads)
			if (seen.insert(r->owner + r->function + r->target).second && shown++ < 6)
				readLine(r);
		return;
	}
	const std::vector<const ConfigApi::Read *> *reads = m_Api.ReadsOf(key);
	if (reads && !reads->empty())
	{
		if (kind && kind->keys)
			ImGui::TextColored(Color(kWarnColor), "Not read by %s", kind->Title().c_str());
		ImGui::TextColored(Color(kDimColor), "The engine reads it in:");
		std::set<std::string> seen;
		int shown = 0;
		for (const ConfigApi::Read *r : *reads)
			if (seen.insert(r->owner + r->function).second && shown++ < 6)
				readLine(r);
		return;
	}
	if (m_Project && m_Project->scriptKeys.count(key))
		ImGui::TextColored(Color(kDimColor), "The scripts of the game read it");
	else if (m_Api.Mentioned(key))
		ImGui::TextColored(Color(kDimColor), "The engine names it in its code, not by a direct reading");
	else
		ImGui::TextColored(Color(kDimColor), "Neither the engine nor the scripts read this parameter");
}

void ConfigIde::DescribeClsid(const std::string &id)
{
	ImGui::PushFont(ModernUI::BoldFont());
	ImGui::TextColored(Color(kClassColor), "%s", id.c_str());
	ImGui::PopFont();
	if (const ConfigApi::ClassId *c = HasApi() ? m_Api.FindClsid(id) : nullptr)
	{
		ImGui::Text("client  %s", c->client.empty() ? "-" : c->client.c_str());
		ImGui::Text("server  %s", c->server.empty() ? "-" : c->server.c_str());
		if (!c->script.empty())
			ImGui::TextColored(Color(kDimColor), "clsid.%s in the scripts", c->script.c_str());
		const std::vector<ConfigApi::Key> &keys = m_Api.KeysOf(id);
		int required = 0;
		for (const ConfigApi::Key &k : keys)
			required += k.required;
		ImGui::TextColored(Color(kDimColor), "%d parameters, %d required", int(keys.size()), required);
		return;
	}
	if (const Ltx::ScriptClass *sc = m_Project ? m_Project->FindScriptClass(id) : nullptr)
	{
		ImGui::TextColored(Color(kDimColor), "Registered by the scripts: %s:%d", sc->file.c_str(), sc->line);
		if (!sc->client.empty())
			ImGui::Text("client  %s", sc->client.c_str());
		if (!sc->server.empty())
			ImGui::Text("server  %s", sc->server.c_str());
		return;
	}
	ImGui::TextColored(Color(kErrorColor), HasApi() ? "The engine has no such class" : "Download the classes of the engine to know it");
}

bool ConfigIde::Describe(Document &doc, const std::string &word, CodeEditor::Coord at)
{
	Parse(doc);
	const std::string &s = doc.editor.Line(at.line);
	const Ltx::Line p = Ltx::Split(s);
	if (p.kind == Ltx::Line::kSection)
	{
		DescribeSection(doc, word);
		return true;
	}
	if (p.kind != Ltx::Line::kEntry)
		return false;
	const size_t eq = s.find('=');
	if (eq == std::string::npos || at.col < int(eq))
	{
		std::string key = word;
		if (!key.empty() && key[0] == '!')
			key.erase(0, 1);
		DescribeKey(KindAt(doc, at.line), key);
		// the value the parents give
		if (const Ltx::Section *section = SectionAt(doc, at.line))
			for (const std::string &parent : section->parents)
				if (const Ltx::Section *ps = doc.world.Find(parent))
				{
					const Ltx::Section *from = nullptr;
					if (const Ltx::Entry *v = doc.world.Value(*ps, key, &from))
					{
						ImGui::Separator();
						ImGui::TextColored(Color(kDimColor), "Overrides [%s]: %s", from ? from->name.c_str() : parent.c_str(), v->value.c_str());
						break;
					}
				}
		return true;
	}
	std::string key = s.substr(p.nameCol, p.nameEnd - p.nameCol);
	if (key == "class")
	{
		DescribeClsid(word);
		return true;
	}
	if (doc.world.Exists(word))
	{
		DescribeSection(doc, word);
		return true;
	}
	return false;
}

void ConfigIde::DrawHover(Document &doc)
{
	std::string word, qualifier;
	ImVec2 screen;
	CodeEditor::Coord at;
	if (m_CompleteOpen || ImGui::IsAnyMouseDown() || !doc.editor.HoveredWord(word, qualifier, screen, &at))
	{
		m_HoverKey.clear();
		return;
	}
	const std::string key = word + std::to_string(int(screen.x)) + ":" + std::to_string(int(screen.y));
	if (key != m_HoverKey)
	{
		m_HoverKey = key;
		m_HoverStart = ImGui::GetTime();
		return;
	}
	if (ImGui::GetTime() - m_HoverStart < 0.35)
		return;
	// the marks of the problems speak for themselves
	for (const CodeEditor::Marker &m : doc.errors)
		if (m.line == at.line && (m.col < 0 || (at.col >= m.col && at.col < m.col + std::max(1, m.length))))
			return;
	ImGui::SetNextWindowPos(ImVec2(screen.x, screen.y + 4.f));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 8));
	ImGui::BeginTooltip();
	Describe(doc, word, at);
	ImGui::EndTooltip();
	ImGui::PopStyleVar();
}

void ConfigIde::AddMissing(Document &doc)
{
	Parse(doc);
	const int line = doc.editor.Cursor().line;
	const Ltx::Section *section = SectionAt(doc, line);
	const LtxLint::Kind *kind = KindAt(doc, line);
	if (!section || !kind || !kind->keys)
	{
		ELog.Msg(mtInformation, "Config Editor: the engine reads nothing it knows from this section");
		return;
	}
	std::map<std::string, const Ltx::Section *> all;
	doc.world.AllKeys(*section, all);
	std::string text;
	for (const ConfigApi::Key &k : *kind->keys)
		if (k.required && !all.count(k.name) && k.name != "class")
			text += "\n" + k.name + " = " + Template(k);
	if (text.empty())
	{
		ELog.Msg(mtInformation, "Config Editor: [%s] has everything the engine needs", section->name.c_str());
		return;
	}
	int last = section->line;
	for (const Ltx::Entry &e : section->entries)
		last = std::max(last, e.line);
	doc.editor.SetCursor(CodeEditor::Coord{last, int(doc.editor.Line(last).size())});
	doc.editor.Insert(text);
	doc.editor.Focus();
}

void ConfigIde::InsertParameter(const ConfigApi::Key &key)
{
	Document *doc = Active();
	if (!doc)
		return;
	CodeEditor &e = doc->editor;
	const CodeEditor::Coord c = e.Cursor();
	const std::string &line = e.Line(c.line);
	const std::string text = key.name + " = " + Template(key);
	if (line.find_first_not_of(" \t") == std::string::npos)
		e.Insert(text);
	else
	{
		e.SetCursor(CodeEditor::Coord{c.line, int(line.size())});
		e.Insert("\n" + text);
	}
	e.Focus();
}

// ================================================================ the frame

void ConfigIde::HandleShortcuts()
{
	ImGuiIO &io = ImGui::GetIO();
	const bool ctrl = io.KeyCtrl, shift = io.KeyShift;
	Document *doc = Active();
	const auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); };
	if (ctrl && pressed(ImGuiKey_S))
		shift ? (void)SaveAll() : (void)SaveActive();
	else if (ctrl && pressed(ImGuiKey_N))
		NewDocument();
	else if (ctrl && pressed(ImGuiKey_O))
	{
		const std::wstring path = PickFile(false, m_Root, L"");
		if (!path.empty())
			Open(path);
	}
	else if (ctrl && shift && pressed(ImGuiKey_F))
	{
		if (doc && doc->editor.HasSelection())
			strncpy_s(m_SearchText, doc->editor.Selected().c_str(), _TRUNCATE);
		m_SearchFocus = true;
	}
	else if (ctrl && (pressed(ImGuiKey_F) || pressed(ImGuiKey_H)) && doc)
	{
		m_FindOpen = true;
		m_FindMode = pressed(ImGuiKey_H) ? 1 : 0;
		m_FindFocus = true;
		if (doc->editor.HasSelection() && doc->editor.Selected().find('\n') == std::string::npos)
			strncpy_s(m_FindText, doc->editor.Selected().c_str(), _TRUNCATE);
	}
	else if (ctrl && pressed(ImGuiKey_G) && doc)
	{
		m_FindOpen = true;
		m_FindMode = 2;
		m_FindFocus = true;
		m_LineText[0] = 0;
	}
	else if (pressed(ImGuiKey_F3) && doc && m_FindText[0])
	{
		doc->editor.SetSearch(m_FindText, m_FindCase, m_FindWord);
		doc->editor.FindNext(shift);
	}
	else if (ctrl && pressed(ImGuiKey_W) && doc)
		Close(m_Active);
	else if (ctrl && pressed(ImGuiKey_Tab) && m_Docs.size() > 1)
		Activate((m_Active + (shift ? int(m_Docs.size()) - 1 : 1)) % int(m_Docs.size()));
	else if (ctrl && pressed(ImGuiKey_Space) && doc)
		m_CompleteForced = true;
	else if (ctrl && shift && pressed(ImGuiKey_M) && doc)
		AddMissing(*doc);
	else if (pressed(ImGuiKey_F12) && doc)
	{
		const CodeEditor::Coord c = doc->editor.Cursor();
		const std::string &line = doc->editor.Line(c.line);
		const auto word = [](char ch) { return std::isalnum((unsigned char)ch) || ch == '_' || ch == '.' || ch == '-'; };
		int a = c.col, b = c.col;
		while (a > 0 && word(line[a - 1]))
			--a;
		while (b < int(line.size()) && word(line[b]))
			++b;
		if (b > a)
			GoTo(*doc, line.substr(a, b - a));
	}
	else if (ctrl && (pressed(ImGuiKey_Equal) || pressed(ImGuiKey_KeypadAdd)))
		m_FontScale = std::min(2.5f, m_FontScale + 0.1f);
	else if (ctrl && (pressed(ImGuiKey_Minus) || pressed(ImGuiKey_KeypadSubtract)))
		m_FontScale = std::max(0.6f, m_FontScale - 0.1f);
	else if (ctrl && pressed(ImGuiKey_0))
		m_FontScale = 1.f;
}

void ConfigIde::DrawFindBar(Document &doc)
{
	CodeEditor &e = doc.editor;
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 5));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6, 6));
	ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + 8, ImGui::GetCursorPosY() + 6));
	if (m_FindMode == 2)
	{
		ImGui::AlignTextToFramePadding();
		IconText("ArrowRight", "Go to line", kDimColor);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(120);
		if (m_FindFocus)
		{
			ImGui::SetKeyboardFocusHere();
			m_FindFocus = false;
		}
		const bool enter = ImGui::InputTextWithHint("##line", "line", m_LineText, sizeof(m_LineText),
			ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
		ImGui::SameLine();
		ImGui::TextColored(Color(kDimColor), "of %d", e.LineCount());
		if (enter && m_LineText[0])
		{
			e.GoToLine(std::max(0, atoi(m_LineText) - 1));
			m_FindOpen = false;
		}
	}
	else
	{
		ImGui::SetNextItemWidth(280);
		if (m_FindFocus)
		{
			ImGui::SetKeyboardFocusHere();
			m_FindFocus = false;
		}
		const bool enter =
			ImGui::InputTextWithHint("##find", "Find", m_FindText, sizeof(m_FindText), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
		if (enter)
		{
			e.FindNext(ImGui::GetIO().KeyShift);
			ImGui::SetKeyboardFocusHere(-1);
		}
		e.SetSearch(m_FindText, m_FindCase, m_FindWord);
		ImGui::SameLine();
		Toggle("Aa", m_FindCase, "Match case");
		ImGui::SameLine();
		Toggle("W", m_FindWord, "Whole word");
		ImGui::SameLine();
		if (IconButton("prev", "ArrowUp", "Previous (Shift+F3)", m_FindText[0] != 0))
			e.FindNext(true);
		ImGui::SameLine();
		if (IconButton("next", "ArrowDown", "Next (F3)", m_FindText[0] != 0))
			e.FindNext(false);
		ImGui::SameLine();
		const int current = e.CurrentMatch();
		ImGui::AlignTextToFramePadding();
		if (!m_FindText[0])
			ImGui::TextColored(Color(kDimColor), " ");
		else if (!e.MatchCount())
			ImGui::TextColored(ImVec4(1.f, 0.45f, 0.45f, 1.f), "No results");
		else if (current >= 0)
			ImGui::TextColored(Color(kDimColor), "%d of %d", current + 1, e.MatchCount());
		else
			ImGui::TextColored(Color(kDimColor), "%d found", e.MatchCount());
		ImGui::SameLine();
		if (IconButton("mode", "Swap", "Replace (Ctrl+H)", true, m_FindMode == 1))
			m_FindMode = m_FindMode == 1 ? 0 : 1;
		if (m_FindMode == 1)
		{
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 8);
			ImGui::SetNextItemWidth(280);
			const bool replace =
				ImGui::InputTextWithHint("##replace", "Replace with", m_ReplaceText, sizeof(m_ReplaceText), ImGuiInputTextFlags_EnterReturnsTrue);
			ImGui::SameLine();
			if (ImGui::Button("Replace") || replace)
				e.ReplaceOne(m_ReplaceText);
			ImGui::SameLine();
			if (ImGui::Button("Replace all"))
			{
				const int n = e.ReplaceAll(m_ReplaceText);
				ELog.Msg(mtInformation, "Config Editor: %d replaced", n);
			}
		}
	}
	ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::GetFrameHeight() - 12);
	if (IconButton("close", "Close", "Close (Esc)") || (ImGui::IsKeyPressed(ImGuiKey_Escape) && ImGui::GetIO().WantTextInput && !e.Focused()))
	{
		m_FindOpen = false;
		e.Focus();
	}
	ImGui::PopStyleVar(2);
	ImGui::Dummy(ImVec2(0, 2));
}

void ConfigIde::DrawStatus(Document *doc, const ImVec2 &min, const ImVec2 &max)
{
	ImDrawList *draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled(min, max, IM_COL32(20, 21, 25, 255));
	draw->AddLine(min, ImVec2(max.x, min.y), IM_COL32(255, 255, 255, 14));
	const float y = min.y + (max.y - min.y - ImGui::GetFontSize()) * 0.5f;
	char left[256] = {}, right[256] = {};
	std::string where;
	if (doc)
	{
		const CodeEditor::Coord c = doc->editor.Cursor();
		const std::string &line = doc->editor.Line(c.line);
		int column = 1;
		for (int i = 0; i < c.col && i < int(line.size()); ++i)
			column += line[i] == '\t' ? 4 - (column - 1) % 4 : ((line[i] & 0xC0) != 0x80);
		sprintf_s(left, "Ln %d, Col %d", c.line + 1, column);
		sprintf_s(right, "%s%s   %s   LTX   %d%%", doc->encoding.utf8 ? "UTF-8" : "Windows-1251", doc->encoding.bom ? " BOM" : "",
			doc->encoding.crlf ? "CRLF" : "LF", int(m_FontScale * 100.f + 0.5f));
		// the section of the cursor and what reads it
		if (const Ltx::Section *s = SectionAt(*doc, c.line))
		{
			where = "[" + s->name + "]";
			if (const LtxLint::Kind *k = KindAt(*doc, c.line))
				if (!k->clsid.empty() || k->hud || k->fixed)
					where += "  " + k->Title();
		}
	}
	float x = min.x + 12.f;
	int errorCount = 0, warningCount = 0;
	if (doc)
		for (const CodeEditor::Marker &m : doc->errors)
			++(m.warning ? warningCount : errorCount);
	if (doc && !doc->errors.empty())
	{
		const auto counter = [&](const char *icon, int n, ImU32 color) {
			if (!n)
				return;
			ModernUI::DrawPath(ModernUI::IconPath(icon), ImVec2(x, y), ImGui::GetFontSize(), color, draw);
			x += ImGui::GetFontSize() + 4.f;
			char text[32];
			sprintf_s(text, "%d", n);
			draw->AddText(ImVec2(x, y), color, text);
			x += ImGui::CalcTextSize(text).x + 12.f;
		};
		counter("Error", errorCount, kErrorColor);
		counter("Warning", warningCount, kWarnColor);
		x += 2.f;
	}
	else if (doc)
	{
		ModernUI::DrawPath(ModernUI::IconPath("Check"), ImVec2(x, y), ImGui::GetFontSize(), kOkColor, draw);
		x += ImGui::GetFontSize() + 14.f;
	}
	draw->AddText(ImVec2(x, y), kDimColor, left);
	x += ImGui::CalcTextSize(left).x + 18.f;
	const ScriptApi::Engine *engine = ScriptApi::FindEngine(m_Engine);
	std::string api = engine ? std::string(engine->title) : std::string();
	if (m_Fetcher.Busy())
		api += "  |  downloading " + std::to_string(int(m_Fetcher.Progress() * 100)) + "%";
	else if (!HasApi())
		api += "  |  no classes";
	const std::string all = std::string(right) + "     " + api;
	const float w = ImGui::CalcTextSize(all.c_str()).x;
	if (!where.empty())
	{
		draw->PushClipRect(ImVec2(x, min.y), ImVec2(max.x - w - 24.f, max.y), true);
		draw->AddText(ImVec2(x, y), kClassColor, where.c_str());
		draw->PopClipRect();
	}
	draw->AddText(ImVec2(max.x - w - 12.f, y), kDimColor, all.c_str());
}

void ConfigIde::DrawWelcome(const ImVec2 &min, const ImVec2 &max)
{
	const float width = std::min(560.f, max.x - min.x - 40.f);
	const float x = min.x + (max.x - min.x - width) * 0.5f;
	const float top = min.y + std::max(30.f, (max.y - min.y) * 0.16f);
	ImGui::SetCursorScreenPos(ImVec2(x, top));
	ImGui::BeginGroup();
	ImGui::PushFont(ModernUI::BoldFont());
	ImGui::SetWindowFontScale(1.9f);
	ImGui::TextUnformatted("Config Editor");
	ImGui::SetWindowFontScale(1.f);
	ImGui::PopFont();
	ImGui::TextColored(Color(kDimColor), "The configs of the game with the classes of its engine and what they read");
	ImGui::Dummy(ImVec2(0, 14));
	const auto action = [&](const char *icon, const char *label, const char *keys) -> bool {
		ImGui::PushID(label);
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const float h = ImGui::GetFrameHeight() + 10.f;
		const bool clicked = ImGui::InvisibleButton("##a", ImVec2(width, h));
		ImDrawList *draw = ImGui::GetWindowDrawList();
		if (ImGui::IsItemHovered())
			draw->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + h), IM_COL32(255, 255, 255, 12), 7.f);
		const float s = ImGui::GetFontSize() + 2;
		ModernUI::DrawPath(ModernUI::IconPath(icon), ImVec2(pos.x + 10, pos.y + (h - s) * 0.5f), s, Accent(), draw);
		draw->AddText(ImVec2(pos.x + 20 + s, pos.y + (h - ImGui::GetFontSize()) * 0.5f), kTextColor, label);
		if (keys)
		{
			const float kw = ImGui::CalcTextSize(keys).x;
			draw->AddText(ImVec2(pos.x + width - kw - 12, pos.y + (h - ImGui::GetFontSize()) * 0.5f), kDimColor, keys);
		}
		ImGui::PopID();
		return clicked;
	};
	if (action("Plus", "New config", "Ctrl+N"))
		NewDocument();
	if (action("Folder", "Open a config...", "Ctrl+O"))
	{
		const std::wstring path = PickFile(false, m_Root, L"");
		if (!path.empty())
			Open(path);
	}
	if (action("Layers", "Choose the configs folder...", nullptr))
	{
		const std::wstring folder = PickFolder(m_Root);
		if (!folder.empty())
			SetRoot(folder);
	}
	if (!HasApi() && !m_Fetcher.Busy())
	{
		const ScriptApi::Engine *engine = ScriptApi::FindEngine(m_Engine);
		const std::string label = std::string("Download the classes of ") + (engine ? engine->title : "the engine");
		if (action("Download", label.c_str(), nullptr))
			FetchApi();
	}
	if (!m_Recent.empty())
	{
		ImGui::Dummy(ImVec2(0, 12));
		ImGui::TextColored(Color(kDimColor), "Recent");
		int shown = 0;
		for (size_t i = 0; i < m_Recent.size() && shown < 7; ++i)
		{
			if (!ScriptProject::Exists(m_Recent[i]))
				continue;
			++shown;
			const std::string name = Narrow(ScriptProject::FileName(m_Recent[i]));
			const std::string folder = Narrow(ScriptProject::Folder(m_Recent[i]));
			ImGui::PushID(int(i));
			const ImVec2 pos = ImGui::GetCursorScreenPos();
			const float h = ImGui::GetTextLineHeight() + 8;
			if (ImGui::InvisibleButton("##r", ImVec2(width, h)))
			{
				const std::wstring path = m_Recent[i];
				ImGui::PopID();
				Open(path);
				break;
			}
			ImDrawList *draw = ImGui::GetWindowDrawList();
			if (ImGui::IsItemHovered())
				draw->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + h), IM_COL32(255, 255, 255, 10), 5.f);
			draw->AddText(ImVec2(pos.x + 10, pos.y + 4), kSectionColor, name.c_str());
			const float nw = ImGui::CalcTextSize(name.c_str()).x;
			draw->PushClipRect(pos, ImVec2(pos.x + width - 6, pos.y + h), true);
			draw->AddText(ImVec2(pos.x + 22 + nw, pos.y + 4), kDimColor, folder.c_str());
			draw->PopClipRect();
			ImGui::PopID();
		}
	}
	ImGui::Dummy(ImVec2(0, 16));
	ImGui::PushTextWrapPos(x + width);
	ImGui::TextColored(Color(kDimColor),
		"Ctrl+Space parameters, classes and sections   |   Ctrl+click or F12 go to the section or to the code of the engine   |   "
		"Ctrl+Shift+M add what the engine needs   |   Ctrl+F find   |   Ctrl+Shift+F find in files   |   Ctrl+/ comment");
	ImGui::PopTextWrapPos();
	ImGui::EndGroup();
}

void ConfigIde::ReloadExternalChanges()
{
	static double nextCheck = 0.0;
	if (ImGui::GetTime() < nextCheck) return;
	nextCheck = ImGui::GetTime() + 1.0;
	static std::wstring watchedRoot;
	static HANDLE watch = INVALID_HANDLE_VALUE;
	if (watchedRoot != m_Root)
	{
		if (watch != INVALID_HANDLE_VALUE) FindCloseChangeNotification(watch);
		watchedRoot = m_Root;
		watch = m_Root.empty() ? INVALID_HANDLE_VALUE : FindFirstChangeNotificationW(m_Root.c_str(), TRUE,
			FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE);
	}
	if (watch != INVALID_HANDLE_VALUE && WaitForSingleObject(watch, 0) == WAIT_OBJECT_0)
	{
		FindNextChangeNotification(watch);
		if (!m_Indexer.Busy()) Reindex();
	}
	bool changed = false;
	for (auto &entry : m_Docs)
	{
		Document &doc = *entry;
		const auto stamp = ExternalFileStamp(doc.path);
		if (!stamp || stamp == doc.diskWriteTime || doc.editor.IsModified()) continue;
		std::string text;
		ScriptProject::Encoding encoding;
		if (!ScriptProject::ReadText(doc.path, text, encoding)) continue;
		const CodeEditor::Coord cursor = doc.editor.Cursor();
		doc.editor.SetText(text);
		doc.editor.SetCursor(cursor);
		doc.encoding = encoding;
		doc.diskWriteTime = stamp;
		doc.parsedVersion = ~0u;
		doc.checked = ~0u;
		Check(doc, true);
		changed = true;
		ELog.Msg(mtInformation, "Config Editor: reloaded %s", Narrow(doc.path).c_str());
	}
	if (changed) Reindex();
}

void ConfigIde::DrawCentral(const ImVec2 &min, const ImVec2 &max)
{
	ReloadExternalChanges();
	if (std::shared_ptr<Ltx::Index> index = m_Indexer.Take())
	{
		m_Project = index;
		RecolorAll();
	}
	bool fetched = false;
	if (m_Fetcher.Finished(fetched, m_FetchError))
	{
		if (fetched && m_Fetcher.EngineId() == m_Engine)
		{
			LoadApi();
			m_FetchError.clear();
		}
	}
	for (auto &doc : m_Docs)
		doc->editor.FontScale = m_FontScale;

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
			ImGui::ColorConvertFloat4ToU32(ImVec4(0.086f, 0.09f, 0.106f, 1.f)));
	ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.086f, 0.09f, 0.106f, 1.f));
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
								   ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoScrollWithMouse |
								   ImGuiWindowFlags_NoNav;
	ImGui::Begin("###ConfigCentral", nullptr, flags);
	ImGui::PopStyleVar(3);

	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) || WantsKeyboard() || !ImGui::GetIO().WantTextInput)
		HandleShortcuts();
	if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::GetIO().KeyCtrl && ImGui::GetIO().MouseWheel != 0.f)
	{
		m_FontScale = std::max(0.6f, std::min(2.5f, m_FontScale + ImGui::GetIO().MouseWheel * 0.1f));
		ImGui::GetIO().MouseWheel = 0.f;
	}

	if (m_Docs.empty())
	{
		DrawWelcome(min, max);
		ImGui::End();
		ImGui::PopStyleColor();
		return;
	}

	ImGui::SetCursorPos(ImVec2(6, 4));
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 6));
	int closeRequest = -1;
	if (ImGui::BeginTabBar("##configs", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll | ImGuiTabBarFlags_TabListPopupButton))
	{
		for (int i = 0; i < int(m_Docs.size()); ++i)
		{
			Document &doc = *m_Docs[i];
			bool open = true;
			ImGuiTabItemFlags tabFlags = doc.editor.IsModified() ? ImGuiTabItemFlags_UnsavedDocument : 0;
			if (m_SelectTab == i)
				tabFlags |= ImGuiTabItemFlags_SetSelected;
			const std::string label = doc.title + "###cfg" + std::to_string(doc.id);
			bool broken = false;
			for (const CodeEditor::Marker &m : doc.errors)
				broken |= !m.warning;
			if (broken)
				ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 0.55f, 0.55f, 1.f));
			const bool selected = ImGui::BeginTabItem(label.c_str(), &open, tabFlags);
			if (broken)
				ImGui::PopStyleColor();
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("%s", doc.path.empty() ? "Not saved yet" : Narrow(doc.path).c_str());
			if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Middle))
				closeRequest = i;
			if (selected)
			{
				if (m_SelectTab < 0 && m_Active != i)
				{
					m_Active = i;
					m_CompleteOpen = false;
					doc.editor.Focus();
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

	Document *doc = Active();
	if (doc)
	{
		if (m_FindOpen)
			DrawFindBar(*doc);
		else
			doc->editor.SetSearch(std::string(), false, false);
		const float statusHeight = ImGui::GetFrameHeight() + 2.f;
		const ImVec2 cursor = ImGui::GetCursorScreenPos();
		const float height = max.y - cursor.y - statusHeight;
		ImGui::SetCursorScreenPos(ImVec2(min.x, cursor.y));
		const std::string id = "##cfgeditor" + std::to_string(doc->id);
		doc->editor.m_PopupOpen = m_CompleteOpen;
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		doc->editor.BlockMouse = m_CompleteOpen && mouse.x >= m_CompleteMin.x && mouse.x < m_CompleteMax.x && mouse.y >= m_CompleteMin.y &&
								 mouse.y < m_CompleteMax.y;
		Parse(*doc);
		doc->editor.Render(id.c_str(), ImVec2(max.x - min.x, height));
		Parse(*doc); // what was typed
		UpdateCompletion(*doc);
		if (doc->editor.Focused() || m_CompleteOpen)
			DrawCompletion(*doc);
		if (!m_CompleteOpen)
			DrawHover(*doc);
		Check(*doc);
		DrawStatus(doc, ImVec2(min.x, max.y - statusHeight), max);
	}
	ImGui::End();
	ImGui::PopStyleColor();

	if (closeRequest >= 0)
		Close(closeRequest);
}

// ================================================================ menus and the toolbar

void ConfigIde::DrawMenu()
{
	if (!ImGui::BeginMainMenuBar())
		return;
	Document *doc = Active();
	if (ImGui::BeginMenu("File"))
	{
		if (ImGui::MenuItem("New config", "Ctrl+N"))
			NewDocument();
		if (ImGui::MenuItem("Open...", "Ctrl+O"))
		{
			const std::wstring path = PickFile(false, m_Root, L"");
			if (!path.empty())
				Open(path);
		}
		if (ImGui::BeginMenu("Open recent", !m_Recent.empty()))
		{
			for (size_t i = 0; i < m_Recent.size(); ++i)
				if (ImGui::MenuItem(Narrow(m_Recent[i]).c_str()))
				{
					const std::wstring path = m_Recent[i];
					Open(path);
					break;
				}
			ImGui::EndMenu();
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Save", "Ctrl+S", false, doc != nullptr))
			SaveActive();
		if (ImGui::MenuItem("Save as...", nullptr, false, doc != nullptr))
			Save(*doc, true);
		if (ImGui::MenuItem("Save all", "Ctrl+Shift+S", false, AnyModified()))
			SaveAll();
		ImGui::Separator();
		if (ImGui::MenuItem("Close", "Ctrl+W", false, doc != nullptr))
			Close(m_Active);
		if (ImGui::MenuItem("Close all", nullptr, false, !m_Docs.empty()))
			while (!m_Docs.empty() && Close(0))
				;
		ImGui::Separator();
		if (ImGui::MenuItem("Configs folder..."))
		{
			const std::wstring folder = PickFolder(m_Root);
			if (!folder.empty())
				SetRoot(folder);
		}
		if (ImGui::MenuItem("Show in Explorer", nullptr, false, doc && !doc->path.empty()))
			ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"/select,\"" + doc->path + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("Edit"))
	{
		const bool on = doc != nullptr;
		if (ImGui::MenuItem("Undo", "Ctrl+Z", false, on && doc->editor.CanUndo()))
			doc->editor.Undo();
		if (ImGui::MenuItem("Redo", "Ctrl+Y", false, on && doc->editor.CanRedo()))
			doc->editor.Redo();
		ImGui::Separator();
		if (ImGui::MenuItem("Cut", "Ctrl+X", false, on))
			doc->editor.Cut();
		if (ImGui::MenuItem("Copy", "Ctrl+C", false, on))
			doc->editor.Copy();
		if (ImGui::MenuItem("Paste", "Ctrl+V", false, on))
			doc->editor.Paste();
		if (ImGui::MenuItem("Select all", "Ctrl+A", false, on))
			doc->editor.SelectAll();
		ImGui::Separator();
		if (ImGui::MenuItem("Find", "Ctrl+F", false, on))
			m_FindOpen = true, m_FindMode = 0, m_FindFocus = true;
		if (ImGui::MenuItem("Replace", "Ctrl+H", false, on))
			m_FindOpen = true, m_FindMode = 1, m_FindFocus = true;
		if (ImGui::MenuItem("Find in files", "Ctrl+Shift+F"))
			m_SearchFocus = true;
		if (ImGui::MenuItem("Go to line", "Ctrl+G", false, on))
			m_FindOpen = true, m_FindMode = 2, m_FindFocus = true;
		ImGui::Separator();
		if (ImGui::MenuItem("Add the parameters the engine needs", "Ctrl+Shift+M", false, on && HasApi()))
			AddMissing(*doc);
		if (ImGui::MenuItem("Toggle comment", "Ctrl+/", false, on))
			doc->editor.ToggleComment();
		if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, on))
			doc->editor.DuplicateLine();
		if (ImGui::MenuItem("Delete line", "Ctrl+Shift+K", false, on))
			doc->editor.DeleteLine();
		if (ImGui::MenuItem("Move lines up", "Alt+Up", false, on))
			doc->editor.MoveLines(-1);
		if (ImGui::MenuItem("Move lines down", "Alt+Down", false, on))
			doc->editor.MoveLines(1);
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("View"))
	{
		if (ImGui::MenuItem("Bigger text", "Ctrl+="))
			m_FontScale = std::min(2.5f, m_FontScale + 0.1f);
		if (ImGui::MenuItem("Smaller text", "Ctrl+-"))
			m_FontScale = std::max(0.6f, m_FontScale - 0.1f);
		if (ImGui::MenuItem("Normal size", "Ctrl+0"))
			m_FontScale = 1.f;
		ImGui::Separator();
		if (ImGui::MenuItem("Read the configs again"))
			Reindex();
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("Classes"))
	{
		for (const ScriptApi::Engine &e : ScriptApi::Engines())
		{
			const std::string label = std::string(e.title) + "  (" + e.subtitle + ")";
			const bool cached = ScriptProject::Exists(ApiCache(e.id));
			if (ImGui::MenuItem(label.c_str(), cached ? "downloaded" : nullptr, m_Engine == e.id))
				SelectEngine(e.id);
		}
		ImGui::Separator();
		if (ImGui::MenuItem(HasApi() ? "Update from GitHub" : "Download from GitHub", nullptr, false, !m_Fetcher.Busy()))
			FetchApi();
		if (ImGui::MenuItem("Cancel the download", nullptr, false, m_Fetcher.Busy()))
			m_Fetcher.Cancel();
		const ScriptApi::Engine *engine = ScriptApi::FindEngine(m_Engine);
		if (ImGui::MenuItem("Open the sources on GitHub", nullptr, false, engine != nullptr))
			OpenUrl(std::string("https://github.com/") + engine->repo + "/tree/" + engine->ref);
		ImGui::EndMenu();
	}
	ImGui::EndMainMenuBar();
}

void ConfigIde::DrawToolbarExtras()
{
	Document *doc = Active();
	if (Workspaces::ToolbarButton("New", "Plus", false, "New config (Ctrl+N)"))
		NewDocument();
	if (Workspaces::ToolbarButton("Open", "Folder", false, "Open a config (Ctrl+O)"))
	{
		const std::wstring path = PickFile(false, m_Root, L"");
		if (!path.empty())
			Open(path);
	}
	if (Workspaces::ToolbarButton("Save", "Save", false, "Save (Ctrl+S)", doc && (doc->editor.IsModified() || doc->path.empty())))
		SaveActive();
	if (Workspaces::ToolbarButton("Save all", "Copy", false, "Save every config (Ctrl+Shift+S)", AnyModified()))
		SaveAll();
	if (Workspaces::ToolbarButton("Find", "Search", m_FindOpen, "Find in this config (Ctrl+F)", doc != nullptr))
	{
		m_FindOpen = !m_FindOpen;
		m_FindMode = 0;
		m_FindFocus = m_FindOpen;
	}
	if (Workspaces::ToolbarButton("Complete", "Wand", false, "Add the parameters the engine needs to this section (Ctrl+Shift+M)", doc && HasApi()))
		AddMissing(*doc);
	const ScriptApi::Engine *engine = ScriptApi::FindEngine(m_Engine);
	std::string status = engine ? std::string(engine->title) : std::string("No engine");
	if (m_Fetcher.Busy())
		status += "  |  " + m_Fetcher.Status();
	else if (HasApi())
		status += "  |  " + std::to_string(m_ApiData->clsids.size()) + " classes, " + std::to_string(m_Api.AllKeys().size()) + " parameters";
	else
		status += "  |  classes not downloaded";
	if (m_Project)
		status += "  |  " + std::to_string(m_Project->sections.size()) + " sections";
	if (doc)
	{
		int errors = 0;
		for (auto &d : m_Docs)
			errors += int(d->errors.size());
		status += errors ? "  |  " + std::to_string(errors) + " problems" : "  |  no problems";
	}
	Workspaces::ToolbarStatus(status.c_str());
}

// ================================================================ panels

void ConfigIde::DrawPanels()
{
	DrawFiles();
	DrawOutline();
	DrawClasses();
	DrawProblems();
	DrawSearch();
}

void ConfigIde::DrawFiles()
{
	if (!ImGui::Begin("Configs###ConfigFiles"))
	{
		ImGui::End();
		return;
	}
	const std::string root = m_Root.empty() ? std::string("No folder") : Narrow(m_Root);
	ImGui::PushTextWrapPos(0);
	ImGui::TextColored(Color(kDimColor), "%s", root.c_str());
	ImGui::PopTextWrapPos();
	ImGui::SetNextItemWidth(-(ImGui::GetFrameHeight() * 2 + 6));
	ImGui::InputTextWithHint("##filter", "Filter configs", m_FileFilter, sizeof(m_FileFilter));
	ImGui::SameLine(0, 4);
	if (IconButton("root", "Folder", "Choose the folder of the configs"))
	{
		const std::wstring folder = PickFolder(m_Root);
		if (!folder.empty())
			SetRoot(folder);
	}
	ImGui::SameLine(0, 2);
	if (IconButton("reindex", "Refresh", "Read the folder again", !m_Indexer.Busy()))
		Reindex();
	ImGui::Separator();
	if (m_Indexer.Busy() && !m_Project)
	{
		ImGui::TextColored(Color(kDimColor), "Reading the configs...");
		ImGui::End();
		return;
	}
	if (!m_Project || m_Project->files.empty())
	{
		ImGui::PushTextWrapPos(0);
		ImGui::TextColored(Color(kDimColor), m_Root.empty() ? "Choose the folder of the configs: gamedata\\configs of the game or of the mod."
															: "There are no .ltx files in this folder.");
		ImGui::PopTextWrapPos();
		ImGui::End();
		return;
	}
	ImGui::BeginChild("##files");
	const std::string filter = Lower(m_FileFilter);
	const auto fileRow = [&](const Ltx::File &file, const std::string &label) {
		bool open = false, modified = false;
		for (auto &d : m_Docs)
			if (_wcsicmp(d->path.c_str(), file.path.c_str()) == 0)
				open = true, modified = d->editor.IsModified();
		const Document *active = Active();
		const bool current = active && _wcsicmp(active->path.c_str(), file.path.c_str()) == 0;
		ImGui::PushStyleColor(ImGuiCol_Text, Color(open ? kSectionColor : kTextColor));
		const std::string text = label + (modified ? "  *" : "") + "##" + file.relative;
		if (ImGui::Selectable(text.c_str(), current))
			Open(file.path);
		ImGui::PopStyleColor();
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s\n%d sections", file.relative.c_str(), int(file.sections.size()));
	};
	if (!filter.empty())
	{
		for (const Ltx::File &file : m_Project->files)
			if (Lower(file.relative).find(filter) != std::string::npos)
				fileRow(file, file.relative);
	}
	else
	{
		std::vector<std::string> stack;
		int closedDepth = -1;
		for (const Ltx::File &file : m_Project->files)
		{
			std::vector<std::string> parts;
			size_t start = 0;
			for (size_t i = 0; i < file.relative.size(); ++i)
				if (file.relative[i] == '\\' || file.relative[i] == '/')
				{
					parts.push_back(file.relative.substr(start, i - start));
					start = i + 1;
				}
			size_t common = 0;
			while (common < stack.size() && common < parts.size() && stack[common] == parts[common])
				++common;
			while (stack.size() > common)
			{
				if (closedDepth < 0 || int(stack.size()) - 1 < closedDepth)
					ImGui::TreePop();
				if (closedDepth == int(stack.size()) - 1)
					closedDepth = -1;
				stack.pop_back();
			}
			for (size_t i = common; i < parts.size(); ++i)
			{
				stack.push_back(parts[i]);
				if (closedDepth >= 0)
					continue;
				std::string path;
				for (const std::string &p : stack)
					path += p + "\\";
				ImGui::PushID(path.c_str());
				const bool open = ImGui::TreeNodeEx(parts[i].c_str(), ImGuiTreeNodeFlags_SpanAvailWidth);
				ImGui::PopID();
				if (!open)
					closedDepth = int(stack.size()) - 1;
			}
			if (closedDepth < 0)
				fileRow(file, file.relative.substr(start));
		}
		while (!stack.empty())
		{
			if (closedDepth < 0 || int(stack.size()) - 1 < closedDepth)
				ImGui::TreePop();
			if (closedDepth == int(stack.size()) - 1)
				closedDepth = -1;
			stack.pop_back();
		}
	}
	ImGui::EndChild();
	ImGui::End();
}

void ConfigIde::DrawOutline()
{
	if (!ImGui::Begin("Sections###ConfigOutline"))
	{
		ImGui::End();
		return;
	}
	Document *doc = Active();
	if (!doc)
	{
		ImGui::TextColored(Color(kDimColor), "No config is open");
		ImGui::End();
		return;
	}
	Parse(*doc);
	ImGui::SetNextItemWidth(-1);
	ImGui::InputTextWithHint("##outline", "Filter sections", m_OutlineFilter, sizeof(m_OutlineFilter));
	ImGui::BeginChild("##outlineList");
	const std::string filter = Lower(m_OutlineFilter);
	const int current = doc->editor.Cursor().line < int(doc->lineSection.size()) ? doc->lineSection[doc->editor.Cursor().line] : -1;
	ImGuiListClipper clipper;
	std::vector<int> shown;
	for (int i = 0; i < int(doc->parsed.sections.size()); ++i)
		if (filter.empty() || Lower(doc->parsed.sections[i].name).find(filter) != std::string::npos)
			shown.push_back(i);
	clipper.Begin(int(shown.size()));
	while (clipper.Step())
		for (int n = clipper.DisplayStart; n < clipper.DisplayEnd; ++n)
		{
			const int i = shown[n];
			const Ltx::Section &s = doc->parsed.sections[i];
			ImGui::PushID(i);
			const ImVec2 pos = ImGui::GetCursorScreenPos();
			const float h = ImGui::GetTextLineHeight();
			if (ImGui::Selectable("##s", i == current, 0, ImVec2(0, h)))
				doc->editor.GoToLine(s.line, s.nameCol);
			const LtxLint::Kind *kind = i < int(doc->kinds.size()) ? &doc->kinds[i] : nullptr;
			KindBadge(ImGui::GetWindowDrawList(), ImVec2(pos.x, pos.y + 1), h - 2, kind && !kind->clsid.empty() ? 2 : 3);
			ImGui::SameLine(h + 6);
			ImGui::TextColored(Color(kTextColor), "%s", s.name.c_str());
			if (!s.parents.empty())
			{
				std::string parents;
				for (const std::string &p : s.parents)
					parents += (parents.empty() ? "" : ", ") + p;
				ImGui::SameLine(0, 0);
				ImGui::TextColored(Color(kDimColor), " : %s", parents.c_str());
			}
			if (kind && !kind->clsid.empty())
			{
				const float w = ImGui::CalcTextSize(kind->clsid.c_str()).x;
				ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 8, ImGui::GetWindowContentRegionMax().x - w - 4));
				ImGui::TextColored(Color(kClassColor), "%s", kind->clsid.c_str());
			}
			ImGui::PopID();
		}
	if (doc->parsed.sections.empty())
		ImGui::TextColored(Color(kDimColor), "No sections");
	ImGui::EndChild();
	ImGui::End();
}

void ConfigIde::DrawClasses()
{
	if (!ImGui::Begin("Classes###ConfigApi"))
	{
		ImGui::End();
		return;
	}
	const ScriptApi::Engine *engine = ScriptApi::FindEngine(m_Engine);
	ImGui::SetNextItemWidth(-1);
	const std::string preview = engine ? std::string(engine->title) + "  -  " + engine->subtitle : std::string("Choose the engine");
	if (ImGui::BeginCombo("##engine", preview.c_str(), ImGuiComboFlags_HeightLarge))
	{
		for (const ScriptApi::Engine &e : ScriptApi::Engines())
		{
			ImGui::PushID(e.id);
			const bool cached = ScriptProject::Exists(ApiCache(e.id));
			const ImVec2 pos = ImGui::GetCursorScreenPos();
			const float h = ImGui::GetTextLineHeight() * 2 + 8;
			if (ImGui::Selectable("##e", m_Engine == e.id, 0, ImVec2(0, h)))
				SelectEngine(e.id);
			ImDrawList *draw = ImGui::GetWindowDrawList();
			draw->AddText(ModernUI::BoldFont(), ImGui::GetFontSize(), ImVec2(pos.x + 6, pos.y + 3), kTextColor, e.title);
			const std::string sub = std::string(e.subtitle) + "   |   " + e.repo;
			draw->AddText(ImVec2(pos.x + 6, pos.y + 5 + ImGui::GetTextLineHeight()), kDimColor, sub.c_str());
			if (cached)
			{
				const float s = ImGui::GetFontSize();
				ModernUI::DrawPath(ModernUI::IconPath("Check"), ImVec2(pos.x + ImGui::GetContentRegionAvail().x - s - 4, pos.y + 4), s, kOkColor, draw);
			}
			ImGui::PopID();
		}
		ImGui::EndCombo();
	}
	if (m_Fetcher.Busy())
	{
		ImGui::ProgressBar(m_Fetcher.Progress(), ImVec2(-ImGui::GetFrameHeight() - 6, 0), "");
		ImGui::SameLine();
		if (IconButton("cancel", "Close", "Cancel"))
			m_Fetcher.Cancel();
		ImGui::TextColored(Color(kDimColor), "%s", m_Fetcher.Status().c_str());
	}
	else
	{
		if (HasApi())
		{
			ImGui::TextColored(Color(kDimColor), "%d classes, %d parameters  |  %s", int(m_ApiData->clsids.size()), int(m_Api.AllKeys().size()),
				m_ApiData->fetched.c_str());
			ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - ImGui::GetFrameHeight() * 2 - 2);
			if (IconButton("update", "Refresh", "Download the classes again from GitHub"))
				FetchApi();
		}
		else
		{
			ImGui::PushTextWrapPos(0);
			ImGui::TextColored(Color(kDimColor),
				"The classes of the objects and the parameters they read are taken from the sources of the engine on GitHub. "
				"It takes a minute: all of the code of the game is read.");
			ImGui::PopTextWrapPos();
			ImGui::PushStyleColor(ImGuiCol_Button, Color(Accent(0.75f)));
			if (ImGui::Button("Download the classes", ImVec2(-ImGui::GetFrameHeight() - 6, 0)))
				FetchApi();
			ImGui::PopStyleColor();
		}
		ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - ImGui::GetFrameHeight());
		if (IconButton("token", "Settings", "GitHub token", true, m_ShowToken))
		{
			m_ShowToken = !m_ShowToken;
			strncpy_s(m_TokenText, m_Token.c_str(), _TRUNCATE);
		}
		if (!m_FetchError.empty())
		{
			ImGui::PushTextWrapPos(0);
			ImGui::TextColored(ImVec4(1.f, 0.5f, 0.5f, 1.f), "%s", m_FetchError.c_str());
			ImGui::PopTextWrapPos();
		}
	}
	if (m_ShowToken)
	{
		ImGui::PushTextWrapPos(0);
		ImGui::TextColored(Color(kDimColor), "GitHub allows 60 requests an hour without a token. A personal token (no scopes needed) lifts the limit.");
		ImGui::PopTextWrapPos();
		ImGui::SetNextItemWidth(-60);
		ImGui::InputTextWithHint("##token", "ghp_...", m_TokenText, sizeof(m_TokenText), ImGuiInputTextFlags_Password);
		ImGui::SameLine();
		if (ImGui::Button("Apply", ImVec2(-1, 0)))
		{
			m_Token = m_TokenText;
			m_ShowToken = false;
			SaveSettings();
		}
	}
	ImGui::Separator();
	if (!HasApi())
	{
		ImGui::End();
		return;
	}
	ImGui::SetNextItemWidth(-1);
	ImGui::InputTextWithHint("##classsearch", "Search: WP_AK74, CWeapon, inv_weight...", m_ClassFilter, sizeof(m_ClassFilter));
	const std::string filter = Lower(m_ClassFilter);
	const float details = std::max(160.f, ImGui::GetContentRegionAvail().y * 0.45f);
	ImGui::BeginChild("##classlist", ImVec2(0, ImGui::GetContentRegionAvail().y - details), false);
	const float h = ImGui::GetTextLineHeight();
	int rows = 0;
	const auto clsidRow = [&](const std::string &id, const std::string &what) {
		ImGui::PushID(id.c_str());
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		if (ImGui::Selectable("##c", m_SelClsid == id && m_SelKey.empty(), 0, ImVec2(0, h)))
		{
			m_SelClsid = id;
			m_SelKey.clear();
		}
		KindBadge(ImGui::GetWindowDrawList(), ImVec2(pos.x, pos.y + 1), h - 2, 2);
		ImGui::SameLine(0, 0);
		ImGui::SetCursorScreenPos(ImVec2(pos.x + h + 4, pos.y));
		ImGui::TextColored(Color(kClassColor), "%s", id.c_str());
		ImGui::SameLine();
		ImGui::TextColored(Color(kDimColor), "%s", what.c_str());
		ImGui::PopID();
		++rows;
	};
	for (const ConfigApi::ClassId &c : m_ApiData->clsids)
	{
		const std::string what = c.client.empty() ? c.server : c.client;
		if (!filter.empty() && !Contains(c.id, filter) && !Contains(c.client, filter) && !Contains(c.server, filter) && !Contains(c.script, filter))
			continue;
		clsidRow(c.id, what);
	}
	if (m_Project)
		for (const Ltx::ScriptClass &sc : m_Project->scriptClasses)
		{
			if (!filter.empty() && !Contains(sc.clsid, filter) && !Contains(sc.client, filter) && !Contains(sc.server, filter))
				continue;
			clsidRow(sc.clsid, "script: " + (sc.server.empty() ? sc.client : sc.server));
		}
	if (!filter.empty())
	{
		int keys = 0;
		for (const std::string &k : m_Api.AllKeys())
		{
			if (!Contains(k, filter))
				continue;
			if (++keys > 300)
				break;
			ImGui::PushID(k.c_str());
			const ImVec2 pos = ImGui::GetCursorScreenPos();
			if (ImGui::Selectable("##k", m_SelKey == k, 0, ImVec2(0, h)))
				m_SelKey = k;
			KindBadge(ImGui::GetWindowDrawList(), ImVec2(pos.x, pos.y + 1), h - 2, 0);
			ImGui::SameLine(0, 0);
			ImGui::SetCursorScreenPos(ImVec2(pos.x + h + 4, pos.y));
			ImGui::TextColored(Color(kMemberColor), "%s", k.c_str());
			ImGui::PopID();
			++rows;
		}
	}
	if (!rows)
		ImGui::TextColored(Color(kDimColor), "Nothing found");
	ImGui::EndChild();
	ImGui::Separator();
	ImGui::BeginChild("##classdetails", ImVec2(0, 0), false);
	DrawClassDetails();
	ImGui::EndChild();
	ImGui::End();
}

void ConfigIde::DrawClassDetails()
{
	if (!m_SelKey.empty())
	{
		ImGui::PushFont(ModernUI::BoldFont());
		ImGui::TextColored(Color(kMemberColor), "%s", m_SelKey.c_str());
		ImGui::PopFont();
		const std::vector<const ConfigApi::Read *> *reads = m_Api.ReadsOf(m_SelKey);
		if (!reads)
			return;
		ImGui::TextColored(Color(kDimColor), "Read %d times. A click opens the code on GitHub", int(reads->size()));
		for (size_t i = 0; i < reads->size(); ++i)
		{
			const ConfigApi::Read *r = (*reads)[i];
			ImGui::PushID(int(i));
			std::string who = (r->owner.empty() ? std::string() : r->owner + "::") + r->function;
			if (ImGui::Selectable(("##r" + std::to_string(i)).c_str(), false, 0, ImVec2(0, ImGui::GetTextLineHeight())))
				OpenSource(r->file, r->line);
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("%s:%d", r->file.c_str(), r->line);
			ImGui::SameLine(0, 0);
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() - ImGui::GetItemRectSize().x);
			ImGui::TextColored(Color(kClassColor), "%s", who.empty() ? "?" : who.c_str());
			ImGui::SameLine();
			std::string more = std::string(ConfigApi::TypeLabel(r->type)) + (r->required ? ", required" : r->optional ? ", optional" : "");
			if (!r->def.empty())
				more += ", default " + r->def;
			if (!r->section.empty())
				more += ", from [" + r->section + "]";
			ImGui::TextColored(Color(kDimColor), "%s", more.c_str());
			ImGui::PopID();
		}
		return;
	}
	if (m_SelClsid.empty())
	{
		ImGui::PushTextWrapPos(0);
		ImGui::TextColored(Color(kDimColor), "Choose a class to see the parameters its objects read. A double click adds one to the config.");
		ImGui::PopTextWrapPos();
		return;
	}
	ImGui::PushFont(ModernUI::BoldFont());
	ImGui::TextColored(Color(kClassColor), "class = %s", m_SelClsid.c_str());
	ImGui::PopFont();
	std::vector<std::string> classes;
	if (const ConfigApi::ClassId *c = m_Api.FindClsid(m_SelClsid))
	{
		ImGui::TextColored(Color(kDimColor), "%s  /  %s%s", c->client.empty() ? "-" : c->client.c_str(), c->server.empty() ? "-" : c->server.c_str(),
			c->script.empty() ? "" : ("  |  clsid." + c->script).c_str());
		classes = {c->client, c->server};
	}
	else if (const Ltx::ScriptClass *sc = m_Project ? m_Project->FindScriptClass(m_SelClsid) : nullptr)
	{
		ImGui::TextColored(Color(kDimColor), "the scripts: %s  /  %s   (%s:%d)", sc->client.c_str(), sc->server.c_str(), sc->file.c_str(), sc->line);
		Ltx::Section fake;
		fake.entries.push_back(Ltx::Entry{"class", m_SelClsid});
		LtxLint::World world;
		world.api = &m_Api;
		world.project = m_Project.get();
		const LtxLint::Kind kind = world.KindOf(fake);
		classes = kind.cpp;
	}
	const std::vector<ConfigApi::Key> keys = m_Api.KeysOfClasses(classes, false);
	// grouped by the class that reads them, the nearest first
	std::vector<std::string> order;
	std::map<std::string, std::vector<const ConfigApi::Key *>> byOwner;
	for (const ConfigApi::Key &k : keys)
	{
		const std::string owner = k.reads.empty() ? std::string() : k.reads.front()->owner;
		if (!byOwner.count(owner))
			order.push_back(owner);
		byOwner[owner].push_back(&k);
	}
	int required = 0;
	for (const ConfigApi::Key &k : keys)
		required += k.required;
	ImGui::TextColored(Color(kDimColor), "%d parameters, %d of them required", int(keys.size()), required);
	for (const std::string &owner : order)
	{
		ImGui::PushID(owner.c_str());
		if (ImGui::TreeNodeEx(owner.empty() ? "(no class)" : owner.c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth))
		{
			for (const ConfigApi::Key *k : byOwner[owner])
			{
				ImGui::PushID(k->name.c_str());
				const ImVec2 pos = ImGui::GetCursorScreenPos();
				const float h = ImGui::GetTextLineHeight();
				if (ImGui::Selectable("##k", false, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0, h)) && ImGui::IsMouseDoubleClicked(0))
					InsertParameter(*k);
				if (ImGui::IsItemHovered())
				{
					ImGui::BeginTooltip();
					DescribeKey(nullptr, k->name);
					ImGui::EndTooltip();
				}
				KindBadge(ImGui::GetWindowDrawList(), ImVec2(pos.x, pos.y + 1), h - 2, k->required ? 1 : 0);
				ImGui::SameLine(0, 0);
				ImGui::SetCursorScreenPos(ImVec2(pos.x + h + 4, pos.y));
				ImGui::TextColored(Color(k->required ? kWarnColor : kMemberColor), "%s", k->name.c_str());
				ImGui::SameLine();
				std::string more = ConfigApi::TypeLabel(k->type.empty() ? std::string("string") : k->type);
				if (!k->def.empty())
					more += " = " + k->def;
				ImGui::TextColored(Color(kDimColor), "%s", more.c_str());
				ImGui::PopID();
			}
			ImGui::TreePop();
		}
		ImGui::PopID();
	}
}

void ConfigIde::DrawProblems()
{
	int count = 0;
	for (auto &d : m_Docs)
		count += int(d->errors.size());
	const std::string title = count ? "Problems (" + std::to_string(count) + ")###ConfigProblems" : std::string("Problems###ConfigProblems");
	if (!ImGui::Begin(title.c_str()))
	{
		ImGui::End();
		return;
	}
	if (!count)
	{
		IconText("Check", "No problems in the open configs", kOkColor);
		if (!HasApi())
			ImGui::TextColored(Color(kDimColor), "Without the classes of the engine only the text is checked");
	}
	for (size_t i = 0; i < m_Docs.size(); ++i)
		for (const CodeEditor::Marker &m : m_Docs[i]->errors)
		{
			ImGui::PushID(int(i));
			ImGui::PushID(&m);
			const std::string label = m_Docs[i]->title + ":" + std::to_string(m.line + 1) + "   " + m.message;
			const ImVec2 pos = ImGui::GetCursorScreenPos();
			const float h = ImGui::GetTextLineHeight();
			if (ImGui::Selectable("##p", false, 0, ImVec2(0, h)))
			{
				Activate(int(i));
				m_Docs[i]->editor.GoToLine(m.line, std::max(0, m.col));
				if (m.col >= 0)
					m_Docs[i]->editor.Select(CodeEditor::Coord{m.line, m.col}, CodeEditor::Coord{m.line, m.col + m.length});
			}
			ModernUI::DrawPath(ModernUI::IconPath(m.warning ? "Warning" : "Error"), pos, h, m.warning ? kWarnColor : IM_COL32(240, 90, 90, 255));
			ImGui::SameLine(0, 0);
			ImGui::SetCursorScreenPos(ImVec2(pos.x + h + 6, pos.y));
			ImGui::TextUnformatted(label.c_str());
			ImGui::PopID();
			ImGui::PopID();
		}
	ImGui::End();
}

void ConfigIde::DrawSearch()
{
	if (m_SearchFocus)
		ImGui::SetNextWindowFocus();
	if (!ImGui::Begin("Find in Files###ConfigSearch"))
	{
		ImGui::End();
		return;
	}
	m_Searcher.Take(m_Hits);
	ImGui::SetNextItemWidth(std::max(160.f, ImGui::GetContentRegionAvail().x - 260.f));
	if (m_SearchFocus)
	{
		ImGui::SetKeyboardFocusHere();
		m_SearchFocus = false;
	}
	const bool enter = ImGui::InputTextWithHint("##q", "Find in all configs", m_SearchText, sizeof(m_SearchText), ImGuiInputTextFlags_EnterReturnsTrue);
	ImGui::SameLine();
	Toggle("Aa", m_SearchCase, "Match case");
	ImGui::SameLine();
	Toggle("W", m_SearchWord, "Whole word");
	ImGui::SameLine();
	const bool canSearch = m_SearchText[0] && m_Project && !m_Project->files.empty();
	if ((ImGui::Button(m_Searcher.Busy() ? "Stop" : "Search") || enter) && (canSearch || m_Searcher.Busy()))
	{
		if (m_Searcher.Busy() && !enter)
			m_Searcher.Cancel();
		else
		{
			std::vector<std::pair<std::wstring, std::string>> files;
			for (const Ltx::File &f : m_Project->files)
				files.push_back(std::make_pair(f.path, f.relative));
			m_Hits.clear();
			m_SearchDone = m_SearchText;
			m_Searcher.Start(files, m_SearchText, m_SearchCase, m_SearchWord);
		}
	}
	ImGui::SameLine();
	if (m_Searcher.Busy())
		ImGui::TextColored(Color(kDimColor), "%d%%", int(m_Searcher.Progress() * 100));
	else if (!m_SearchDone.empty())
		ImGui::TextColored(Color(kDimColor), "%d found", int(m_Hits.size()));
	ImGui::BeginChild("##hits");
	ImGuiListClipper clipper;
	clipper.Begin(int(m_Hits.size()));
	while (clipper.Step())
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
		{
			const ScriptProject::Hit &hit = m_Hits[i];
			ImGui::PushID(i);
			const ImVec2 rowPos = ImGui::GetCursorScreenPos();
			if (ImGui::Selectable("##h", false, 0, ImVec2(0, ImGui::GetTextLineHeight())))
				Open(hit.path, hit.line, hit.col);
			ImGui::SameLine(0, 0);
			ImGui::SetCursorScreenPos(rowPos);
			ImGui::TextColored(Color(kSectionColor), "%s:%d", hit.relative.c_str(), hit.line + 1);
			ImGui::SameLine();
			std::string text = hit.text;
			int col = hit.col;
			const size_t lead = text.find_first_not_of(" \t");
			if (lead != std::string::npos)
			{
				text.erase(0, lead);
				col -= int(lead);
			}
			if (col >= 0 && col + hit.length <= int(text.size()))
			{
				ImGui::PushFont(ModernUI::MonoFont());
				ImGui::TextColored(Color(kDimColor), "%s", text.substr(0, col).c_str());
				ImGui::SameLine(0, 0);
				ImGui::TextColored(Color(Accent()), "%s", text.substr(col, hit.length).c_str());
				ImGui::SameLine(0, 0);
				ImGui::TextColored(Color(kDimColor), "%s", text.substr(col + hit.length).c_str());
				ImGui::PopFont();
			}
			else
				ImGui::TextColored(Color(kDimColor), "%s", text.c_str());
			ImGui::PopID();
		}
	ImGui::EndChild();
	ImGui::End();
}
