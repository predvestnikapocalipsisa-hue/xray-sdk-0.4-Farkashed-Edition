#define NOMINMAX
#include <windows.h>
#include "ScriptProject.h"
#include "ScriptApiFetch.h"
#include <algorithm>
#include <cctype>
#include <cstring>

namespace ScriptProject
{
namespace
{
bool IsName(unsigned char c) { return std::isalnum(c) || c == '_'; }

size_t SkipSpaces(const std::string &s, size_t i)
{
	while (i < s.size() && (s[i] == ' ' || s[i] == '\t'))
		++i;
	return i;
}

bool Word(const std::string &s, size_t i, const char *word)
{
	const size_t n = std::strlen(word);
	return s.compare(i, n, word) == 0 && (i + n >= s.size() || !IsName(s[i + n])) && (i == 0 || !IsName(s[i - 1]));
}

// "(a, b)" from the opening parenthesis
std::string Params(const std::string &s, size_t open)
{
	if (open >= s.size() || s[open] != '(')
		return "()";
	const size_t close = s.find(')', open);
	return close == std::string::npos ? s.substr(open) + ")" : s.substr(open, close - open + 1);
}

void ListFiles(const std::wstring &root, const std::wstring &relative, std::vector<File> &files, const std::atomic<bool> &cancel)
{
	WIN32_FIND_DATAW data;
	HANDLE find = FindFirstFileW((root + relative + L"*").c_str(), &data);
	if (find == INVALID_HANDLE_VALUE)
		return;
	std::vector<std::wstring> folders;
	do
	{
		const std::wstring name = data.cFileName;
		if (name == L"." || name == L"..")
			continue;
		if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
		{
			if (name[0] != L'.')
				folders.push_back(name);
			continue;
		}
		const size_t dot = name.rfind(L'.');
		if (dot == std::wstring::npos)
			continue;
		std::wstring ext = name.substr(dot);
		for (wchar_t &c : ext)
			c = wchar_t(towlower(c));
		if (ext != L".script" && ext != L".lua")
			continue;
		File file;
		file.path = root + relative + name;
		file.relative = Narrow(relative + name);
		file.module = Narrow(name.substr(0, dot));
		files.push_back(file);
	} while (FindNextFileW(find, &data) && !cancel);
	FindClose(find);
	std::sort(folders.begin(), folders.end());
	for (const std::wstring &folder : folders)
		ListFiles(root, relative + folder + L"\\", files, cancel);
}
} // namespace

// ================================================================ outline

std::vector<Symbol> Outline(const std::vector<std::string> &lines)
{
	std::vector<Symbol> out;
	int longComment = 0; // inside --[[ ]]
	for (int l = 0; l < int(lines.size()); ++l)
	{
		const std::string &s = lines[l];
		if (longComment)
		{
			if (s.find("]]") != std::string::npos)
				longComment = 0;
			continue;
		}
		size_t i = SkipSpaces(s, 0);
		if (s.compare(i, 4, "--[[") == 0 || s.compare(i, 4, "--[=") == 0)
		{
			if (s.find("]]", i + 4) == std::string::npos && s.find("]=", i + 4) == std::string::npos)
				longComment = 1;
			continue;
		}
		if (s.compare(i, 2, "--") == 0)
			continue;
		Symbol symbol;
		symbol.line = l;
		bool local = false;
		if (Word(s, i, "local"))
		{
			local = true;
			i = SkipSpaces(s, i + 5);
		}
		if (Word(s, i, "function"))
		{
			i = SkipSpaces(s, i + 8);
			const size_t start = i;
			while (i < s.size() && (IsName(s[i]) || s[i] == '.' || s[i] == ':'))
				++i;
			std::string name = s.substr(start, i - start);
			if (name.empty())
				continue;
			const size_t sep = name.find_last_of(".:");
			if (sep != std::string::npos)
			{
				symbol.kind = Symbol::kMethod;
				symbol.owner = name.substr(0, sep);
				symbol.name = name.substr(sep + 1);
			}
			else
			{
				symbol.kind = local ? Symbol::kLocal : Symbol::kFunction;
				symbol.name = name;
			}
			symbol.params = Params(s, SkipSpaces(s, i));
			out.push_back(symbol);
			continue;
		}
		if (!local && Word(s, i, "class"))
		{
			// class "name" (base)
			size_t q = SkipSpaces(s, i + 5);
			if (q < s.size() && (s[q] == '"' || s[q] == '\''))
			{
				const size_t end = s.find(s[q], q + 1);
				if (end != std::string::npos)
				{
					symbol.kind = Symbol::kClass;
					symbol.name = s.substr(q + 1, end - q - 1);
					const size_t open = s.find('(', end);
					if (open != std::string::npos)
					{
						const size_t close = s.find(')', open);
						if (close != std::string::npos)
						{
							std::string base = s.substr(open + 1, close - open - 1);
							base.erase(std::remove_if(base.begin(), base.end(), [](char c) { return c == ' ' || c == '\t'; }), base.end());
							symbol.base = base;
						}
					}
					out.push_back(symbol);
				}
			}
			continue;
		}
		// name = function(...) at the start of the line
		{
			const size_t start = i;
			while (i < s.size() && (IsName(s[i]) || s[i] == '.' || s[i] == ':'))
				++i;
			std::string name = s.substr(start, i - start);
			if (name.empty() || std::isdigit((unsigned char)name[0]))
				continue;
			i = SkipSpaces(s, i);
			if (i >= s.size() || s[i] != '=' || (i + 1 < s.size() && s[i + 1] == '='))
				continue;
			i = SkipSpaces(s, i + 1);
			if (!Word(s, i, "function"))
				continue;
			const size_t sep = name.find_last_of(".:");
			if (sep != std::string::npos)
			{
				symbol.kind = Symbol::kMethod;
				symbol.owner = name.substr(0, sep);
				symbol.name = name.substr(sep + 1);
			}
			else
			{
				symbol.kind = local ? Symbol::kLocal : Symbol::kFunction;
				symbol.name = name;
			}
			symbol.params = Params(s, SkipSpaces(s, i + 8));
			// only what is at the top of the file: an indented one is inside a function
			if (start == 0 || local || symbol.kind == Symbol::kMethod)
				out.push_back(symbol);
		}
	}
	return out;
}

std::vector<Symbol> Outline(const std::string &text)
{
	std::vector<std::string> lines;
	size_t start = 0;
	for (size_t i = 0; i <= text.size(); ++i)
		if (i == text.size() || text[i] == '\n')
		{
			size_t end = i;
			if (end > start && text[end - 1] == '\r')
				--end;
			lines.push_back(text.substr(start, end - start));
			start = i + 1;
		}
	return Outline(lines);
}

void TopLevelNames(const std::string &text, std::set<std::string> &names)
{
	size_t start = 0;
	int longComment = 0;
	while (start < text.size())
	{
		size_t end = text.find('\n', start);
		if (end == std::string::npos)
			end = text.size();
		const std::string line = text.substr(start, end - start);
		start = end + 1;
		if (longComment)
		{
			if (line.find("]]") != std::string::npos)
				longComment = 0;
			continue;
		}
		if (line.compare(0, 4, "--[[") == 0)
		{
			if (line.find("]]", 4) == std::string::npos)
				longComment = 1;
			continue;
		}
		// only what starts the line: an indented line is inside a function or a table
		if (line.empty() || !(std::isalpha((unsigned char)line[0]) || line[0] == '_'))
			continue;
		size_t i = 0;
		if (Word(line, 0, "function"))
		{
			i = SkipSpaces(line, 8);
			const size_t s = i;
			while (i < line.size() && IsName(line[i]))
				++i;
			if (i > s && (i >= line.size() || (line[i] != '.' && line[i] != ':')))
				names.insert(line.substr(s, i - s));
			continue;
		}
		if (Word(line, 0, "local") || Word(line, 0, "return") || Word(line, 0, "if") || Word(line, 0, "for") || Word(line, 0, "while"))
			continue;
		// a, b = ...
		std::vector<std::string> list;
		for (;;)
		{
			const size_t s = i;
			while (i < line.size() && IsName(line[i]))
				++i;
			if (i == s)
				break;
			list.push_back(line.substr(s, i - s));
			i = SkipSpaces(line, i);
			if (i < line.size() && line[i] == ',')
			{
				i = SkipSpaces(line, i + 1);
				continue;
			}
			break;
		}
		if (!list.empty() && i < line.size() && line[i] == '=' && (i + 1 >= line.size() || line[i + 1] != '='))
			names.insert(list.begin(), list.end());
	}
}

// ================================================================ index

const File *Index::FindModule(const std::string &name) const
{
	auto it = modules.find(name);
	return it == modules.end() ? nullptr : &files[it->second];
}

const Symbol *Index::FindFunction(const std::string &module, const std::string &name) const
{
	const File *file = FindModule(module);
	if (!file)
		return nullptr;
	for (const Symbol &s : file->symbols)
		if (s.kind == Symbol::kFunction && s.name == name)
			return &s;
	return nullptr;
}

Indexer::~Indexer()
{
	m_Cancel = true;
	if (m_Thread.joinable())
		m_Thread.join();
}

void Indexer::Start(const std::wstring &root)
{
	m_Cancel = true;
	if (m_Thread.joinable())
		m_Thread.join();
	m_Cancel = false;
	m_Busy = true;
	m_Thread = std::thread([this, root]() {
		std::shared_ptr<Index> index = std::make_shared<Index>();
		index->root = root;
		if (!root.empty())
		{
			std::wstring base = root;
			if (base.back() != L'\\' && base.back() != L'/')
				base += L'\\';
			index->root = base;
			ListFiles(base, std::wstring(), index->files, m_Cancel);
			for (size_t i = 0; i < index->files.size() && !m_Cancel; ++i)
			{
				File &file = index->files[i];
				std::string bytes;
				if (ReadBytes(file.path, bytes))
				{
					file.symbols = Outline(bytes);
					TopLevelNames(bytes, file.globals);
					for (const Symbol &s : file.symbols)
						if (s.kind == Symbol::kMethod)
						{
							index->methods.insert(s.name);
							index->fields.insert(s.owner + "." + s.name);
						}
						else if (s.kind == Symbol::kClass)
						{
							index->globals.insert(s.name);
							file.globals.insert(s.name); // module.class_name() works too
						}
					// what is called and how often: a name called again and again is real, even if the API misses it
					for (size_t i = 0; i < bytes.size(); ++i)
					{
						if (!(std::isalpha((unsigned char)bytes[i]) || bytes[i] == '_') || (i > 0 && IsName(bytes[i - 1])))
							continue;
						size_t k = i;
						while (k < bytes.size() && IsName(bytes[k]))
							++k;
						if (k < bytes.size() && bytes[k] == '(')
						{
							const char before = i > 0 ? bytes[i - 1] : ' ';
							if (before == ':')
								++index->uses[":" + bytes.substr(i, k - i)];
							else if (before != '.')
								++index->uses[bytes.substr(i, k - i)];
						}
						i = k;
					}
					// _G.name = ... and rawset(_G, "name", ...)
					for (size_t at = bytes.find("_G"); at != std::string::npos; at = bytes.find("_G", at + 2))
					{
						if (at > 0 && IsName(bytes[at - 1]))
							continue;
						size_t k = at + 2;
						if (k < bytes.size() && bytes[k] == '.')
							++k;
						else if (k + 1 < bytes.size() && bytes[k] == '[' && (bytes[k + 1] == '"' || bytes[k + 1] == '\''))
							k += 2;
						else if (k + 1 < bytes.size() && bytes[k] == ',')
						{
							++k;
							while (k < bytes.size() && (bytes[k] == ' ' || bytes[k] == '"' || bytes[k] == '\''))
								++k;
						}
						else
							continue;
						const size_t start = k;
						while (k < bytes.size() && IsName(bytes[k]))
							++k;
						if (k > start)
							index->globals.insert(bytes.substr(start, k - start));
					}
				}
				// the first one wins, as the game does it
				index->modules.emplace(file.module, int(i));
			}
		}
		if (!m_Cancel)
		{
			std::lock_guard<std::mutex> lock(m_Lock);
			m_Ready = index;
		}
		m_Busy = false;
	});
}

std::shared_ptr<Index> Indexer::Take()
{
	std::lock_guard<std::mutex> lock(m_Lock);
	std::shared_ptr<Index> ready = m_Ready;
	m_Ready.reset();
	return ready;
}

// ================================================================ search

Searcher::~Searcher()
{
	m_Cancel = true;
	if (m_Thread.joinable())
		m_Thread.join();
}

void Searcher::Start(const std::vector<std::pair<std::wstring, std::string>> &files, const std::string &query, bool matchCase, bool wholeWord)
{
	m_Cancel = true;
	if (m_Thread.joinable())
		m_Thread.join();
	m_Cancel = false;
	m_Busy = true;
	m_Done = 0;
	m_Total = int(files.size());
	{
		std::lock_guard<std::mutex> lock(m_Lock);
		m_Hits.clear();
	}
	m_Thread = std::thread([this, files, query, matchCase, wholeWord]() {
		const auto lower = [](std::string s) {
			for (char &c : s)
				c = char(std::tolower((unsigned char)c));
			return s;
		};
		// the files are compared in their own encoding: the query is made for both
		const std::string needleUtf8 = matchCase ? query : lower(query);
		const std::string needleAnsi = matchCase ? ScriptApi::FromUtf8ToAnsi(query) : lower(ScriptApi::FromUtf8ToAnsi(query));
		int found = 0;
		for (const auto &file : files)
		{
			if (m_Cancel || found > 5000)
				break;
			std::string bytes;
			if (ReadBytes(file.first, bytes))
			{
				bool utf8 = false;
				ScriptApi::ToUtf8(bytes, &utf8);
				const std::string &needle = utf8 ? needleUtf8 : needleAnsi;
				std::vector<Hit> hits;
				int line = 0;
				size_t start = 0;
				for (size_t i = 0; i <= bytes.size() && !needle.empty(); ++i)
				{
					if (i < bytes.size() && bytes[i] != '\n')
						continue;
					size_t end = i;
					if (end > start && bytes[end - 1] == '\r')
						--end;
					const std::string text = bytes.substr(start, end - start);
					const std::string hay = matchCase ? text : lower(text);
					for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + 1))
					{
						if (wholeWord && ((at > 0 && IsName(hay[at - 1])) || (at + needle.size() < hay.size() && IsName(hay[at + needle.size()]))))
							continue;
						Hit hit;
						hit.path = file.first;
						hit.relative = file.second;
						hit.line = line;
						// the column in the UTF-8 text of the editor
						hit.col = int(ScriptApi::ToUtf8(text.substr(0, at)).size());
						hit.length = int(query.size());
						hit.text = ScriptApi::ToUtf8(text);
						hits.push_back(hit);
						++found;
						break; // one hit for a line
					}
					++line;
					start = i + 1;
				}
				if (!hits.empty())
				{
					std::lock_guard<std::mutex> lock(m_Lock);
					m_Hits.insert(m_Hits.end(), hits.begin(), hits.end());
				}
			}
			++m_Done;
		}
		m_Busy = false;
	});
}

