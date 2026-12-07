#include "stdafx.h"
#include "ScriptIde.h"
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
#include <fstream>
#include <sstream>

#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

ScriptIde *Ide = nullptr;

using namespace ScriptApi;
using ScriptProject::Narrow;
using ScriptProject::Widen;

namespace
{
// ================================================================ Lua itself

const char *const s_Keywords[] = {"and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto", "if", "in", "local",
	"nil", "not", "or", "repeat", "return", "then", "true", "until", "while", "self"};

const char *const s_LuaGlobals[] = {"assert", "collectgarbage", "dofile", "error", "getfenv", "getmetatable", "ipairs", "load", "loadfile",
	"loadstring", "module", "next", "pairs", "pcall", "print", "rawequal", "rawget", "rawset", "require", "select", "setfenv", "setmetatable",
	"tonumber", "tostring", "type", "unpack", "xpcall", "_G"};

const std::map<std::string, std::vector<const char *>> &LuaLibraries()
{
	static const std::map<std::string, std::vector<const char *>> libs = {
		{"string", {"byte", "char", "dump", "find", "format", "gfind", "gmatch", "gsub", "len", "lower", "match", "rep", "reverse", "sub", "upper"}},
		{"table", {"concat", "insert", "maxn", "remove", "sort", "getn", "foreach", "foreachi"}},
		{"math", {"abs", "acos", "asin", "atan", "atan2", "ceil", "cos", "cosh", "deg", "exp", "floor", "fmod", "frexp", "huge", "ldexp", "log", "log10",
					 "max", "min", "modf", "pi", "pow", "rad", "random", "randomseed", "sin", "sinh", "sqrt", "tan", "tanh"}},
		{"os", {"clock", "date", "difftime", "getenv", "time", "remove", "rename", "tmpname"}},
		{"io", {"open", "close", "read", "write", "lines", "output", "input"}},
		{"coroutine", {"create", "resume", "running", "status", "wrap", "yield"}},
		{"bit", {"band", "bor", "bxor", "bnot", "lshift", "rshift", "arshift", "rol", "ror", "tobit", "tohex", "bswap"}},
		{"debug", {"traceback", "getinfo", "getlocal", "sethook"}},
		{"jit", {"on", "off", "flush", "status"}},
	};
	return libs;
}

bool IsKeyword(const std::string &w)
{
	for (const char *k : s_Keywords)
		if (w == k)
			return true;
	return false;
}

bool IsLuaGlobal(const std::string &w)
{
	for (const char *k : s_LuaGlobals)
		if (w == k)
			return true;
	return LuaLibraries().count(w) != 0;
}

std::string Lower(std::string s)
{
	for (char &c : s)
		c = char(std::tolower((unsigned char)c));
	return s;
}

bool Contains(const std::string &hay, const std::string &lowerNeedle) { return lowerNeedle.empty() || Lower(hay).find(lowerNeedle) != std::string::npos; }

// The better a name fits what is typed, the higher: the start, then the start of a part, then anywhere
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
	// the letters in their order: "gobj" -> get_object
	size_t k = 0;
	for (char c : n)
		if (k < t.size() && c == t[k])
			++k;
	return k == t.size() && t.size() >= 2 ? 20 : 0;
}

// ---- colors of the reference, the same as of the code
const ImU32 kClassColor = IM_COL32(86, 201, 176, 255);
const ImU32 kMemberColor = IM_COL32(226, 208, 150, 255);
const ImU32 kGlobalColor = IM_COL32(234, 196, 110, 255);
const ImU32 kScriptColor = IM_COL32(130, 178, 255, 255);
const ImU32 kKeywordColor = IM_COL32(224, 108, 150, 255);
const ImU32 kDimColor = IM_COL32(140, 144, 154, 255);
const ImU32 kTextColor = IM_COL32(218, 220, 226, 255);
const ImU32 kConstColor = IM_COL32(181, 206, 168, 255);

ImVec4 Color(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

ImU32 Accent(float alpha = 1.f)
{
	ImVec4 c = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
	c.w *= alpha;
	return ImGui::GetColorU32(c);
}

// A small round icon of what a name is
void KindBadge(ImDrawList *draw, ImVec2 pos, float size, int kind)
{
	static const struct
	{
		const char *letter;
		ImU32 color;
	} badges[] = {
		{"k", kKeywordColor}, {"f", kGlobalColor}, {"m", kMemberColor}, {"p", IM_COL32(150, 200, 240, 255)}, {"C", kClassColor},
		{"N", kGlobalColor}, {"e", kConstColor}, {"S", kScriptColor}, {"f", kScriptColor}, {"w", kDimColor}, {"L", IM_COL32(200, 170, 240, 255)},
		{"s", kDimColor},
	};
	const auto &b = badges[kind];
	ImVec4 bg = Color(b.color);
	bg.w = 0.18f;
	draw->AddRectFilled(pos, ImVec2(pos.x + size, pos.y + size), ImGui::GetColorU32(bg), size * 0.28f);
	const ImVec2 t = ImGui::CalcTextSize(b.letter);
	draw->AddText(ImVec2(pos.x + (size - t.x) * 0.5f, pos.y + (size - t.y) * 0.5f), b.color, b.letter);
}

std::string ParamNames(const Function &f)
{
	if (!f.known)
		return "";
	std::string out;
	for (size_t i = 0; i < f.params.size(); ++i)
		out += (i ? ", " : "") + (f.params[i].name.empty() ? "arg" + std::to_string(i + 1) : f.params[i].name);
	return out;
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
		dialog->SetTitle(L"The folder of the scripts (gamedata\\scripts)");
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
	ofn.lpstrFilter = L"Scripts (*.script, *.lua)\0*.script;*.lua\0All files\0*.*\0";
	ofn.lpstrFile = file;
	ofn.nMaxFile = MAX_PATH;
	ofn.lpstrInitialDir = folder.empty() ? nullptr : folder.c_str();
	ofn.lpstrDefExt = L"script";
	ofn.Flags = OFN_NOCHANGEDIR | OFN_EXPLORER | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
	const BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
	return ok ? std::wstring(file) : std::wstring();
}

// Text with an icon of the SDK in front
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

// A flat button with an icon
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

// A toggle such as "Aa" of the search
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
} // namespace

// ================================================================ LuaJIT for the checks

LuaChecker::~LuaChecker()
{
	if (m_State && m_Close)
		m_Close(m_State);
}

bool LuaChecker::Load()
{
	if (m_State)
		return true;
	if (m_Failed)
		return false;
	m_Failed = true;
	HMODULE module = GetModuleHandleW(L"LuaJIT.dll");
	if (!module)
		module = LoadLibraryW((ModuleFolder() + L"LuaJIT.dll").c_str());
	if (!module)
		return false;
	m_NewState = reinterpret_cast<void *(*)()>(GetProcAddress(module, "luaL_newstate"));
	m_LoadBuffer = reinterpret_cast<int (*)(void *, const char *, size_t, const char *)>(GetProcAddress(module, "luaL_loadbuffer"));
	m_ToString = reinterpret_cast<const char *(*)(void *, int, size_t *)>(GetProcAddress(module, "lua_tolstring"));
	m_SetTop = reinterpret_cast<void (*)(void *, int)>(GetProcAddress(module, "lua_settop"));
	m_Close = reinterpret_cast<void (*)(void *)>(GetProcAddress(module, "lua_close"));
	if (!m_NewState || !m_LoadBuffer || !m_ToString || !m_SetTop || !m_Close)
		return false;
	m_State = m_NewState();
	m_Module = module;
	m_Failed = !m_State;
	return m_State != nullptr;
}

bool LuaChecker::Check(const std::string &code, const std::string &name, int &line, std::string &message)
{
	line = -1;
	message.clear();
	if (!Load())
		return false;
	const std::string chunk = "=" + name;
	// only compiled, never run
	const int status = m_LoadBuffer(m_State, code.data(), code.size(), chunk.c_str());
	if (status != 0)
	{
		const char *text = m_ToString(m_State, -1, nullptr);
		std::string error = text ? text : "syntax error";
		// "name:12: message"
		const size_t first = error.find(':', name.size());
		if (first != std::string::npos)
		{
			const int number = atoi(error.c_str() + first + 1);
			const size_t second = error.find(':', first + 1);
			if (number > 0 && second != std::string::npos)
			{
				line = number - 1;
				message = error.substr(second + 1);
				while (!message.empty() && message[0] == ' ')
					message.erase(0, 1);
			}
		}
		if (line < 0)
		{
			line = 0;
			message = error;
		}
	}
	m_SetTop(m_State, 0);
	return true;
}

// ================================================================ the API indexes

void ApiIndex::Build()
{
	for (const Class &c : api.classes)
	{
		classes[c.name] = &c;
		for (const Function &f : c.methods)
			methods[f.name].push_back(std::make_pair(&c, &f));
		for (const Property &p : c.properties)
			properties[p.name].push_back(std::make_pair(&c, &p));
	}
	for (const Namespace &n : api.namespaces)
	{
		if (n.name.empty())
			for (const Function &f : n.functions)
				globals[f.name].push_back(&f);
		else
			namespaces[n.name] = &n;
	}
}

// ================================================================ life

// ================================================================ what the check of the names knows

class IdeLint : public ScriptLint::Context
{
public:
	IdeLint(const ScriptIde &ide, const ScriptIde::Document &doc) : m_Api(ide.m_Api.get()), m_Project(ide.m_Project.get()), m_Doc(doc)
	{
		const ScriptApi::Engine *engine = FindEngine(ide.m_Engine);
		m_Engine = engine ? engine->title : "the engine";
		m_G = m_Project ? m_Project->FindModule("_g") : nullptr;
		// without _g.script in the folder the globals of the game are not all known: only typos are told
		checkGlobals = m_Api != nullptr;
		reportUnknownGlobals = m_Api && m_G;
		checkMethods = m_Api != nullptr;
		checkFields = true;
	}

	EField Field(const std::string &owner, const std::string &name, std::string &where, std::vector<std::string> &names) const override
	{
		if (owner == "self" || owner == "_G" || owner == "this")
			return kSkip;
		// added by a script: function string.trim(), function level.my_func()
		if (m_Project && m_Project->fields.count(owner + "." + name))
			return kOk;
		for (const ScriptProject::Symbol &s : m_Doc.outline)
			if (s.kind == ScriptProject::Symbol::kMethod && s.owner == owner && s.name == name)
				return kOk;
		if (m_Project)
			if (const ScriptProject::File *file = m_Project->FindModule(owner))
			{
				if (file->globals.count(name))
					return kOk;
				where = file->relative;
				names.assign(file->globals.begin(), file->globals.end());
				return kMissing;
			}
		if (m_Api)
		{
			auto ns = m_Api->namespaces.find(owner);
			if (ns != m_Api->namespaces.end())
			{
				for (const Function &f : ns->second->functions)
				{
					if (f.name == name)
						return kOk;
					names.push_back(f.name);
				}
				where = "the namespace '" + owner + "' of " + m_Engine;
				return kMissing;
			}
			auto cls = m_Api->classes.find(owner);
			if (cls != m_Api->classes.end())
			{
				const Class &c = *cls->second;
				for (const Function &f : c.methods)
					names.push_back(f.name);
				for (const Property &p : c.properties)
					names.push_back(p.name);
				for (const Constant &k : c.constants)
					names.push_back(k.name);
				if (std::find(names.begin(), names.end(), name) != names.end())
					return kOk;
				where = "the class '" + owner + "' of " + m_Engine;
				return kMissing;
			}
		}
		auto lib = LuaLibraries().find(owner);
		if (lib != LuaLibraries().end())
		{
			for (const char *f : lib->second)
			{
				if (name == f)
					return kOk;
				names.push_back(f);
			}
			where = "the Lua library '" + owner + "'";
			return kMissing;
		}
		// a global table or an object of the game: its fields are unknown
		if (Global(owner) || !m_Api || !m_Project)
			return kSkip;
		return kUnknownOwner;
	}

