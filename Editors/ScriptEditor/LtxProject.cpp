#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "LtxProject.h"
#include "ScriptProject.h"
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cstring>

namespace Ltx
{
namespace
{
bool IsIdent(char c) { return std::isalnum((unsigned char)c) || c == '_'; }
bool IsIdentStart(char c) { return std::isalpha((unsigned char)c) || c == '_'; }

void TrimRange(const std::string &s, int &a, int &b)
{
	while (a < b && std::isspace((unsigned char)s[a]))
		++a;
	while (b > a && std::isspace((unsigned char)s[b - 1]))
		--b;
}
} // namespace

std::string Lower(std::string s)
{
	for (char &c : s)
		c = char(std::tolower((unsigned char)c));
	return s;
}

const Entry *Section::Find(const std::string &key) const
{
	// the last one wins, as in the engine
	for (size_t i = entries.size(); i-- > 0;)
		if (entries[i].key == key)
			return &entries[i];
	return nullptr;
}

int Document::SectionAt(int line) const
{
	int found = -1;
	for (int i = 0; i < int(sections.size()); ++i)
	{
		if (sections[i].line > line)
			break;
		found = i;
	}
	return found;
}

// ================================================================ a line

Line Split(const std::string &s)
{
	Line out;
	const int n = int(s.size());
	int first = 0;
	while (first < n && std::isspace((unsigned char)s[first]))
		++first;
	if (first == n)
		return out;
	// the comment: ";" or "//" outside of quotes
	bool quoted = false;
	int end = n;
	for (int i = first; i < n; ++i)
	{
		if (s[i] == '"')
			quoted = !quoted;
		else if (!quoted && (s[i] == ';' || (s[i] == '/' && i + 1 < n && s[i + 1] == '/')))
		{
			out.commentCol = i;
			end = i;
			break;
		}
	}
	int a = first, b = end;
	TrimRange(s, a, b);
	if (a == b)
	{
		out.kind = out.commentCol >= 0 ? Line::kComment : Line::kEmpty;
		return out;
	}
	if (s[a] == '#')
	{
		if (s.compare(a, 8, "#include") == 0)
		{
			out.kind = Line::kInclude;
			const size_t q1 = s.find('"', a + 8);
			const size_t q2 = q1 == std::string::npos ? q1 : s.find('"', q1 + 1);
			if (q1 != std::string::npos && q2 != std::string::npos && int(q2) <= b)
			{
				out.valueCol = int(q1) + 1;
				out.valueEnd = int(q2);
			}
			else
				out.kind = Line::kBroken;
			return out;
		}
		out.kind = Line::kComment;
		out.commentCol = a;
		return out;
	}
	int bracket = a;
	if ((s[a] == '!' || s[a] == '@') && a + 1 < b && s[a + 1] == '[')
		bracket = a + 1;
	if (s[bracket] == '[')
	{
		const size_t close = s.find(']', bracket);
		if (close == std::string::npos || int(close) > b)
		{
			out.kind = Line::kBroken;
			out.nameCol = bracket + 1;
			out.nameEnd = b;
			return out;
		}
		out.kind = Line::kSection;
		int na = bracket + 1, nb = int(close);
		TrimRange(s, na, nb);
		out.nameCol = na;
		out.nameEnd = nb;
		int k = int(close) + 1;
		while (k < b && std::isspace((unsigned char)s[k]))
			++k;
		if (k < b && s[k] == ':')
		{
			out.colonCol = k;
			out.valueCol = k + 1;
			out.valueEnd = b;
		}
		// anything else after "]" the engine ignores
		return out;
	}
	out.kind = Line::kEntry;
	int eq = -1;
	for (int i = a; i < b; ++i)
		if (s[i] == '=')
		{
			eq = i;
			break;
		}
	int ka = a, kb = eq >= 0 ? eq : b;
	TrimRange(s, ka, kb);
	out.nameCol = ka;
	out.nameEnd = kb;
	if (eq >= 0)
	{
		int va = eq + 1, vb = b;
		TrimRange(s, va, vb);
		out.valueCol = va;
		out.valueEnd = vb;
	}
	return out;
}

// ================================================================ a document

Document Parse(const std::vector<std::string> &lines)
{
	Document doc;
	for (int l = 0; l < int(lines.size()); ++l)
	{
		const std::string &s = lines[l];
		const Line p = Split(s);
		switch (p.kind)
		{
		case Line::kSection:
		{
			if (!doc.sections.empty())
				doc.sections.back().endLine = l - 1;
			Section section;
			section.name = s.substr(p.nameCol, p.nameEnd - p.nameCol);
			section.line = l;
			section.nameCol = p.nameCol;
			const int bracket = int(s.find('['));
			if (bracket > 0 && (s[bracket - 1] == '!' || s[bracket - 1] == '@'))
				section.modifier = s[bracket - 1];
			if (section.name.empty())
				doc.problems.push_back(Problem{l, bracket, 2, "The section has no name"});
			if (p.colonCol >= 0)
			{
				int start = p.valueCol;
				for (int i = p.valueCol; i <= p.valueEnd; ++i)
					if (i == p.valueEnd || s[i] == ',')
					{
						int a = start, b = i;
						TrimRange(s, a, b);
						// the first word: "parent \n" is "parent" for the engine
						for (int w = a; w < b; ++w)
							if (std::isspace((unsigned char)s[w]))
							{
								b = w;
								break;
							}
						if (a < b)
						{
							section.parents.push_back(s.substr(a, b - a));
							section.parentCols.push_back(a);
						}
						else
							doc.problems.push_back(Problem{l, i, 1, "An empty name of a parent"});
						start = i + 1;
					}
			}
			section.endLine = int(lines.size()) - 1;
			doc.sections.push_back(section);
			break;
		}
		case Line::kEntry:
		{
			Entry e;
			e.key = s.substr(p.nameCol, p.nameEnd - p.nameCol);
			e.line = l;
			e.keyCol = p.nameCol;
			if (!e.key.empty() && e.key[0] == '!')
			{
				e.modifier = '!';
				e.key.erase(0, 1);
				++e.keyCol;
			}
			if (p.valueCol >= 0)
			{
				e.value = s.substr(p.valueCol, p.valueEnd - p.valueCol);
				e.valueCol = p.valueCol;
			}
			if (doc.sections.empty())
				doc.problems.push_back(Problem{l, p.nameCol, p.nameEnd - p.nameCol, "A parameter outside of any section: the engine drops it"});
			else if (e.key.empty())
				doc.problems.push_back(Problem{l, p.valueCol >= 0 ? p.valueCol - 1 : 0, 1, "A value without a name"});
			else
				doc.sections.back().entries.push_back(e);
			break;
		}
		case Line::kInclude:
			doc.includes.push_back(Include{s.substr(p.valueCol, p.valueEnd - p.valueCol), l, p.valueCol});
			break;
		case Line::kBroken:
			if (p.nameCol >= 0 && p.valueCol < 0)
				doc.problems.push_back(Problem{l, p.nameCol - 1, 1, "']' is missing"});
			else if (p.valueCol >= 0 && s.find('[') != std::string::npos)
				doc.problems.push_back(Problem{l, p.valueCol, p.valueEnd - p.valueCol, "Only ':' and the parents may follow the name of a section"});
			else
				doc.problems.push_back(Problem{l, -1, 0, "#include needs a path in quotes"});
			break;
		default:
			break;
		}
	}
	// no section at all: a list of console commands (user.ltx), not a config
	if (doc.sections.empty())
		doc.problems.erase(std::remove_if(doc.problems.begin(), doc.problems.end(),
							   [](const Problem &p) { return p.message.compare(0, 11, "A parameter") == 0; }),
			doc.problems.end());
	return doc;
}

Document Parse(const std::string &text)
{
	std::vector<std::string> lines;
	size_t start = 0;
	for (size_t i = 0; i <= text.size(); ++i)
		if (i == text.size() || text[i] == '\n')
		{
			size_t e = i;
			if (e > start && text[e - 1] == '\r')
				--e;
			lines.push_back(text.substr(start, e - start));
			start = i + 1;
		}
	return Parse(lines);
}

// ================================================================ the scripts

namespace
{
// Lua: the arguments of a call, raw
std::vector<std::string> LuaArguments(const std::string &t, size_t open, size_t &end)
{
	std::vector<std::string> args;
	int depth = 0;
	std::string current;
	size_t i = open;
	for (; i < t.size(); ++i)
	{
		const char c = t[i];
		if (c == '"' || c == '\'')
		{
			size_t k = i + 1;
			while (k < t.size() && t[k] != c && t[k] != '\n')
				k += t[k] == '\\' ? 2 : 1;
			current += t.substr(i, k + 1 - i);
			i = k;
			continue;
		}
		if (c == '-' && i + 1 < t.size() && t[i + 1] == '-')
		{
			while (i < t.size() && t[i] != '\n')
				++i;
			continue;
		}
		if (c == '(' || c == '{' || c == '[')
		{
			if (depth++ == 0)
				continue;
		}
		else if (c == ')' || c == '}' || c == ']')
		{
			if (--depth == 0)
			{
				args.push_back(current);
				break;
			}
		}
		else if (c == ',' && depth == 1)
		{
			args.push_back(current);
			current.clear();
			continue;
		}
		if (depth >= 1)
			current += c;
	}
	end = i;
	for (std::string &a : args)
	{
		size_t x = 0, y = a.size();
		while (x < y && std::isspace((unsigned char)a[x]))
			++x;
		while (y > x && std::isspace((unsigned char)a[y - 1]))
			--y;
		a = a.substr(x, y - x);
	}
	return args;
}

bool LuaLiteral(const std::string &a, std::string &value)
{
	if (a.size() < 2 || (a[0] != '"' && a[0] != '\'') || a.back() != a[0])
		return false;
	value = a.substr(1, a.size() - 2);
	return value.find(a[0]) == std::string::npos;
}

bool KeyLike(const std::string &s)
{
	if (s.empty() || s.size() > 64)
		return false;
	for (char c : s)
		if (!IsIdent(c) && c != '.' && c != '-')
			return false;
	return true;
}

bool ClsidLike(const std::string &s)
{
	if (s.size() < 2 || s.size() > 8)
		return false;
	bool upper = false;
	for (char c : s)
	{
		if (std::islower((unsigned char)c))
			return false;
		upper |= std::isupper((unsigned char)c) != 0;
		if (!IsIdent(c) && c != ' ')
			return false;
	}
	return upper;
}
} // namespace

void ReadScript(const std::string &t, const std::string &file, Index &index)
{
	int line = 0;
	for (size_t i = 0; i < t.size(); ++i)
	{
		const char c = t[i];
		if (c == '\n')
		{
			++line;
			continue;
		}
		if (c == '-' && i + 1 < t.size() && t[i + 1] == '-')
		{
			// a long comment --[[ ]] or to the end of the line
			if (i + 3 < t.size() && t[i + 2] == '[' && (t[i + 3] == '[' || t[i + 3] == '='))
			{
				const size_t close = t.find("]]", i + 4);
				const size_t stop = close == std::string::npos ? t.size() : close + 2;
				line += int(std::count(t.begin() + i, t.begin() + stop, '\n'));
				i = stop - 1;
				continue;
			}
			while (i < t.size() && t[i] != '\n')
				++i;
			--i;
			continue;
		}
		if (c == '"' || c == '\'')
		{
			size_t k = i + 1;
			while (k < t.size() && t[k] != c && t[k] != '\n')
				k += t[k] == '\\' ? 2 : 1;
			// any name in a string may be a parameter the script reads through its own helpers
			if (k < t.size() && k - i - 1 >= 3)
			{
				const std::string value = t.substr(i + 1, k - i - 1);
				if (KeyLike(value) && IsIdentStart(value[0]))
					index.scriptKeys.insert(value);
			}
			i = k;
			continue;
		}
		if (c == '[' && i + 1 < t.size() && t[i + 1] == '[')
		{
			const size_t close = t.find("]]", i + 2);
			const size_t stop = close == std::string::npos ? t.size() : close + 2;
			line += int(std::count(t.begin() + i, t.begin() + stop, '\n'));
			i = stop - 1;
			continue;
		}
		if (!IsIdentStart(c) || (i > 0 && (IsIdent(t[i - 1]))))
			continue;
		size_t e = i;
		while (e < t.size() && IsIdent(t[e]))
			++e;
		const std::string word = t.substr(i, e - i);
		size_t k = e;
		while (k < t.size() && (t[k] == ' ' || t[k] == '\t'))
			++k;
		// class "name" (base)
		if (word == "class" && k < t.size() && (t[k] == '"' || t[k] == '\''))
		{
			const size_t q = t.find(t[k], k + 1);
			if (q != std::string::npos)
			{
				const std::string name = t.substr(k + 1, q - k - 1);
				size_t p = q + 1;
				while (p < t.size() && (t[p] == ' ' || t[p] == '\t'))
					++p;
				if (p < t.size() && t[p] == '(')
				{
					const size_t close = t.find(')', p);
					if (close != std::string::npos)
					{
						std::string base = t.substr(p + 1, close - p - 1);
						base.erase(std::remove_if(base.begin(), base.end(), [](char ch) { return std::isspace((unsigned char)ch) != 0; }), base.end());
						if (!base.empty())
							index.luaBases[name] = base;
					}
				}
			}
			i = e - 1;
			continue;
		}
		if (k >= t.size() || t[k] != '(')
		{
			i = e - 1;
			continue;
		}
		const bool reader = word.compare(0, 2, "r_") == 0 || word.compare(0, 5, "read_") == 0 || word.find("line_exist") != std::string::npos ||
							word.find("cfg_get") != std::string::npos || word.find("GetParam") != std::string::npos ||
							word.find("get_param") != std::string::npos;
		const bool registers = word.size() > 9 && word.compare(word.size() - 9, 9, "_register") == 0;
		if (!reader && !registers)
		{
			i = e - 1;
			continue;
		}
		size_t end = k;
		const std::vector<std::string> args = LuaArguments(t, k, end);
		if (reader)
		{
			for (size_t a = 1; a < args.size(); ++a)
			{
				std::string value;
				if (LuaLiteral(args[a], value) && KeyLike(value))
					index.scriptKeys.insert(value);
			}
		}
		else
		{
			std::vector<std::string> literals;
			for (const std::string &a : args)
			{
				std::string value;
				if (LuaLiteral(a, value))
					literals.push_back(value);
			}
			int clsidAt = -1;
			for (int n = 0; n < int(literals.size()); ++n)
				if (ClsidLike(literals[n]))
				{
					clsidAt = n;
					break;
				}
			if (clsidAt >= 0 && literals.size() >= 2)
			{
				ScriptClass sc;
				sc.clsid = literals[clsidAt];
				while (!sc.clsid.empty() && sc.clsid.back() == ' ')
					sc.clsid.pop_back();
				sc.file = file;
				sc.line = line + 1;
				std::vector<std::string> before(literals.begin(), literals.begin() + clsidAt);
				if (clsidAt + 1 < int(literals.size()))
					sc.script = literals[clsidAt + 1];
				if (word == "cs_register" && before.size() >= 2)
					sc.client = before[0], sc.server = before[1];
				else if (word == "sv_register" && !before.empty())
					sc.server = before[0];
				else if (!before.empty())
					sc.client = before[0];
				index.scriptClasses.push_back(sc);
			}
		}
		line += int(std::count(t.begin() + i, t.begin() + std::min(end, t.size()), '\n'));
		i = std::min(end, t.size() - 1);
	}
}

// ================================================================ the index

const Section *Index::Find(const std::string &name, const File **file) const
{
	auto it = sections.find(Lower(name));
	if (it == sections.end() || it->second.empty())
		return nullptr;
	const auto &at = it->second.front();
	if (file)
		*file = &files[at.first];
	return &files[at.first].sections[at.second];
}

const ScriptClass *Index::FindScriptClass(const std::string &clsid) const
{
	for (const ScriptClass &c : scriptClasses)
		if (c.clsid == clsid)
			return &c;
	return nullptr;
}

namespace
{
void Walk(const std::wstring &dir, const std::wstring &relative, const wchar_t *ext, std::vector<std::pair<std::wstring, std::wstring>> &out,
	const std::atomic<bool> &cancel)
{
	WIN32_FIND_DATAW fd;
	HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE)
		return;
	std::vector<std::wstring> folders;
	do
	{
		const std::wstring name = fd.cFileName;
		if (name == L"." || name == L"..")
			continue;
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			folders.push_back(name);
		else
		{
			const size_t dot = name.find_last_of(L'.');
			if (dot != std::wstring::npos && _wcsicmp(name.c_str() + dot, ext) == 0)
				out.push_back(std::make_pair(dir + L"\\" + name, relative + name));
		}
	} while (FindNextFileW(h, &fd) && !cancel);
	FindClose(h);
	std::sort(folders.begin(), folders.end());
	for (const std::wstring &f : folders)
		Walk(dir + L"\\" + f, relative + f + L"\\", ext, out, cancel);
}
} // namespace