void Searcher::Take(std::vector<Hit> &into)
{
	std::lock_guard<std::mutex> lock(m_Lock);
	into.insert(into.end(), m_Hits.begin(), m_Hits.end());
	m_Hits.clear();
}

// ================================================================ files

std::wstring Widen(const std::string &utf8)
{
	if (utf8.empty())
		return std::wstring();
	const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0);
	std::wstring out(n, 0);
	MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), &out[0], n);
	return out;
}

std::string Narrow(const std::wstring &wide)
{
	if (wide.empty())
		return std::string();
	const int n = WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), nullptr, 0, nullptr, nullptr);
	std::string out(n, 0);
	WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), &out[0], n, nullptr, nullptr);
	return out;
}

std::wstring FileName(const std::wstring &path)
{
	const size_t slash = path.find_last_of(L"\\/");
	return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring Folder(const std::wstring &path)
{
	const size_t slash = path.find_last_of(L"\\/");
	return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash + 1);
}

bool Exists(const std::wstring &path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

bool ReadBytes(const std::wstring &path, std::string &bytes)
{
	HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return false;
	LARGE_INTEGER size;
	if (!GetFileSizeEx(file, &size) || size.QuadPart > 64 * 1024 * 1024)
	{
		CloseHandle(file);
		return false;
	}
	bytes.resize(size_t(size.QuadPart));
	DWORD read = 0;
	const bool ok = bytes.empty() || (ReadFile(file, &bytes[0], DWORD(bytes.size()), &read, nullptr) && read == bytes.size());
	CloseHandle(file);
	return ok;
}

bool ReadText(const std::wstring &path, std::string &utf8, Encoding &encoding)
{
	std::string bytes;
	if (!ReadBytes(path, bytes))
		return false;
	encoding = Encoding();
	if (bytes.size() >= 3 && (unsigned char)bytes[0] == 0xEF && (unsigned char)bytes[1] == 0xBB && (unsigned char)bytes[2] == 0xBF)
	{
		encoding.bom = true;
		bytes.erase(0, 3);
	}
	const size_t newline = bytes.find('\n');
	encoding.crlf = newline == std::string::npos || (newline > 0 && bytes[newline - 1] == '\r');
	bool wasUtf8 = false;
	utf8 = ScriptApi::ToUtf8(bytes, &wasUtf8);
	// pure ASCII is written back as it was: ANSI, the game's own encoding
	bool ascii = true;
	for (char c : bytes)
		if ((unsigned char)c >= 0x80)
		{
			ascii = false;
			break;
		}
	encoding.utf8 = encoding.bom || (wasUtf8 && !ascii);
	return true;
}

bool WriteText(const std::wstring &path, const std::string &utf8, const Encoding &encoding)
{
	std::string text = utf8;
	if (!encoding.crlf)
		text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
	std::string bytes = encoding.utf8 ? text : ScriptApi::FromUtf8ToAnsi(text);
	if (encoding.bom)
		bytes.insert(0, "\xEF\xBB\xBF");
	// through a temporary file: a failed write never leaves half a script
	const std::wstring temp = path + L".tmp~";
	HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return false;
	DWORD written = 0;
	const bool ok = bytes.empty() || (WriteFile(file, bytes.data(), DWORD(bytes.size()), &written, nullptr) && written == bytes.size());
	CloseHandle(file);
	if (!ok)
	{
		DeleteFileW(temp.c_str());
		return false;
	}
	if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
	{
		DeleteFileW(temp.c_str());
		return false;
	}
	return true;
}
} // namespace ScriptProject