	bool Global(const std::string &name) const override
	{
		if (IsLuaGlobal(name) || name == "class" || name == "newproxy" || name == "gcinfo" || name == "super")
			return true;
		// the globals every X-Ray has, in case the sources of the engine register them in a way the reader misses
		static const char *const engine[] = {"log", "error_log", "flush", "print_stack", "prefetch", "verify_if_thread_is_running", "editor",
			"bit_and", "bit_or", "bit_xor", "bit_not", "script_name", "device", "time_global", "user_name", "app_ready", "command_line",
			"game_ini", "system_ini", "IsGameTypeSingle", "get_console", "get_hud", "alife", "dik_to_bind", "ef_storage", "getFS",
			"create_ini_file", "reload_system_ini", "render_get_dx_level", "get_game_time", "valid_saved_game", "GetARGB", "game_graph"};
		for (const char *e : engine)
			if (name == e)
				return true;
		if (m_Project)
		{
			auto use = m_Project->uses.find(name);
			if (use != m_Project->uses.end() && use->second >= 3)
				return true;
		}
		if (m_Api && (m_Api->globals.count(name) || m_Api->namespaces.count(name) || m_Api->classes.count(name)))
			return true;
		if (m_Project && (m_Project->modules.count(name) || m_Project->globals.count(name)))
			return true;
		return m_G && m_G->globals.count(name);
	}

	void Globals(std::vector<std::string> &names) const override
	{
		for (const char *g : s_LuaGlobals)
			names.push_back(g);
		if (m_Api)
		{
			for (const auto &g : m_Api->globals)
				names.push_back(g.first);
			for (const auto &c : m_Api->classes)
				names.push_back(c.first);
		}
		if (m_Project)
			names.insert(names.end(), m_Project->globals.begin(), m_Project->globals.end());
		if (m_G)
			names.insert(names.end(), m_G->globals.begin(), m_G->globals.end());
	}

	bool Method(const std::string &name) const override
	{
		if (m_Api && (m_Api->methods.count(name) || m_Api->properties.count(name)))
			return true;
		if (m_Project && m_Project->methods.count(name))
			return true;
		if (m_Project)
		{
			auto use = m_Project->uses.find(":" + name);
			if (use != m_Project->uses.end() && use->second >= 3)
				return true;
		}
		for (const ScriptProject::Symbol &s : m_Doc.outline)
			if (s.kind == ScriptProject::Symbol::kMethod && s.name == name)
				return true;
		// ("text"):upper() and the files of io
		for (const char *f : LuaLibraries().at("string"))
			if (name == f)
				return true;
		static const char *const file[] = {"read", "write", "close", "lines", "seek", "flush", "setvbuf"};
		for (const char *f : file)
			if (name == f)
				return true;
		return false;
	}

	void Methods(std::vector<std::string> &names) const override
	{
		if (m_Api)
			for (const auto &m : m_Api->methods)
				names.push_back(m.first);
		if (m_Project)
			names.insert(names.end(), m_Project->methods.begin(), m_Project->methods.end());
		for (const ScriptProject::Symbol &s : m_Doc.outline)
			if (s.kind == ScriptProject::Symbol::kMethod)
				names.push_back(s.name);
	}

	void Owners(std::vector<std::string> &names) const override
	{
		if (m_Project)
			for (const auto &m : m_Project->modules)
				names.push_back(m.first);
		if (m_Api)
			for (const auto &n : m_Api->namespaces)
				names.push_back(n.first);
		for (const auto &lib : LuaLibraries())
			names.push_back(lib.first);
	}

private:
	const ApiIndex *m_Api;
	const ScriptProject::Index *m_Project;
	const ScriptApi::Engine *m_EngineInfo = nullptr;
	const ScriptProject::File *m_G = nullptr;
	const ScriptIde::Document &m_Doc;
	std::string m_Engine;
};

ScriptIde::ScriptIde() {}

ScriptIde::~ScriptIde() {}

void ScriptIde::Init()
{
	LoadSettings();
	if (m_Root.empty() || !ScriptProject::Exists(m_Root))
		m_Root = DefaultRoot();
	Reindex();
	LoadApi();
}

void ScriptIde::Shutdown()
{
	SaveSettings();
	m_Fetcher.Cancel();
	m_Searcher.Cancel();
}

std::wstring ScriptIde::DefaultRoot() const
{
	string_path path = {};
	if (FS.path_exist("$game_scripts$"))
		FS.update_path(path, "$game_scripts$", "");
	else if (FS.path_exist("$game_data$"))
		FS.update_path(path, "$game_data$", "scripts\\");
	if (!path[0])
		return std::wstring();
	wchar_t wide[MAX_PATH] = {};
	MultiByteToWideChar(CP_ACP, 0, path, -1, wide, MAX_PATH);
	return ScriptProject::Exists(wide) ? std::wstring(wide) : std::wstring();
}

void ScriptIde::SetRoot(const std::wstring &root)
{
	m_Root = root;
	Reindex();
	SaveSettings();
}

void ScriptIde::Reindex() { m_Indexer.Start(m_Root); }

std::wstring ScriptIde::SettingsFolder() const
{
	const std::wstring folder = ModuleFolder() + L"settings\\";
	CreateDirectoryW(folder.c_str(), nullptr);
	return folder;
}

void ScriptIde::LoadSettings()
{
	std::string text;
	if (!ScriptProject::ReadBytes(SettingsFolder() + L"script_editor.ltx", text))
		return;
	std::istringstream in(text);
	std::string line;
	m_Recent.clear();
	while (std::getline(in, line))
	{
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		const size_t eq = line.find('=');
		if (eq == std::string::npos)
			continue;
		const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
		if (key == "engine" && FindEngine(value))
			m_Engine = value;
		else if (key == "root")
			m_Root = Widen(value);
		else if (key == "token")
			m_Token = value;
		else if (key == "font")
			m_FontScale = std::max(0.6f, std::min(2.5f, float(atof(value.c_str()))));
		else if (key == "ai_model" && !value.empty())
			m_AiModel = value;
		else if (key == "ai_language" && !value.empty())
			m_AiLanguage = value;
		else if (key == "perf_marks")
			m_PerfMarks = value != "0";
		else if (key == "recent" && m_Recent.size() < 12)
			m_Recent.push_back(Widen(value));
	}
}

void ScriptIde::SaveSettings()
{
	std::string text = "[script_editor]\r\n";
	text += "engine=" + m_Engine + "\r\n";
	text += "root=" + Narrow(m_Root) + "\r\n";
	if (!m_Token.empty())
		text += "token=" + m_Token + "\r\n";
	char font[32];
	sprintf_s(font, "%.2f", m_FontScale);
	text += std::string("font=") + font + "\r\n";
	text += "ai_model=" + m_AiModel + "\r\n";
	text += "ai_language=" + m_AiLanguage + "\r\n";
	text += std::string("perf_marks=") + (m_PerfMarks ? "1" : "0") + "\r\n";
	for (const std::wstring &r : m_Recent)
		text += "recent=" + Narrow(r) + "\r\n";
	ScriptProject::Encoding encoding;
	encoding.utf8 = true;
	ScriptProject::WriteText(SettingsFolder() + L"script_editor.ltx", text, encoding);
}

void ScriptIde::Remember(const std::wstring &path)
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

std::wstring ScriptIde::ApiCache(const std::string &id) const
{
	const std::wstring folder = SettingsFolder() + L"script_api\\";
	CreateDirectoryW(folder.c_str(), nullptr);
	return folder + Widen(id) + L".api";
}

void ScriptIde::LoadApi()
{
	std::unique_ptr<ApiIndex> index(new ApiIndex());
	if (Load(index->api, ApiCache(m_Engine)))
		index->Build();
	else
		index.reset();
	m_Api = std::move(index);
	m_ApiSelected = ApiItem();
	m_ApiBuiltFor = nullptr;
	m_ApiHits.clear();
	RecolorAll();
}

void ScriptIde::SelectEngine(const std::string &id)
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

void ScriptIde::FetchApi()
{
	const ScriptApi::Engine *engine = FindEngine(m_Engine);
	if (!engine || m_Fetcher.Busy())
		return;
	m_FetchError.clear();
	m_Fetcher.Start(*engine, ApiCache(m_Engine), m_Token);
}

void ScriptIde::RecolorAll()
{
	for (auto &doc : m_Docs)
	{
		doc->editor.Recolor();
		doc->checked = ~0u; // the names are checked again with what is known now
	}
}

CodeEditor::EColor ScriptIde::Classify(const std::string &word, char before) const
{
	if (before)
	{
		if (m_Api && (m_Api->methods.count(word) || m_Api->properties.count(word)))
			return CodeEditor::cMember;
		return CodeEditor::cText;
	}
	if (m_Api)
	{
		if (m_Api->namespaces.count(word) || m_Api->globals.count(word))
			return CodeEditor::cGlobal;
		if (m_Api->classes.count(word))
			return CodeEditor::cClass;
	}
	if (IsLuaGlobal(word))
		return CodeEditor::cGlobal;
	if (m_Project && m_Project->modules.count(word))
		return CodeEditor::cScript;
	return CodeEditor::cText;
}

// ================================================================ documents

void ScriptIde::Setup(Document &doc)
{
	doc.id = m_NextId++;
	doc.editor.FontScale = m_FontScale;
	doc.editor.Classify = [this](const std::string &w, char b) { return Classify(w, b); };
	doc.editor.OnGoTo = [this](const std::string &w, const std::string &q) { GoTo(w, q); };
	doc.lastVersion = doc.editor.Version();
}

ScriptIde::Document *ScriptIde::Open(const std::wstring &path, int line, int col)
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
		ELog.Msg(mtError, "Script Editor: can't read %s", Narrow(path).c_str());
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

void ScriptIde::NewDocument()
{
	std::unique_ptr<Document> doc(new Document());
	int number = 1;
	for (;; ++number)
	{
		const std::string title = "untitled_" + std::to_string(number) + ".script";
		bool used = false;
		for (auto &d : m_Docs)
			used |= d->title == title;
		if (!used)
		{
			doc->title = title;
			break;
		}
	}
	doc->editor.SetText("-- " + doc->title + "\n\nfunction main()\n\t\nend\n");
	Setup(*doc);
	doc->editor.SetCursor(CodeEditor::Coord{3, 1});
	m_Docs.push_back(std::move(doc));
	Activate(int(m_Docs.size()) - 1);
}

void ScriptIde::Activate(int index)
{
	if (index < 0 || index >= int(m_Docs.size()))
		return;
	m_Active = index;
	m_SelectTab = index;
	m_CompleteOpen = false;
	m_Docs[index]->editor.Focus();
}