Indexer::~Indexer()
{
	m_Cancel = true;
	if (m_Thread.joinable())
		m_Thread.join();
}

void Indexer::Start(const std::wstring &root, const std::wstring &scripts)
{
	m_Cancel = true;
	if (m_Thread.joinable())
		m_Thread.join();
	m_Cancel = false;
	m_Busy = true;
	m_Thread = std::thread([this, root, scripts]() {
		std::shared_ptr<Index> index(new Index());
		index->root = root;
		index->scripts = scripts;
		std::vector<std::pair<std::wstring, std::wstring>> files;
		if (!root.empty())
			Walk(root, L"", L".ltx", files, m_Cancel);
		for (const auto &f : files)
		{
			if (m_Cancel)
				break;
			std::string text;
			ScriptProject::Encoding encoding;
			if (!ScriptProject::ReadText(f.first, text, encoding))
				continue;
			Document doc = Parse(text);
			File file;
			file.path = f.first;
			file.relative = ScriptProject::Narrow(f.second);
			file.sections = std::move(doc.sections);
			file.includes = std::move(doc.includes);
			index->files.push_back(std::move(file));
		}
		for (int fi = 0; fi < int(index->files.size()); ++fi)
		{
			const File &file = index->files[fi];
			for (int si = 0; si < int(file.sections.size()); ++si)
			{
				const Section &s = file.sections[si];
				const std::string low = Lower(s.name);
				auto &list = index->sections[low];
				if (list.empty())
					index->sectionNames.push_back(s.name);
				list.push_back(std::make_pair(fi, si));
				for (const std::string &p : s.parents)
					index->children[Lower(p)].push_back(s.name);
				for (const Entry &e : s.entries)
					++index->keyUses[e.key];
			}
		}
		std::sort(index->sectionNames.begin(), index->sectionNames.end());
		// what the scripts read
		std::vector<std::pair<std::wstring, std::wstring>> scriptFiles;
		if (!scripts.empty() && !m_Cancel)
			Walk(scripts, L"", L".script", scriptFiles, m_Cancel);
		for (const auto &f : scriptFiles)
		{
			if (m_Cancel)
				break;
			std::string text;
			if (ScriptProject::ReadBytes(f.first, text))
				ReadScript(text, ScriptProject::Narrow(f.second), *index);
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
} // namespace Ltx