bool ScriptIde::Save(Document &doc, bool as)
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
	const bool renamed = doc.path != path;
	doc.path = path;
	doc.diskWriteTime = ExternalFileStamp(path);
	doc.title = Narrow(ScriptProject::FileName(path));
	doc.editor.SetSaved();
	Remember(path);
	// a new file or functions changed: the index is read again
	Reindex();
	(void)renamed;
	return true;
}

bool ScriptIde::SaveActive()
{
	Document *doc = Active();
	return doc ? Save(*doc) : false;
}

bool ScriptIde::SaveAll()
{
	bool ok = true;
	for (auto &doc : m_Docs)
		if (doc->editor.IsModified())
			ok &= Save(*doc);
	return ok;
}

bool ScriptIde::AnyModified() const
{
	for (auto &doc : m_Docs)
		if (doc->editor.IsModified())
			return true;
	return false;
}

bool ScriptIde::AskSaveAll()
{
	for (auto &doc : m_Docs)
	{
		if (!doc->editor.IsModified())
			continue;
		const int answer = ELog.DlgMsg(mtConfirmation, mbYes | mbNo | mbCancel, "The script '%s' has been modified.\nDo you want to save your changes?",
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

bool ScriptIde::Close(int index)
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

void ScriptIde::Undo()
{
	if (Document *doc = Active())
		doc->editor.Undo();
}

void ScriptIde::Redo()
{
	if (Document *doc = Active())
		doc->editor.Redo();
}

bool ScriptIde::WantsKeyboard() const
{
	for (auto &doc : m_Docs)
		if (doc->editor.Focused())
			return true;
	return ImGui::GetIO().WantTextInput;
}

const char *ScriptIde::Caption() const
{
	static std::string caption;
	caption = m_Active >= 0 && m_Active < int(m_Docs.size()) ? m_Docs[m_Active]->title : std::string("scripts");
	return caption.c_str();
}

void ScriptIde::Check(Document &doc, bool now)
{
	const unsigned version = doc.editor.Version();
	if (version != doc.lastVersion)
	{
		doc.lastVersion = version;
		doc.changedAt = ImGui::GetTime();
	}
	if (doc.checked == version || (!now && ImGui::GetTime() - doc.changedAt < 0.45))
		return;
	doc.checked = version;
	int line;
	std::string message;
	doc.errors.clear();
	if (m_Lua.Check(doc.editor.GetText(), doc.title, line, message) && line >= 0)
		doc.errors.push_back(CodeEditor::Marker{line, message});
	else
	{
		// the syntax is right: the names it calls
		std::vector<std::string> lines;
		lines.reserve(doc.editor.LineCount());
		for (int i = 0; i < doc.editor.LineCount(); ++i)
			lines.push_back(doc.editor.Line(i));
		UpdateOutline(doc);
		IdeLint context(*this, doc);
		for (const ScriptLint::Issue &issue : ScriptLint::Check(lines, context))
		{
			CodeEditor::Marker marker{issue.line, issue.message};
			marker.col = issue.col;
			marker.length = issue.length;
			marker.warning = true;
			doc.errors.push_back(marker);
		}
	}
	ApplyMarkers(doc);
}

void ScriptIde::UpdateOutline(Document &doc)
{
	if (doc.outlineVersion == doc.editor.Version())
		return;
	doc.outlineVersion = doc.editor.Version();
	std::vector<std::string> lines;
	lines.reserve(doc.editor.LineCount());
	for (int i = 0; i < doc.editor.LineCount(); ++i)
		lines.push_back(doc.editor.Line(i));
	doc.outline = ScriptProject::Outline(lines);
}

// ================================================================ go to

void ScriptIde::ShowApi(const ApiItem &item, const std::string &search)
{
	m_ApiSelected = item;
	strncpy_s(m_ApiFilter, search.c_str(), _TRUNCATE);
	m_ApiScroll = true;
}

void ScriptIde::GoTo(const std::string &word, const std::string &qualifier)
{
	Document *doc = Active();
	std::string owner = qualifier;
	const char sep = owner.empty() ? 0 : owner.back();
	if (sep == '.' || sep == ':')
		owner.pop_back();
	// module.function of another script
	if (!owner.empty() && m_Project)
		if (const ScriptProject::Symbol *s = m_Project->FindFunction(owner, word))
		{
			Open(m_Project->FindModule(owner)->path, s->line);
			return;
		}
	// this script
	if (doc)
	{
		UpdateOutline(*doc);
		for (const ScriptProject::Symbol &s : doc->outline)
			if (s.name == word && (sep == 0 ? s.kind != ScriptProject::Symbol::kMethod : true))
			{
				doc->editor.GoToLine(s.line);
				return;
			}
	}
	if (!sep && m_Project)
	{
		if (const ScriptProject::File *file = m_Project->FindModule(word))
		{
			Open(file->path);
			return;
		}
		// the globals of _g.script are called without a name
		if (const ScriptProject::Symbol *s = m_Project->FindFunction("_g", word))
		{
			Open(m_Project->FindModule("_g")->path, s->line);
			return;
		}
	}
	// the engine: shown in the reference
	if (!m_Api)
		return;
	ApiItem item;
	if (!owner.empty() && m_Api->namespaces.count(owner))
	{
		const Namespace *ns = m_Api->namespaces[owner];
		for (const Function &f : ns->functions)
			if (f.name == word)
			{
				item.ns = ns;
				item.fn = &f;
				break;
			}
	}
	else if (!sep && m_Api->globals.count(word))
		item.fn = m_Api->globals[word].front();
	else if (!sep && m_Api->classes.count(word))
		item.cls = m_Api->classes[word];
	else if (!sep && m_Api->namespaces.count(word))
		item.ns = m_Api->namespaces[word];
	else if (sep && m_Api->methods.count(word))
	{
		item.cls = m_Api->methods[word].front().first;
		item.fn = m_Api->methods[word].front().second;
	}
	else if (sep && m_Api->properties.count(word))
	{
		item.cls = m_Api->properties[word].front().first;
		item.prop = m_Api->properties[word].front().second;
	}
	if (!item.Empty())
		ShowApi(item, word);
}

// ================================================================ completion

void ScriptIde::Collect(Document &doc, const std::string &word, const std::string &qualifier, char separator)
{
	m_Candidates.clear();
	std::set<std::string> seen;
	const auto add = [&](Candidate::EKind kind, const std::string &text, const std::string &insert, const std::string &detail,
						 const Function *fn = nullptr, const std::string &owner = std::string()) {
		const int score = Score(text, word);
		if (!score || text == word)
			return;
		if (!seen.insert(text).second)
			return;
		Candidate c;
		c.kind = kind;
		c.text = text;
		c.insert = insert;
		c.detail = detail;
		c.fn = fn;
		c.owner = owner;
		// what is closer to the code goes first: members, then the API, then the words
		c.score = score * 10 + (kind == Candidate::kWord ? 0 : kind == Candidate::kKeyword ? 2 : 5);
		m_Candidates.push_back(c);
	};
	const auto call = [](const Function &f) { return f.name + (f.known && !f.params.empty() ? "(" + ParamNames(f) + ")" : "()"); };

	if (separator)
	{
		const std::string owner = qualifier;
		bool known = false;
		// a namespace of the engine: level.
		if (m_Api && m_Api->namespaces.count(owner))
		{
			known = true;
			for (const Function &f : m_Api->namespaces[owner]->functions)
				add(Candidate::kFunction, f.name, call(f), Signature(f), &f, owner);
		}
		// a class of the engine: clsid.stalker, the constants and the statics
		if (m_Api && m_Api->classes.count(owner))
		{
			known = true;
			const Class *c = m_Api->classes[owner];
			for (const Constant &k : c->constants)
				add(Candidate::kConstant, k.name, k.name, k.value.empty() ? k.group : k.group + " = " + k.value);
			for (const Function &f : c->methods)
				if (f.isStatic)
					add(Candidate::kFunction, f.name, call(f), Signature(f), &f, owner);
		}
		// a script: xr_logic.
		if (m_Project)
			if (const ScriptProject::File *file = m_Project->FindModule(owner))
			{
				known = true;
				for (const ScriptProject::Symbol &s : file->symbols)
					if (s.kind == ScriptProject::Symbol::kFunction)
						add(Candidate::kScript, s.name, s.name + s.params, owner + "." + s.name + s.params);
			}
		// string. table. math.
		auto lib = LuaLibraries().find(owner);
		if (lib != LuaLibraries().end())
		{
			known = true;
			for (const char *name : lib->second)
				add(Candidate::kLibrary, name, std::string(name) + "()", owner + "." + name);
		}
		// methods of the classes of this script: self:
		UpdateOutline(doc);
		for (const ScriptProject::Symbol &s : doc.outline)
			if (s.kind == ScriptProject::Symbol::kMethod && (owner == "self" || owner == s.owner || !known))
				add(Candidate::kMethod, s.name, s.name + s.params, s.owner + ":" + s.name + s.params);
		// an object: every method (after ':') or property (after '.') of the engine
		if (!known && m_Api)
		{
			if (separator == ':')
			{
				for (const auto &m : m_Api->methods)
				{
					const Function *f = m.second.front().second;
					std::string detail = Signature(*f);
					if (m.second.size() > 1)
						detail += "   (" + m.second.front().first->name + " +" + std::to_string(m.second.size() - 1) + ")";
					else
						detail += "   (" + m.second.front().first->name + ")";
					add(Candidate::kMethod, m.first, call(*f), detail, f, m.second.front().first->name);
				}
			}
			else
				for (const auto &p : m_Api->properties)
					add(Candidate::kProperty, p.first, p.first, p.second.front().second->type + "   (" + p.second.front().first->name + ")");
		}
	}
	else
	{
		for (const char *k : s_Keywords)
			add(Candidate::kKeyword, k, k, "keyword");
		UpdateOutline(doc);
		for (const ScriptProject::Symbol &s : doc.outline)
			if (s.kind != ScriptProject::Symbol::kMethod && s.kind != ScriptProject::Symbol::kClass)
				add(Candidate::kScript, s.name, s.name + s.params, "this script: " + s.name + s.params);
		if (m_Api)
		{
			for (const auto &g : m_Api->globals)
				add(Candidate::kFunction, g.first, call(*g.second.front()), Signature(*g.second.front()), g.second.front());
			for (const auto &n : m_Api->namespaces)
				add(Candidate::kNamespace, n.first, n.first, "namespace, " + std::to_string(n.second->functions.size()) + " functions");
			for (const auto &c : m_Api->classes)
				add(Candidate::kClass, c.first, c.first, "class " + c.second->cpp);
		}
		for (const char *g : s_LuaGlobals)
			add(Candidate::kLibrary, g, g, "Lua");
		for (const auto &lib : LuaLibraries())
			add(Candidate::kLibrary, lib.first, lib.first, "Lua library");
		if (m_Project)
		{
			for (const auto &m : m_Project->modules)
				add(Candidate::kModule, m.first, m.first, "script " + m_Project->files[m.second].relative);
			if (const ScriptProject::File *g = m_Project->FindModule("_g"))
				for (const ScriptProject::Symbol &s : g->symbols)
					if (s.kind == ScriptProject::Symbol::kFunction)
						add(Candidate::kScript, s.name, s.name + s.params, "_g." + s.name + s.params);
		}
		// the words of this text
		if (word.size() >= 2)
		{
			std::set<std::string> words;
			for (int l = 0; l < doc.editor.LineCount() && words.size() < 4000; ++l)
			{
				const std::string &s = doc.editor.Line(l);
				for (size_t i = 0; i < s.size();)
				{
					if (std::isalpha((unsigned char)s[i]) || s[i] == '_')
					{
						size_t k = i;
						while (k < s.size() && (std::isalnum((unsigned char)s[k]) || s[k] == '_'))
							++k;
						if (k - i >= 3)
							words.insert(s.substr(i, k - i));
						i = k;
					}
					else
						++i;
				}
			}
			for (const std::string &w : words)
				add(Candidate::kWord, w, w, "");
		}
	}
	std::sort(m_Candidates.begin(), m_Candidates.end(), [](const Candidate &a, const Candidate &b) {
		if (a.score != b.score)
			return a.score > b.score;
		if (a.text.size() != b.text.size())
			return a.text.size() < b.text.size();
		return a.text < b.text;
	});
	if (m_Candidates.size() > 300)
		m_Candidates.resize(300);
}

void ScriptIde::UpdateCompletion(Document &doc)
{
	CodeEditor &e = doc.editor;
	std::string qualifier;
	char separator = 0;
	const std::string word = e.WordAtCursor(&qualifier, &separator);
	const CodeEditor::Coord cursor = e.Cursor();
	const bool forced = m_CompleteForced;
	m_CompleteForced = false;
	// not in comments and strings
	const int color = cursor.col > 0 ? e.ColorAt(cursor.line, cursor.col - 1) : CodeEditor::cText;
	if (color == CodeEditor::cComment || color == CodeEditor::cString || color == CodeEditor::cNumber)
	{
		m_CompleteOpen = false;
		return;
	}
	bool refresh = forced;
	if (e.TypedThisFrame())
	{
		const char c = e.LastTyped();
		if (std::isalnum((unsigned char)c) || c == '_' || c == '.' || c == ':')
			refresh = !word.empty() || separator;
		else
			m_CompleteOpen = false;
		// "a .. b" is not a field
		if (c == '.' && cursor.col >= 2 && e.Line(cursor.line)[cursor.col - 2] == '.')
			refresh = false, m_CompleteOpen = false;
		// numbers: 1.5
		if (!word.empty() && std::isdigit((unsigned char)word[0]))
			refresh = false, m_CompleteOpen = false;
		if (separator && qualifier.empty())
			refresh = false;
	}
	else if (m_CompleteOpen && (e.Version() != m_CompleteVersion))
		refresh = true; // backspace
	else if (m_CompleteOpen && cursor.col != m_CompleteCol)
		m_CompleteOpen = false; // the arrows or the mouse moved it away
	if (m_CompleteOpen && cursor.line != m_CompleteLine)
		m_CompleteOpen = false;
	if (refresh)
	{
		if (word.empty() && !separator && !forced)
		{
			m_CompleteOpen = false;
			return;
		}
		Collect(doc, word, qualifier == "?" ? std::string() : qualifier, qualifier == "?" ? ':' : separator);
		m_CompleteOpen = !m_Candidates.empty();
		m_CompleteIndex = 0;
		m_CompleteScroll = 0;
		m_CompleteLine = cursor.line;
	}
	m_CompleteVersion = e.Version();
	m_CompleteCol = cursor.col;
	e.m_PopupOpen = m_CompleteOpen;
}

void ScriptIde::Accept(Document &doc, const Candidate &c)
{
	doc.editor.ReplaceWordAtCursor(c.insert.empty() ? c.text : c.insert);
	m_CompleteOpen = false;
	doc.editor.m_PopupOpen = false;
	doc.editor.Focus();
}

void ScriptIde::DrawCompletion(Document &doc)
{
	if (!m_CompleteOpen || m_Candidates.empty())
		return;
	CodeEditor &e = doc.editor;
	// the keys of the list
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
	float width = 260.f;
	for (int i = 0; i < count && i < 60; ++i)
		width = std::max(width, mono->CalcTextSizeA(fontSize, FLT_MAX, 0.f, m_Candidates[i].text.c_str()).x + row * 2.4f);
	width = std::min(width, 460.f);
	const float height = row * visible + 8.f;
	ImVec2 pos = e.CursorScreen();
	pos.x -= mono->CalcTextSizeA(fontSize, FLT_MAX, 0.f, e.WordAtCursor().c_str()).x + row + 6.f;
	pos.y += 4.f;
	const ImVec2 display = ImGui::GetIO().DisplaySize;
	if (pos.y + height > display.y - 30.f)
		pos.y -= height + e.LineHeight() + 8.f;
	pos.x = std::max(4.f, std::min(pos.x, display.x - width - 340.f));

	// keep the chosen row in sight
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
		// the typed letters are lit
		const std::string typed = Lower(e.WordAtCursor());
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
	// a scroll bar
	if (count > visible)
	{
		const float track = height - 12.f, thumb = std::max(18.f, track * visible / count);
		const float t = m_CompleteScroll / (row * (count - visible));
		const float y = pos.y + 6.f + (track - thumb) * t;
		draw->AddRectFilled(ImVec2(max.x - 5, y), ImVec2(max.x - 2, y + thumb), IM_COL32(255, 255, 255, 50), 2.f);
	}

	// the details of the chosen one at the side
	const Candidate &c = m_Candidates[m_CompleteIndex];
	if (!c.detail.empty())
	{
		const float wrap = 320.f;
		std::string text = c.detail;
		std::string note;
		if (c.fn && !c.fn->note.empty())
			note = c.fn->note;
		if (c.fn && !c.fn->known)
			note += (note.empty() ? "" : "\n") + std::string("Takes its arguments from the Lua stack itself");
		const ImVec2 size = ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), FLT_MAX, wrap, text.c_str());
		const ImVec2 noteSize = note.empty() ? ImVec2(0, 0) : ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), FLT_MAX, wrap, note.c_str());
		const ImVec2 p(max.x + 6.f, pos.y);
		const ImVec2 q(p.x + std::max(size.x, noteSize.x) + 20.f, p.y + size.y + (note.empty() ? 0 : noteSize.y + 8.f) + 16.f);
		draw->AddRectFilled(p, q, IM_COL32(30, 31, 37, 248), 7.f);
		draw->AddRect(p, q, IM_COL32(255, 255, 255, 22), 7.f);
		draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(p.x + 10, p.y + 8), kMemberColor, text.c_str(), nullptr, wrap);
		if (!note.empty())
			draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(p.x + 10, p.y + 16 + size.y), kDimColor, note.c_str(), nullptr, wrap);
	}
}

// ================================================================ hints

void ScriptIde::SignatureLine(const Function &f, const std::string &owner, const char *separator) { DrawSignature(f, owner, separator, false); }

void ScriptIde::DrawSignature(const Function &f, const std::string &owner, const char *separator, bool wrap)
{
	ImGui::PushFont(ModernUI::MonoFont());
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 2));
	const auto piece = [](const std::string &text, ImU32 color) {
		ImGui::TextColored(Color(color), "%s", text.c_str());
		ImGui::SameLine(0, 0);
	};
	if (f.constructor)
		piece(owner, kClassColor);
	else
	{
		if (!owner.empty())
		{
			piece(owner, owner == "_G" ? kGlobalColor : kClassColor);
			piece(separator, kDimColor);
		}
		piece(f.name, owner.empty() ? kGlobalColor : kMemberColor);
	}
	piece("(", kDimColor);
	// long ones: a parameter on a line
	float total = 0;
	for (const Param &p : f.params)
		total += ImGui::CalcTextSize((p.name + ": " + p.type + ", ").c_str()).x;
	const bool lines = wrap && total > ImGui::GetContentRegionAvail().x * 0.7f && f.params.size() > 1;
	if (!f.known)
		piece("...", kDimColor);
	else
		for (size_t i = 0; i < f.params.size(); ++i)
		{
			const Param &p = f.params[i];
			if (lines)
			{
				ImGui::NewLine();
				piece("    ", kDimColor);
			}
			piece(p.name.empty() ? "arg" + std::to_string(i + 1) : p.name, kTextColor);
			if (!p.type.empty())
			{
				piece(": ", kDimColor);
				piece(p.type, kClassColor);
			}
			if (i + 1 < f.params.size())
				piece(", ", kDimColor);
		}
	if (lines)
		ImGui::NewLine();
	piece(")", kDimColor);
	if (!f.returns.empty() && f.returns != "void")
	{
		piece(" -> ", kDimColor);
		piece(f.returns, kClassColor);
	}
	ImGui::NewLine();
	ImGui::PopStyleVar();
	ImGui::PopFont();
}

bool ScriptIde::Describe(const std::string &word, const std::string &qualifier, Document &doc)
{
	std::string owner = qualifier;
	const char sep = owner.empty() ? 0 : owner.back();
	if (sep == '.' || sep == ':')
		owner.pop_back();
	bool any = false;
	const auto title = [&](const char *kind, const std::string &text) {
		if (any)
			ImGui::Separator();
		any = true;
		ImGui::TextColored(Color(kDimColor), "%s", kind);
		ImGui::SameLine();
		ImGui::TextUnformatted(text.c_str());
	};
	const auto note = [](const Function &f) {
		if (!f.note.empty())
		{
			ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 460.f);
			ImGui::TextColored(Color(kConstColor), "%s", f.note.c_str());
			ImGui::PopTextWrapPos();
		}
		if (!f.known)
			ImGui::TextColored(Color(kDimColor), "Takes its arguments from the Lua stack itself");
	};
	if (m_Api)
	{
		const ApiIndex &api = *m_Api;
		if (!owner.empty() && api.namespaces.count(owner))
		{
			for (const Function &f : api.namespaces.at(owner)->functions)
				if (f.name == word)
				{
					any = true;
					DrawSignature(f, owner, ".", true);
					note(f);
				}
		}
		else if (!sep && api.globals.count(word))
		{
			for (const Function *f : api.globals.at(word))
			{
				any = true;
				DrawSignature(*f, "", "", true);
				note(*f);
			}
		}
		else if (!sep && api.classes.count(word))
		{
			const Class &c = *api.classes.at(word);
			ImGui::TextColored(Color(kKeywordColor), "class");
			ImGui::SameLine();
			ImGui::TextColored(Color(kClassColor), "%s", c.name.c_str());
			if (!c.bases.empty())
			{
				std::string bases;
				for (const std::string &b : c.bases)
					bases += (bases.empty() ? "" : ", ") + b;
				ImGui::SameLine();
				ImGui::TextColored(Color(kDimColor), ": %s", bases.c_str());
			}
			ImGui::TextColored(Color(kDimColor), "C++ %s  |  %d methods, %d properties, %d constants", c.cpp.c_str(), int(c.methods.size()),
				int(c.properties.size()), int(c.constants.size()));
			for (const Function &f : c.constructors)
				DrawSignature(f, c.name, "", true);
			any = true;
		}
		else if (!sep && api.namespaces.count(word))
		{
			any = true;
			ImGui::TextColored(Color(kKeywordColor), "namespace");
			ImGui::SameLine();
			ImGui::TextColored(Color(kGlobalColor), "%s", word.c_str());
			ImGui::TextColored(Color(kDimColor), "%d functions of the engine", int(api.namespaces.at(word)->functions.size()));
		}
		else if (sep && (api.methods.count(word) || api.properties.count(word)))
		{
			int shown = 0;
			if (api.methods.count(word))
				for (const auto &m : api.methods.at(word))
				{
					if (shown++ == 4)
					{
						ImGui::TextColored(Color(kDimColor), "... and %d more classes", int(api.methods.at(word).size()) - 4);
						break;
					}
					any = true;
					DrawSignature(*m.second, m.first->name, ":", true);
					note(*m.second);
				}
			if (api.properties.count(word))
				for (const auto &p : api.properties.at(word))
				{
					if (shown++ >= 5)
						break;
					any = true;
					ImGui::PushFont(ModernUI::MonoFont());
					ImGui::TextColored(Color(kClassColor), "%s", p.first->name.c_str());
					ImGui::SameLine(0, 0);
					ImGui::TextColored(Color(kDimColor), ".");
					ImGui::SameLine(0, 0);
					ImGui::TextColored(Color(kMemberColor), "%s", p.second->name.c_str());
					ImGui::SameLine(0, 0);
					ImGui::TextColored(Color(kDimColor), ": ");
					ImGui::SameLine(0, 0);
					ImGui::TextColored(Color(kClassColor), "%s%s", p.second->type.c_str(), p.second->readonly ? "  (read only)" : "");
					ImGui::PopFont();
				}
		}
	}
	if (any)
		return true;
	// the scripts
	if (m_Project)
	{
		if (!owner.empty())
			if (const ScriptProject::Symbol *s = m_Project->FindFunction(owner, word))
			{
				ImGui::PushFont(ModernUI::MonoFont());
				ImGui::TextColored(Color(kScriptColor), "%s.%s%s", owner.c_str(), s->name.c_str(), s->params.c_str());
				ImGui::PopFont();
				ImGui::TextColored(Color(kDimColor), "%s, line %d  |  Ctrl+click to open", m_Project->FindModule(owner)->relative.c_str(), s->line + 1);
				return true;
			}
		if (!sep)
			if (const ScriptProject::File *file = m_Project->FindModule(word))
			{
				int functions = 0;
				for (const ScriptProject::Symbol &s : file->symbols)
					functions += s.kind == ScriptProject::Symbol::kFunction;
				ImGui::TextColored(Color(kKeywordColor), "script");
				ImGui::SameLine();
				ImGui::TextColored(Color(kScriptColor), "%s", word.c_str());
				ImGui::TextColored(Color(kDimColor), "%s  |  %d functions  |  Ctrl+click to open", file->relative.c_str(), functions);
				return true;
			}
	}
	// this script
	UpdateOutline(doc);
	for (const ScriptProject::Symbol &s : doc.outline)
		if (s.name == word && (sep == ':' || sep == '.' ? s.kind == ScriptProject::Symbol::kMethod : s.kind != ScriptProject::Symbol::kMethod))
		{
			ImGui::PushFont(ModernUI::MonoFont());
			if (s.kind == ScriptProject::Symbol::kClass)
				ImGui::TextColored(Color(kClassColor), "class \"%s\"%s%s", s.name.c_str(), s.base.empty() ? "" : " : ", s.base.c_str());
			else
				ImGui::TextColored(Color(kScriptColor), "%s%s%s%s%s", s.kind == ScriptProject::Symbol::kLocal ? "local " : "", s.owner.c_str(),
					s.owner.empty() ? "" : ":", s.name.c_str(), s.params.c_str());
			ImGui::PopFont();
			ImGui::TextColored(Color(kDimColor), "line %d of this script", s.line + 1);
			return true;
		}
	if (!sep)
	{
		auto lib = LuaLibraries().find(word);
		if (lib != LuaLibraries().end() || IsLuaGlobal(word))
		{
			ImGui::TextColored(Color(kGlobalColor), "%s", word.c_str());
			ImGui::SameLine();
			ImGui::TextColored(Color(kDimColor), lib != LuaLibraries().end() ? "the Lua library" : "the Lua function");
			return true;
		}
	}
	return false;
}

void ScriptIde::DrawHover(Document &doc)
{
	std::string word, qualifier;
	ImVec2 screen;
	if (m_CompleteOpen || ImGui::IsAnyMouseDown() || !doc.editor.HoveredWord(word, qualifier, screen))
	{
		m_HoverKey.clear();
		return;
	}
	const std::string key = qualifier + word + std::to_string(int(screen.x)) + ":" + std::to_string(int(screen.y));
	if (key != m_HoverKey)
	{
		m_HoverKey = key;
		m_HoverStart = ImGui::GetTime();
		return;
	}
	if (ImGui::GetTime() - m_HoverStart < 0.35)
		return;
	ImGui::SetNextWindowPos(ImVec2(screen.x, screen.y + 4.f));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 8));
	ImGui::BeginTooltip();
	if (!Describe(word, qualifier, doc))
	{
		ImGui::EndTooltip();
		ImGui::PopStyleVar();
		// nothing known: no window at all
		return;
	}
	ImGui::EndTooltip();
	ImGui::PopStyleVar();
}

// ================================================================ the frame

void ScriptIde::HandleShortcuts()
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
	else if (pressed(ImGuiKey_F12) && doc)
	{
		std::string qualifier;
		const CodeEditor::Coord c = doc->editor.Cursor();
		// the whole word under the cursor
		const std::string &line = doc->editor.Line(c.line);
		int a = c.col, b = c.col;
		while (a > 0 && (std::isalnum((unsigned char)line[a - 1]) || line[a - 1] == '_'))
			--a;
		while (b < int(line.size()) && (std::isalnum((unsigned char)line[b]) || line[b] == '_'))
			++b;
		if (b > a)
		{
			if (a > 0 && (line[a - 1] == '.' || line[a - 1] == ':'))
			{
				int q = a - 1;
				while (q > 0 && (std::isalnum((unsigned char)line[q - 1]) || line[q - 1] == '_'))
					--q;
				qualifier = line.substr(q, a - q);
			}
			GoTo(line.substr(a, b - a), qualifier);
		}
	}
	else if (ctrl && (pressed(ImGuiKey_Equal) || pressed(ImGuiKey_KeypadAdd)))
		m_FontScale = std::min(2.5f, m_FontScale + 0.1f);
	else if (ctrl && (pressed(ImGuiKey_Minus) || pressed(ImGuiKey_KeypadSubtract)))
		m_FontScale = std::max(0.6f, m_FontScale - 0.1f);
	else if (ctrl && pressed(ImGuiKey_0))
		m_FontScale = 1.f;
}

void ScriptIde::DrawFindBar(Document &doc)
{
	CodeEditor &e = doc.editor;
	ImGuiStyle &style = ImGui::GetStyle();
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
			const bool replace = ImGui::InputTextWithHint("##replace", "Replace with", m_ReplaceText, sizeof(m_ReplaceText),
				ImGuiInputTextFlags_EnterReturnsTrue);
			ImGui::SameLine();
			if (ImGui::Button("Replace") || replace)
				e.ReplaceOne(m_ReplaceText);
			ImGui::SameLine();
			if (ImGui::Button("Replace all"))
			{
				const int n = e.ReplaceAll(m_ReplaceText);
				ELog.Msg(mtInformation, "Script Editor: %d replaced", n);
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
	(void)style;
}

void ScriptIde::DrawStatus(Document *doc, const ImVec2 &min, const ImVec2 &max)
{
	ImDrawList *draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled(min, max, IM_COL32(20, 21, 25, 255));
	draw->AddLine(min, ImVec2(max.x, min.y), IM_COL32(255, 255, 255, 14));
	const float y = min.y + (max.y - min.y - ImGui::GetFontSize()) * 0.5f;
	char left[256] = {}, right[256] = {};
	if (doc)
	{
		const CodeEditor::Coord c = doc->editor.Cursor();
		const std::string &line = doc->editor.Line(c.line);
		int column = 1;
		for (int i = 0; i < c.col && i < int(line.size()); ++i)
			column += line[i] == '\t' ? 4 - (column - 1) % 4 : ((line[i] & 0xC0) != 0x80);
		sprintf_s(left, "Ln %d, Col %d%s", c.line + 1, column, doc->editor.HasSelection() ? "  (selection)" : "");
		sprintf_s(right, "%s%s   %s   Lua   %d%%", doc->encoding.utf8 ? "UTF-8" : "Windows-1251", doc->encoding.bom ? " BOM" : "",
			doc->encoding.crlf ? "CRLF" : "LF", int(m_FontScale * 100.f + 0.5f));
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
		counter("Error", errorCount, IM_COL32(240, 110, 110, 255));
		counter("Warning", warningCount, IM_COL32(230, 190, 70, 255));
		x += 2.f;
	}
	else if (doc)
	{
		ModernUI::DrawPath(ModernUI::IconPath("Check"), ImVec2(x, y), ImGui::GetFontSize(), IM_COL32(110, 200, 130, 255), draw);
		x += ImGui::GetFontSize() + 14.f;
	}
	draw->AddText(ImVec2(x, y), kDimColor, left);
	// the engine on the right
	const ScriptApi::Engine *engine = FindEngine(m_Engine);
	std::string api = engine ? std::string(engine->title) : std::string();
	if (m_Fetcher.Busy())
		api += "  |  downloading API " + std::to_string(int(m_Fetcher.Progress() * 100)) + "%";
	else if (!m_Api)
		api += "  |  no API";
	const std::string all = std::string(right) + "     " + api;
	const float w = ImGui::CalcTextSize(all.c_str()).x;
	draw->AddText(ImVec2(max.x - w - 12.f, y), kDimColor, all.c_str());
}

void ScriptIde::DrawWelcome(const ImVec2 &min, const ImVec2 &max)
{
	const float width = std::min(560.f, max.x - min.x - 40.f);
	const float x = min.x + (max.x - min.x - width) * 0.5f;
	float top = min.y + std::max(30.f, (max.y - min.y) * 0.16f);
	ImGui::SetCursorScreenPos(ImVec2(x, top));
	ImGui::BeginGroup();
	ImGui::PushFont(ModernUI::BoldFont());
	ImGui::SetWindowFontScale(1.9f);
	ImGui::TextUnformatted("Script Editor");
	ImGui::SetWindowFontScale(1.f);
	ImGui::PopFont();
	ImGui::TextColored(Color(kDimColor), "Lua scripts of the game with the API of its engine at hand");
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
	if (action("Plus", "New script", "Ctrl+N"))
		NewDocument();
	if (action("Folder", "Open a script...", "Ctrl+O"))
	{
		const std::wstring path = PickFile(false, m_Root, L"");
		if (!path.empty())
			Open(path);
	}
	if (action("Layers", "Choose the scripts folder...", nullptr))
	{
		const std::wstring folder = PickFolder(m_Root);
		if (!folder.empty())
			SetRoot(folder);
	}
	if (!m_Api && !m_Fetcher.Busy())
	{
		const ScriptApi::Engine *engine = FindEngine(m_Engine);
		std::string label = std::string("Download the API of ") + (engine ? engine->title : "the engine");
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
			draw->AddText(ImVec2(pos.x + 10, pos.y + 4), kScriptColor, name.c_str());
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
		"Ctrl+Space completion   |   Ctrl+click or F12 go to definition   |   Ctrl+F find   |   Ctrl+Shift+F find in files   |   "
		"Ctrl+G go to line   |   Ctrl+/ comment   |   Ctrl+D duplicate   |   Alt+Up/Down move lines");
	ImGui::PopTextWrapPos();
	ImGui::EndGroup();
}

namespace
{
std::wstring g_OpenPath;
int g_OpenLine = -1;
} // namespace

void ScriptIde::RequestOpen(const std::wstring &path, int line)
{
	g_OpenPath = path;
	g_OpenLine = line;
}

void ScriptIde::ReloadExternalChanges()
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
		doc.checked = ~0u;
		doc.outlineVersion = ~0u;
		Check(doc, true);
		changed = true;
		ELog.Msg(mtInformation, "Script Editor: reloaded %s", Narrow(doc.path).c_str());
	}
	if (changed) Reindex();
}

void ScriptIde::DrawCentral(const ImVec2 &min, const ImVec2 &max)
{
	ReloadExternalChanges();
	if (!g_OpenPath.empty())
	{
		const std::wstring path = g_OpenPath;
		g_OpenPath.clear();
		Open(path, g_OpenLine);
	}
	// the background work
	if (std::shared_ptr<ScriptProject::Index> index = m_Indexer.Take())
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
	ImGui::Begin("###ScriptCentral", nullptr, flags);
	ImGui::PopStyleVar(3);

	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) || WantsKeyboard() || !ImGui::GetIO().WantTextInput)
		HandleShortcuts();
	// Ctrl+wheel: the size of the text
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

	// the tabs
	ImGui::SetCursorPos(ImVec2(6, 4));
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 6));
	int closeRequest = -1;
	if (ImGui::BeginTabBar("##scripts", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll | ImGuiTabBarFlags_TabListPopupButton))
	{
		for (int i = 0; i < int(m_Docs.size()); ++i)
		{
			Document &doc = *m_Docs[i];
			bool open = true;
			ImGuiTabItemFlags tabFlags = doc.editor.IsModified() ? ImGuiTabItemFlags_UnsavedDocument : 0;
			if (m_SelectTab == i)
				tabFlags |= ImGuiTabItemFlags_SetSelected;
			const std::string label = doc.title + "###doc" + std::to_string(doc.id);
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
			// the middle button closes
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
		const std::string id = "##editor" + std::to_string(doc->id);
		// keys of the list of completion are taken before the editor sees them
		doc->editor.m_PopupOpen = m_CompleteOpen;
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		doc->editor.BlockMouse = m_CompleteOpen && mouse.x >= m_CompleteMin.x && mouse.x < m_CompleteMax.x && mouse.y >= m_CompleteMin.y &&
								 mouse.y < m_CompleteMax.y;
		doc->editor.Render(id.c_str(), ImVec2(max.x - min.x, height));
		UpdateCompletion(*doc);
		if (doc->editor.Focused() || m_CompleteOpen)
			DrawCompletion(*doc);
		if (!m_CompleteOpen)
			DrawHover(*doc);
		Check(*doc);
		UpdatePerf(*doc);
		DrawStatus(doc, ImVec2(min.x, max.y - statusHeight), max);
	}
	ImGui::End();
	ImGui::PopStyleColor();

	if (closeRequest >= 0)
		Close(closeRequest);
}

void ScriptIde::DrawOverlays() {}

// ================================================================ menus and the toolbar

void ScriptIde::DrawMenu()
{
	if (!ImGui::BeginMainMenuBar())
		return;
	Document *doc = Active();
	if (ImGui::BeginMenu("File"))
	{
		if (ImGui::MenuItem("New script", "Ctrl+N"))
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
		if (ImGui::MenuItem("Scripts folder..."))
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
		if (ImGui::MenuItem("Indent", "Tab", false, on))
			doc->editor.Indent(false);
		if (ImGui::MenuItem("Outdent", "Shift+Tab", false, on))
			doc->editor.Indent(true);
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
		if (ImGui::MenuItem("Read the scripts again"))
			Reindex();
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("API"))
	{
		for (const ScriptApi::Engine &e : Engines())
		{
			const std::string label = std::string(e.title) + "  (" + e.subtitle + ")";
			const bool cached = ScriptProject::Exists(ApiCache(e.id));
			if (ImGui::MenuItem(label.c_str(), cached ? "downloaded" : nullptr, m_Engine == e.id))
				SelectEngine(e.id);
		}
		ImGui::Separator();
		if (ImGui::MenuItem(m_Api ? "Update from GitHub" : "Download from GitHub", nullptr, false, !m_Fetcher.Busy()))
			FetchApi();
		if (ImGui::MenuItem("Cancel the download", nullptr, false, m_Fetcher.Busy()))
			m_Fetcher.Cancel();
		const ScriptApi::Engine *engine = FindEngine(m_Engine);
		if (ImGui::MenuItem("Open the sources on GitHub", nullptr, false, engine != nullptr))
			OpenUrl(std::string("https://github.com/") + engine->repo + "/tree/" + engine->ref);
		ImGui::EndMenu();
	}
	ImGui::EndMainMenuBar();
}

void ScriptIde::DrawToolbarExtras()
{
	Document *doc = Active();
	if (Workspaces::ToolbarButton("New", "Plus", false, "New script (Ctrl+N)"))
		NewDocument();
	if (Workspaces::ToolbarButton("Open", "Folder", false, "Open a script (Ctrl+O)"))
	{
		const std::wstring path = PickFile(false, m_Root, L"");
		if (!path.empty())
			Open(path);
	}
	if (Workspaces::ToolbarButton("Save", "Save", false, "Save (Ctrl+S)", doc && (doc->editor.IsModified() || doc->path.empty())))
		SaveActive();
	if (Workspaces::ToolbarButton("Save all", "Copy", false, "Save every script (Ctrl+Shift+S)", AnyModified()))
		SaveAll();
	if (Workspaces::ToolbarButton("Find", "Search", m_FindOpen, "Find in this script (Ctrl+F)", doc != nullptr))
	{
		m_FindOpen = !m_FindOpen;
		m_FindMode = 0;
		m_FindFocus = m_FindOpen;
	}
	const ScriptApi::Engine *engine = FindEngine(m_Engine);
	std::string status = engine ? std::string(engine->title) : std::string("No engine");
	if (m_Fetcher.Busy())
		status += "  |  " + m_Fetcher.Status();
	else if (m_Api)
		status += "  |  " + std::to_string(m_Api->api.classes.size()) + " classes, " + std::to_string(m_Api->api.CountFunctions()) + " functions";
	else
		status += "  |  API not downloaded";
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

void ScriptIde::DrawPanels()
{
	DrawFiles();
	DrawOutline();
	DrawReference();
	DrawProblems();
	DrawSearch();
	DrawPerformance();
}

void ScriptIde::DrawFiles()
{
	if (!ImGui::Begin("Scripts###ScriptFiles"))
	{
		ImGui::End();
		return;
	}
	// the folder
	const std::string root = m_Root.empty() ? std::string("No folder") : Narrow(m_Root);
	ImGui::PushTextWrapPos(0);
	ImGui::TextColored(Color(kDimColor), "%s", root.c_str());
	ImGui::PopTextWrapPos();
	ImGui::SetNextItemWidth(-(ImGui::GetFrameHeight() * 2 + 6));
	ImGui::InputTextWithHint("##filter", "Filter scripts", m_FileFilter, sizeof(m_FileFilter));
	ImGui::SameLine(0, 4);
	if (IconButton("root", "Folder", "Choose the folder of the scripts"))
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
		ImGui::TextColored(Color(kDimColor), "Reading the scripts...");
		ImGui::End();
		return;
	}
	if (!m_Project || m_Project->files.empty())
	{
		ImGui::PushTextWrapPos(0);
		ImGui::TextColored(Color(kDimColor), m_Root.empty() ? "Choose the folder of the scripts: gamedata\\scripts of the game or of the mod."
															: "There are no .script files in this folder.");
		ImGui::PopTextWrapPos();
		ImGui::End();
		return;
	}
	ImGui::BeginChild("##files");
	const std::string filter = Lower(m_FileFilter);
	const auto fileRow = [&](const ScriptProject::File &file, const std::string &label) {
		bool open = false, modified = false;
		for (auto &d : m_Docs)
			if (_wcsicmp(d->path.c_str(), file.path.c_str()) == 0)
				open = true, modified = d->editor.IsModified();
		const Document *active = Active();
		const bool current = active && _wcsicmp(active->path.c_str(), file.path.c_str()) == 0;
		ImGui::PushStyleColor(ImGuiCol_Text, Color(open ? kScriptColor : kTextColor));
		const std::string text = label + (modified ? "  *" : "") + "##" + file.relative;
		if (ImGui::Selectable(text.c_str(), current))
			Open(file.path);
		ImGui::PopStyleColor();
		if (ImGui::IsItemHovered())
		{
			int functions = 0;
			for (const ScriptProject::Symbol &s : file.symbols)
				functions += s.kind == ScriptProject::Symbol::kFunction;
			ImGui::SetTooltip("%s\n%d functions", file.relative.c_str(), functions);
		}
	};
	if (!filter.empty())
	{
		for (const ScriptProject::File &file : m_Project->files)
			if (Lower(file.relative).find(filter) != std::string::npos)
				fileRow(file, file.relative);
	}
	else
	{
		// folders as a tree: the files are sorted by their folders already
		std::vector<std::string> stack; // the open folders
		int closedDepth = -1;			// a closed folder hides what is under it
		for (const ScriptProject::File &file : m_Project->files)
		{
			std::vector<std::string> parts;
			size_t start = 0;
			for (size_t i = 0; i < file.relative.size(); ++i)
				if (file.relative[i] == '\\' || file.relative[i] == '/')
				{
					parts.push_back(file.relative.substr(start, i - start));
					start = i + 1;
				}
			// close what this file is not in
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
				fileRow(file, file.module + file.relative.substr(file.relative.rfind('.')));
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

void ScriptIde::DrawOutline()
{
	if (!ImGui::Begin("Outline###ScriptOutline"))
	{
		ImGui::End();
		return;
	}
	Document *doc = Active();
	if (!doc)
	{
		ImGui::TextColored(Color(kDimColor), "No script is open");
		ImGui::End();
		return;
	}
	UpdateOutline(*doc);
	ImGui::SetNextItemWidth(-1);
	ImGui::InputTextWithHint("##outline", "Filter functions", m_OutlineFilter, sizeof(m_OutlineFilter));
	ImGui::BeginChild("##outlineList");
	const std::string filter = Lower(m_OutlineFilter);
	const int cursorLine = doc->editor.Cursor().line;
	// the function the cursor is in
	int current = -1;
	for (int i = 0; i < int(doc->outline.size()); ++i)
		if (doc->outline[i].line <= cursorLine)
			current = i;
	for (int i = 0; i < int(doc->outline.size()); ++i)
	{
		const ScriptProject::Symbol &s = doc->outline[i];
		if (!filter.empty() && Lower(s.name).find(filter) == std::string::npos && Lower(s.owner).find(filter) == std::string::npos)
			continue;
		ImGui::PushID(i);
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const float h = ImGui::GetTextLineHeight();
		const int kind = s.kind == ScriptProject::Symbol::kClass ? Candidate::kClass
						 : s.kind == ScriptProject::Symbol::kMethod ? Candidate::kMethod
						 : s.kind == ScriptProject::Symbol::kLocal	? Candidate::kWord
																	: Candidate::kScript;
		if (ImGui::Selectable("##s", i == current, 0, ImVec2(0, h)))
			doc->editor.GoToLine(s.line);
		KindBadge(ImGui::GetWindowDrawList(), ImVec2(pos.x, pos.y + 1), h - 2, kind);
		ImGui::SameLine(h + 6);
		std::string label = s.kind == ScriptProject::Symbol::kMethod ? s.owner + ":" + s.name : s.name;
		if (s.kind == ScriptProject::Symbol::kClass)
			ImGui::TextColored(Color(kClassColor), "%s", label.c_str());
		else
		{
			ImGui::TextColored(Color(s.kind == ScriptProject::Symbol::kLocal ? kDimColor : kTextColor), "%s", label.c_str());
			ImGui::SameLine(0, 0);
			ImGui::TextColored(Color(kDimColor), "%s", s.params.c_str());
		}
		ImGui::PopID();
	}
	if (doc->outline.empty())
		ImGui::TextColored(Color(kDimColor), "No functions");
	ImGui::EndChild();
	ImGui::End();
}

void ScriptIde::RebuildApiSearch()
{
	const std::string filter = Lower(m_ApiFilter);
	if (m_ApiBuiltFor == m_Api.get() && m_ApiFilterBuilt == filter)
		return;
	m_ApiBuiltFor = m_Api.get();
	m_ApiFilterBuilt = filter;
	m_ApiHits.clear();
	if (!m_Api || filter.empty())
		return;
	const auto push = [&](const ApiItem &item, const std::string &label, const std::string &owner) {
		ApiHit hit;
		hit.item = item;
		hit.label = label;
		hit.owner = owner;
		m_ApiHits.push_back(hit);
	};
	for (const Namespace &n : m_Api->api.namespaces)
	{
		if (!n.name.empty() && Contains(n.name, filter))
		{
			ApiItem item;
			item.ns = &n;
			push(item, n.name, "namespace");
		}
		for (const Function &f : n.functions)
			if (Contains(f.name, filter))
			{
				ApiItem item;
				item.ns = &n;
				item.fn = &f;
				push(item, n.name.empty() ? f.name : n.name + "." + f.name, n.name.empty() ? "global" : n.name);
			}
	}
	for (const Class &c : m_Api->api.classes)
	{
		if (Contains(c.name, filter) || Contains(c.cpp, filter))
		{
			ApiItem item;
			item.cls = &c;
			push(item, c.name, "class");
		}
		for (const Function &f : c.methods)
			if (Contains(f.name, filter))
			{
				ApiItem item;
				item.cls = &c;
				item.fn = &f;
				push(item, c.name + ":" + f.name, c.name);
			}
		for (const Property &p : c.properties)
			if (Contains(p.name, filter))
			{
				ApiItem item;
				item.cls = &c;
				item.prop = &p;
				push(item, c.name + "." + p.name, c.name);
			}
		for (const Constant &k : c.constants)
			if (Contains(k.name, filter))
			{
				ApiItem item;
				item.cls = &c;
				item.constant = &k;
				push(item, c.name + "." + k.name, c.name);
			}
	}
	// exact names first
	std::stable_sort(m_ApiHits.begin(), m_ApiHits.end(), [&](const ApiHit &a, const ApiHit &b) {
		const auto tail = [](const std::string &s) {
			const size_t at = s.find_last_of(".:");
			return at == std::string::npos ? s : s.substr(at + 1);
		};
		const bool ea = Lower(tail(a.label)) == filter, eb = Lower(tail(b.label)) == filter;
		if (ea != eb)
			return ea;
		const bool sa = Lower(tail(a.label)).compare(0, filter.size(), filter) == 0, sb = Lower(tail(b.label)).compare(0, filter.size(), filter) == 0;
		return sa && !sb;
	});
}

void ScriptIde::DrawApiTree()
{
	const ApiIndex &api = *m_Api;
	const auto leaf = [&](const ApiItem &item, const char *label, int kind, ImU32 color, const char *suffix) {
		ImGui::PushID(item.fn ? (const void *)item.fn : item.prop ? (const void *)item.prop : (const void *)item.constant);
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const float h = ImGui::GetTextLineHeight();
		const bool selected = m_ApiSelected == item;
		if (ImGui::Selectable("##leaf", selected, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0, h)))
		{
			m_ApiSelected = item;
			if (ImGui::IsMouseDoubleClicked(0) && Active() && item.fn)
			{
				const std::string owner = item.ns ? item.ns->name : item.cls ? item.cls->name : std::string();
				Active()->editor.Insert(CallSnippet(*item.fn, owner, item.cls && !item.fn->isStatic && !item.fn->constructor));
				Active()->editor.Focus();
			}
		}
		if (selected && m_ApiScroll)
		{
			ImGui::SetScrollHereY(0.3f);
			m_ApiScroll = false;
		}
		KindBadge(ImGui::GetWindowDrawList(), ImVec2(pos.x, pos.y + 1), h - 2, kind);
		ImGui::SameLine(0, 0);
		ImGui::SetCursorScreenPos(ImVec2(pos.x + h + 4, pos.y));
		ImGui::TextColored(Color(color), "%s", label);
		if (suffix && *suffix)
		{
			ImGui::SameLine(0, 0);
			ImGui::TextColored(Color(kDimColor), "%s", suffix);
		}
		ImGui::PopID();
	};
	const auto params = [](const Function &f) {
		if (!f.known)
			return std::string("(...)");
		return "(" + ParamNames(f) + ")";
	};
	// the global functions
	for (const Namespace &n : api.api.namespaces)
	{
		const bool global = n.name.empty();
		const std::string label = global ? std::string("Global functions") : n.name;
		const bool keepOpen = m_ApiScroll && m_ApiSelected.ns == &n;
		if (keepOpen)
			ImGui::SetNextItemOpen(true);
		ImGui::PushStyleColor(ImGuiCol_Text, Color(global ? kTextColor : kGlobalColor));
		const bool open = ImGui::TreeNodeEx(label.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth | (m_ApiSelected.ns == &n && !m_ApiSelected.fn ? ImGuiTreeNodeFlags_Selected : 0));
		ImGui::PopStyleColor();
		if (ImGui::IsItemClicked() && !global)
		{
			m_ApiSelected = ApiItem();
			m_ApiSelected.ns = &n;
		}
		ImGui::SameLine();
		ImGui::TextColored(Color(kDimColor), "%d", int(n.functions.size()));
		if (open)
		{
			for (const Function &f : n.functions)
			{
				ApiItem item;
				item.ns = &n;
				item.fn = &f;
				leaf(item, f.name.c_str(), Candidate::kFunction, kGlobalColor, params(f).c_str());
			}
			ImGui::TreePop();
		}
	}
	ImGui::Spacing();
	ImGui::TextColored(Color(kDimColor), "CLASSES");
	for (const Class &c : api.api.classes)
	{
		const bool keepOpen = m_ApiScroll && m_ApiSelected.cls == &c;
		if (keepOpen)
			ImGui::SetNextItemOpen(true);
		ImGui::PushStyleColor(ImGuiCol_Text, Color(kClassColor));
		const bool selected = m_ApiSelected.cls == &c && !m_ApiSelected.fn && !m_ApiSelected.prop && !m_ApiSelected.constant;
		const bool open = ImGui::TreeNodeEx(c.name.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth | (selected ? ImGuiTreeNodeFlags_Selected : 0));
		ImGui::PopStyleColor();
		if (selected && m_ApiScroll && !open)
		{
			ImGui::SetScrollHereY(0.3f);
			m_ApiScroll = false;
		}
		if (ImGui::IsItemClicked())
		{
			m_ApiSelected = ApiItem();
			m_ApiSelected.cls = &c;
		}
		if (!c.bases.empty())
		{
			ImGui::SameLine();
			ImGui::TextColored(Color(kDimColor), ": %s", c.bases.front().c_str());
		}
		if (open)
		{
			for (const Function &f : c.constructors)
			{
				ApiItem item;
				item.cls = &c;
				item.fn = &f;
				leaf(item, ("new " + c.name).c_str(), Candidate::kClass, kClassColor, params(f).c_str());
			}
			for (const Function &f : c.methods)
			{
				ApiItem item;
				item.cls = &c;
				item.fn = &f;
				leaf(item, ((f.isStatic ? "." : ":") + f.name).c_str(), Candidate::kMethod, kMemberColor, params(f).c_str());
			}
			for (const Property &p : c.properties)
			{
				ApiItem item;
				item.cls = &c;
				item.prop = &p;
				leaf(item, ("." + p.name).c_str(), Candidate::kProperty, IM_COL32(150, 200, 240, 255), (": " + p.type).c_str());
			}
			for (const Constant &k : c.constants)
			{
				ApiItem item;
				item.cls = &c;
				item.constant = &k;
				leaf(item, k.name.c_str(), Candidate::kConstant, kConstColor, k.value.empty() ? "" : (" = " + k.value).c_str());
			}
			ImGui::TreePop();
		}
	}
}

void ScriptIde::DrawApiDetails()
{
	const ApiItem &s = m_ApiSelected;
	const ScriptApi::Engine *engine = FindEngine(m_Engine);
	std::string file;
	int line = 0;
	ImGui::PushTextWrapPos(0);
	if (s.fn)
	{
		const std::string owner = s.ns ? s.ns->name : s.cls ? s.cls->name : std::string();
		const bool method = s.cls && !s.fn->isStatic && !s.fn->constructor;
		ImGui::TextColored(Color(kDimColor), s.fn->constructor ? "Constructor" : s.cls ? (s.fn->isStatic ? "Static function" : "Method")
																 : owner.empty() ? "Global function"
																				 : "Function");
		DrawSignature(*s.fn, owner, method ? ":" : ".", true);
		if (!s.fn->returnsCpp.empty() || !s.fn->params.empty())
		{
			std::string cpp;
			for (const Param &p : s.fn->params)
				cpp += (cpp.empty() ? "" : ", ") + p.cpp;
			ImGui::TextColored(Color(kDimColor), "C++: %s (%s)", s.fn->returnsCpp.c_str(), cpp.c_str());
		}
		if (!s.fn->note.empty())
			ImGui::TextColored(Color(kConstColor), "%s", s.fn->note.c_str());
		if (!s.fn->known)
			ImGui::TextColored(Color(kDimColor), "It reads its arguments from the Lua stack itself: see the source.");
		file = s.fn->file;
		line = s.fn->line;
		if (ImGui::Button("Insert") && Active())
		{
			Active()->editor.Insert(CallSnippet(*s.fn, owner, method));
			Active()->editor.Focus();
		}
		ImGui::SameLine();
		if (ImGui::Button("Copy"))
			ImGui::SetClipboardText(CallSnippet(*s.fn, owner, method).c_str());
	}
	else if (s.prop)
	{
		ImGui::TextColored(Color(kDimColor), s.prop->readonly ? "Property, read only" : "Property");
		ImGui::PushFont(ModernUI::MonoFont());
		ImGui::TextColored(Color(kClassColor), "%s", s.cls->name.c_str());
		ImGui::SameLine(0, 0);
		ImGui::TextColored(Color(kMemberColor), ".%s", s.prop->name.c_str());
		ImGui::SameLine(0, 0);
		ImGui::TextColored(Color(kDimColor), ": ");
		ImGui::SameLine(0, 0);
		ImGui::TextColored(Color(kClassColor), "%s", s.prop->type.c_str());
		ImGui::PopFont();
		if (!s.prop->cpp.empty())
			ImGui::TextColored(Color(kDimColor), "C++: %s", s.prop->cpp.c_str());
		file = s.prop->file;
		line = s.prop->line;
	}
	else if (s.constant)
	{
		ImGui::TextColored(Color(kDimColor), "Constant of %s", s.constant->group.empty() ? s.cls->name.c_str() : s.constant->group.c_str());
		ImGui::PushFont(ModernUI::MonoFont());
		ImGui::TextColored(Color(kClassColor), "%s", s.cls->name.c_str());
		ImGui::SameLine(0, 0);
		ImGui::TextColored(Color(kConstColor), ".%s", s.constant->name.c_str());
		if (!s.constant->value.empty())
		{
			ImGui::SameLine(0, 0);
			ImGui::TextColored(Color(kDimColor), " = %s", s.constant->value.c_str());
		}
		ImGui::PopFont();
		if (ImGui::Button("Insert") && Active())
		{
			Active()->editor.Insert(s.cls->name + "." + s.constant->name);
			Active()->editor.Focus();
		}
		file = s.cls->file;
		line = s.cls->line;
	}
	else if (s.cls)
	{
		const Class &c = *s.cls;
		ImGui::TextColored(Color(kDimColor), "Class");
		ImGui::PushFont(ModernUI::MonoFont());
		ImGui::TextColored(Color(kClassColor), "%s", c.name.c_str());
		ImGui::PopFont();
		if (!c.bases.empty())
		{
			ImGui::TextColored(Color(kDimColor), "Inherits");
			for (const std::string &b : c.bases)
			{
				ImGui::SameLine();
				const Class *base = m_Api->classes.count(b) ? m_Api->classes[b] : nullptr;
				if (base)
				{
					ImGui::PushStyleColor(ImGuiCol_Text, Color(kClassColor));
					if (ImGui::SmallButton(b.c_str()))
					{
						ApiItem item;
						item.cls = base;
						ShowApi(item, "");
					}
					ImGui::PopStyleColor();
				}
				else
					ImGui::TextColored(Color(kClassColor), "%s", b.c_str());
			}
		}
		ImGui::TextColored(Color(kDimColor), "C++ %s", c.cpp.c_str());
		ImGui::TextColored(Color(kDimColor), "%d methods, %d properties, %d constants", int(c.methods.size()), int(c.properties.size()),
			int(c.constants.size()));
		for (const Function &f : c.constructors)
			DrawSignature(f, c.name, "", true);
		file = c.file;
		line = c.line;
	}
	else if (s.ns)
	{
		ImGui::TextColored(Color(kDimColor), "Namespace");
		ImGui::PushFont(ModernUI::MonoFont());
		ImGui::TextColored(Color(kGlobalColor), "%s", s.ns->name.c_str());
		ImGui::PopFont();
		ImGui::TextColored(Color(kDimColor), "%d functions", int(s.ns->functions.size()));
	}
	else
		ImGui::TextColored(Color(kDimColor), "Choose a function or a class to see it here. Double click inserts a call into the script.");
	if (!file.empty() && engine)
	{
		char link[512];
		sprintf_s(link, "%s:%d", file.c_str(), line);
		ImGui::PushStyleColor(ImGuiCol_Text, Color(kScriptColor));
		if (ImGui::Selectable(link, false))
			OpenUrl(std::string("https://github.com/") + engine->repo + "/blob/" + engine->ref + "/" + file + (line ? "#L" + std::to_string(line) : ""));
		ImGui::PopStyleColor();
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("Open the source on GitHub");
	}
	ImGui::PopTextWrapPos();
}

void ScriptIde::DrawReference()
{
	if (!ImGui::Begin("API###ScriptApi"))
	{
		ImGui::End();
		return;
	}
	const ScriptApi::Engine *engine = FindEngine(m_Engine);
	// the engine
	ImGui::SetNextItemWidth(-1);
	const std::string preview = engine ? std::string(engine->title) + "  -  " + engine->subtitle : std::string("Choose the engine");
	if (ImGui::BeginCombo("##engine", preview.c_str(), ImGuiComboFlags_HeightLarge))
	{
		for (const ScriptApi::Engine &e : Engines())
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
				ModernUI::DrawPath(ModernUI::IconPath("Check"), ImVec2(pos.x + ImGui::GetContentRegionAvail().x - s - 4, pos.y + 4), s,
					IM_COL32(110, 200, 130, 255), draw);
			}
			ImGui::PopID();
		}
		ImGui::EndCombo();
	}
	// its state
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
		if (m_Api)
		{
			ImGui::TextColored(Color(kDimColor), "%d classes, %d functions  |  %s", int(m_Api->api.classes.size()), int(m_Api->api.CountFunctions()),
				m_Api->api.fetched.c_str());
			ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - ImGui::GetFrameHeight() * 2 - 2);
			if (IconButton("update", "Refresh", "Download the API again from GitHub"))
				FetchApi();
		}
		else
		{
			ImGui::PushTextWrapPos(0);
			ImGui::TextColored(Color(kDimColor), "The API of this engine is read from its sources on GitHub: the exports of the C++ code to Lua.");
			ImGui::PopTextWrapPos();
			ImGui::PushStyleColor(ImGuiCol_Button, Color(Accent(0.75f)));
			if (ImGui::Button("Download the API", ImVec2(-ImGui::GetFrameHeight() - 6, 0)))
				FetchApi();
			ImGui::PopStyleColor();
		}
		if (m_Api || true)
		{
			ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - ImGui::GetFrameHeight());
			if (IconButton("token", "Settings", "GitHub token", true, m_ShowToken))
			{
				m_ShowToken = !m_ShowToken;
				strncpy_s(m_TokenText, m_Token.c_str(), _TRUNCATE);
			}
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
		ImGui::TextColored(Color(kDimColor), "GitHub allows 60 requests an hour without a token. A personal token (no scopes needed) lifts the limit. It is kept in settings\\script_editor.ltx.");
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
	if (!m_Api)
	{
		ImGui::End();
		return;
	}
	// search
	ImGui::SetNextItemWidth(-1);
	ImGui::InputTextWithHint("##apisearch", "Search the API: level, give_info, game_object...", m_ApiFilter, sizeof(m_ApiFilter));
	RebuildApiSearch();
	const float details = std::max(150.f, ImGui::GetContentRegionAvail().y * 0.36f);
	ImGui::BeginChild("##apilist", ImVec2(0, ImGui::GetContentRegionAvail().y - details), false);
	if (m_ApiFilter[0])
	{
		if (m_ApiHits.empty())
			ImGui::TextColored(Color(kDimColor), "Nothing found");
		ImGuiListClipper clipper;
		clipper.Begin(int(m_ApiHits.size()));
		// the chosen one must be drawn to be scrolled to
		int scrollTo = -1;
		if (m_ApiScroll)
			for (int i = 0; i < int(m_ApiHits.size()); ++i)
				if (m_ApiHits[i].item == m_ApiSelected)
				{
					scrollTo = i;
					break;
				}
		if (scrollTo >= 0)
		{
			ImGui::SetScrollY(scrollTo * ImGui::GetTextLineHeightWithSpacing() - 40.f);
			m_ApiScroll = false;
		}
		while (clipper.Step())
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
			{
				const ApiHit &hit = m_ApiHits[i];
				ImGui::PushID(i);
				const ImVec2 pos = ImGui::GetCursorScreenPos();
				const float h = ImGui::GetTextLineHeight();
				if (ImGui::Selectable("##hit", m_ApiSelected == hit.item, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0, h)))
				{
					m_ApiSelected = hit.item;
					if (ImGui::IsMouseDoubleClicked(0) && Active() && hit.item.fn)
					{
						const std::string owner = hit.item.ns ? hit.item.ns->name : hit.item.cls ? hit.item.cls->name : std::string();
						Active()->editor.Insert(
							CallSnippet(*hit.item.fn, owner, hit.item.cls && !hit.item.fn->isStatic && !hit.item.fn->constructor));
						Active()->editor.Focus();
					}
				}
				const int kind = hit.item.fn ? (hit.item.cls ? Candidate::kMethod : Candidate::kFunction)
								 : hit.item.prop	 ? Candidate::kProperty
								 : hit.item.constant ? Candidate::kConstant
								 : hit.item.cls		 ? Candidate::kClass
													 : Candidate::kNamespace;
				KindBadge(ImGui::GetWindowDrawList(), ImVec2(pos.x, pos.y + 1), h - 2, kind);
				ImGui::SameLine(0, 0);
				ImGui::SetCursorScreenPos(ImVec2(pos.x + h + 4, pos.y));
				ImGui::TextUnformatted(hit.label.c_str());
				if (hit.item.fn)
				{
					ImGui::SameLine(0, 0);
					ImGui::TextColored(Color(kDimColor), "%s", hit.item.fn->known ? ("(" + ParamNames(*hit.item.fn) + ")").c_str() : "(...)");
				}
				ImGui::PopID();
			}
	}
	else
		DrawApiTree();
	ImGui::EndChild();
	ImGui::Separator();
	ImGui::BeginChild("##apidetails", ImVec2(0, 0), false);
	DrawApiDetails();
	ImGui::EndChild();
	ImGui::End();
}

void ScriptIde::DrawProblems()
{
	int count = 0;
	for (auto &d : m_Docs)
		count += int(d->errors.size());
	const std::string title = count ? "Problems (" + std::to_string(count) + ")###ScriptProblems" : std::string("Problems###ScriptProblems");
	if (!ImGui::Begin(title.c_str()))
	{
		ImGui::End();
		return;
	}
	if (!count)
	{
		IconText("Check", "No problems in the open scripts", IM_COL32(110, 200, 130, 255));
		if (!m_Lua.Available())
			ImGui::TextColored(Color(kDimColor), "LuaJIT.dll was not found: the syntax is not checked");
	}
	for (size_t i = 0; i < m_Docs.size(); ++i)
		for (const CodeEditor::Marker &m : m_Docs[i]->errors)
		{
			ImGui::PushID(int(i));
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
			ModernUI::DrawPath(ModernUI::IconPath(m.warning ? "Warning" : "Error"), pos, h,
				m.warning ? IM_COL32(230, 190, 70, 255) : IM_COL32(240, 90, 90, 255));
			ImGui::SameLine(0, 0);
			ImGui::SetCursorScreenPos(ImVec2(pos.x + h + 6, pos.y));
			ImGui::TextUnformatted(label.c_str());
			ImGui::PopID();
		}
	ImGui::End();
}

void ScriptIde::DrawSearch()
{
	if (m_SearchFocus)
		ImGui::SetNextWindowFocus();
	if (!ImGui::Begin("Find in Files###ScriptSearch"))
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
	const bool enter = ImGui::InputTextWithHint("##q", "Find in all scripts", m_SearchText, sizeof(m_SearchText), ImGuiInputTextFlags_EnterReturnsTrue);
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
			for (const ScriptProject::File &f : m_Project->files)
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
			ImGui::TextColored(Color(kScriptColor), "%s:%d", hit.relative.c_str(), hit.line + 1);
			ImGui::SameLine();
			// the line without its indent, the match lit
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
