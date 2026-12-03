// Reading the Lua exports of an X-Ray engine out of its C++ sources.
// luabind exports look like:  module(L, "level")[ def("name", &func), class_<C, Base>("lua_name").def("m", &C::m) ... ]
// The parser follows the brackets of these expressions; the types of the parameters come from the declarations
// of the bound functions, found in the same sources.
#include "ScriptApi.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <sstream>
#include <set>
#include <unordered_map>

namespace ScriptApi
{
// ================================================================ engines

const std::vector<Engine> &Engines()
{
	static const std::vector<Engine> engines = {
		{"soc", "X-Ray Engine 1.0", "Shadow of Chernobyl", "OpenXRay/xray", "master", {"trunk/xr_3da/xrGame"}},
		{"cs", "X-Ray Engine 1.5", "Clear Sky", "OpenXRay/xray-15", "xd_dev", {"cs/engine/xrGame", "cs/engine/xrServerEntities"}},
		// The first commits of OpenXRay are the original 1.6.02
		{"cop", "X-Ray Engine 1.6", "Call of Pripyat", "OpenXRay/xray-16", "680b83a5d4f96ecb19faae107b5d094e215f0837",
			{"src/engine/xrGame", "src/engine/xrServerEntities"}},
		{"ogsr", "OGSR Engine", "SoC & CoP", "OGSR/OGSR-Engine", "main", {"ogsr_engine/xrGame", "ogsr_engine/xr_3da"}},
		{"openxray", "Open X-Ray", "Call of Pripyat", "OpenXRay/xray-16", "dev",
			{"src/xrGame", "src/xrServerEntities", "src/xrScriptEngine", "src/xrUICore", "src/xrEngine"}},
		{"axr", "Advanced X-Ray", "Call of Pripyat", "DanceManiac/Advanced-X-Ray-Public", "master",
			{"SourcesAXR/xrGame", "SourcesAXR/xrServerEntities", "SourcesAXR/xrScripts", "SourcesAXR/xrEngine"}},
		{"monolith", "Monolith Engine", "Anomaly", "themrdemonized/xray-monolith", "all-in-one-vs2022-wpo",
			{"src/xrGame", "src/xrServerEntities", "src/xrEngine"}},
	};
	return engines;
}

const Engine *FindEngine(const std::string &id)
{
	for (const Engine &e : Engines())
		if (id == e.id)
			return &e;
	return nullptr;
}

// ================================================================ api

const Class *Api::FindClass(const std::string &name) const
{
	for (const Class &c : classes)
		if (c.name == name)
			return &c;
	return nullptr;
}

const Namespace *Api::FindNamespace(const std::string &name) const
{
	for (const Namespace &n : namespaces)
		if (n.name == name)
			return &n;
	return nullptr;
}

size_t Api::CountFunctions() const
{
	size_t count = 0;
	for (const Class &c : classes)
		count += c.methods.size() + c.constructors.size();
	for (const Namespace &n : namespaces)
		count += n.functions.size();
	return count;
}

namespace
{
// ================================================================ text helpers

bool IsIdent(char c) { return std::isalnum((unsigned char)c) || c == '_'; }
bool IsIdentStart(char c) { return std::isalpha((unsigned char)c) || c == '_'; }

std::string Trim(const std::string &s)
{
	size_t a = 0, b = s.size();
	while (a < b && std::isspace((unsigned char)s[a]))
		++a;
	while (b > a && std::isspace((unsigned char)s[b - 1]))
		--b;
	return s.substr(a, b - a);
}

// Whitespace of any kind becomes one space
std::string Collapse(const std::string &s)
{
	std::string out;
	bool space = false;
	for (char c : s)
	{
		if (std::isspace((unsigned char)c))
			space = true;
		else
		{
			if (space && !out.empty())
				out += ' ';
			space = false;
			out += c;
		}
	}
	return out;
}

bool StartsWith(const std::string &s, const char *prefix) { return s.compare(0, std::strlen(prefix), prefix) == 0; }

// The position after the bracket closing the one at "open"; text.size() when there is none
size_t Match(const std::string &text, size_t open)
{
	const char o = text[open];
	const char c = o == '(' ? ')' : o == '[' ? ']' : o == '{' ? '}' : '>';
	int depth = 0;
	for (size_t i = open; i < text.size(); ++i)
	{
		const char ch = text[i];
		if (ch == '"' || ch == '\'')
		{
			// literals: their brackets do not count
			for (++i; i < text.size() && text[i] != ch; ++i)
				if (text[i] == '\\')
					++i;
			continue;
		}
		if (o == '<')
		{
			// angle brackets: only they count, a parenthesis inside is skipped whole
			if (ch == '(')
			{
				i = Match(text, i) - 1;
				continue;
			}
			if (ch == '<')
				++depth;
			else if (ch == '>')
			{
				if (--depth == 0)
					return i + 1;
			}
			else if (ch == ';' || ch == '{')
				return text.size();
			continue;
		}
		if (ch == '(' || ch == '[' || ch == '{')
			++depth;
		else if (ch == ')' || ch == ']' || ch == '}')
		{
			if (--depth == 0)
				return ch == c ? i + 1 : text.size();
		}
	}
	return text.size();
}

size_t SkipSpace(const std::string &text, size_t i)
{
	while (i < text.size() && std::isspace((unsigned char)text[i]))
		++i;
	return i;
}

// Arguments of a call between "open" and its parenthesis, split by the commas of the top level
std::vector<std::string> SplitArgs(const std::string &inner)
{
	std::vector<std::string> args;
	int depth = 0, angle = 0;
	std::string current;
	for (size_t i = 0; i < inner.size(); ++i)
	{
		const char ch = inner[i];
		if (ch == '"' || ch == '\'')
		{
			const size_t start = i;
			for (++i; i < inner.size() && inner[i] != ch; ++i)
				if (inner[i] == '\\')
					++i;
			current.append(inner, start, i - start + 1);
			continue;
		}
		if (ch == '(' || ch == '[' || ch == '{')
			++depth;
		else if (ch == ')' || ch == ']' || ch == '}')
			--depth;
		else if (ch == '<' && depth == 0)
		{
			// a template, not "less": the word before it is a name
			size_t k = current.size();
			while (k > 0 && current[k - 1] == ' ')
				--k;
			if (k > 0 && IsIdent(current[k - 1]))
				++angle;
		}
		else if (ch == '>' && depth == 0 && angle > 0)
			--angle;
		if (ch == ',' && depth == 0 && angle == 0)
		{
			args.push_back(Trim(current));
			current.clear();
			continue;
		}
		current += ch;
	}
	if (!Trim(current).empty() || !args.empty())
		args.push_back(Trim(current));
	return args;
}

bool StringLiteral(const std::string &arg, std::string &value)
{
	const std::string t = Trim(arg);
	if (t.size() < 2 || t[0] != '"')
		return false;
	const size_t end = t.find('"', 1);
	if (end == std::string::npos)
		return false;
	value = t.substr(1, end - 1);
	return true;
}

// ================================================================ cleaning of a file

struct Source
{
	const SourceFile *file = nullptr;
	std::string code;			  // comments, preprocessor lines and dead blocks are spaces
	std::vector<size_t> lines;	  // starts of the lines
	std::vector<std::string> notes; // comment of every line

	int Line(size_t pos) const { return int(std::upper_bound(lines.begin(), lines.end(), pos) - lines.begin()); }
	std::string Note(int line) const
	{
		// on the same line, or alone on the line above
		if (line >= 1 && line <= int(notes.size()) && !notes[line - 1].empty())
			return notes[line - 1];
		if (line >= 2 && !notes[line - 2].empty())
		{
			const size_t a = lines[line - 2], b = lines[line - 1];
			if (Trim(code.substr(a, b - a)).empty())
				return notes[line - 2];
		}
		return std::string();
	}
};

std::string CleanNote(std::string note)
{
	note = Collapse(note);
	while (!note.empty() && (note[0] == '/' || note[0] == '*' || note[0] == '!' || note[0] == ' ' || note[0] == '<'))
		note.erase(0, 1);
	while (!note.empty() && (note.back() == '/' || note.back() == '*' || note.back() == ' '))
		note.pop_back();
	// commented out code and separators are not notes
	if (note.size() < 3 || note.find("def(") != std::string::npos || note.find(".def") != std::string::npos ||
		note.find_first_not_of("-=_*/#~ ") == std::string::npos)
		return std::string();
	return note.substr(0, 300);
}

void Prepare(const SourceFile &file, Source &out)
{
	out.file = &file;
	const std::string &t = file.text;
	std::string &code = out.code;
	code = t;
	out.lines.push_back(0);
	for (size_t i = 0; i < t.size(); ++i)
		if (t[i] == '\n')
			out.lines.push_back(i + 1);
	out.notes.assign(out.lines.size(), std::string());
	const auto lineOf = [&](size_t pos) { return int(std::upper_bound(out.lines.begin(), out.lines.end(), pos) - out.lines.begin()) - 1; };
	const auto blank = [&](size_t a, size_t b) {
		for (size_t k = a; k < b && k < code.size(); ++k)
			if (code[k] != '\n')
				code[k] = ' ';
	};

	int dead = 0; // depth of "#if 0"
	bool lineStart = true;
	for (size_t i = 0; i < t.size();)
	{
		const char ch = t[i];
		if (ch == '\n')
		{
			lineStart = true;
			++i;
			continue;
		}
		if (lineStart && (ch == ' ' || ch == '\t'))
		{
			++i;
			continue;
		}
		if (lineStart && ch == '#')
		{
			// a preprocessor line with its continuations
			size_t end = i;
			while (end < t.size() && t[end] != '\n')
			{
				if (t[end] == '\\' && end + 1 < t.size() && (t[end + 1] == '\n' || t[end + 1] == '\r'))
					end = t.find('\n', end + 1);
				if (end == std::string::npos)
				{
					end = t.size();
					break;
				}
				++end;
			}
			std::string directive = Collapse(t.substr(i + 1, end - i - 1));
			if (StartsWith(directive, "if"))
			{
				if (dead)
					++dead;
				else if (directive == "if 0" || StartsWith(directive, "if 0 ") || StartsWith(directive, "if 0/"))
					dead = 1;
			}
			else if (StartsWith(directive, "endif") && dead)
				--dead;
			else if (StartsWith(directive, "else") && dead == 1)
				dead = 0;
			blank(i, end);
			i = end;
			lineStart = true;
			continue;
		}
		lineStart = false;
		if (dead)
		{
			const size_t end = t.find('\n', i);
			blank(i, end == std::string::npos ? t.size() : end);
			i = end == std::string::npos ? t.size() : end;
			continue;
		}
		if (ch == '/' && i + 1 < t.size() && t[i + 1] == '/')
		{
			size_t end = t.find('\n', i);
			if (end == std::string::npos)
				end = t.size();
			out.notes[lineOf(i)] = CleanNote(t.substr(i + 2, end - i - 2));
			blank(i, end);
			i = end;
			continue;
		}
		if (ch == '/' && i + 1 < t.size() && t[i + 1] == '*')
		{
			size_t end = t.find("*/", i + 2);
			end = end == std::string::npos ? t.size() : end + 2;
			out.notes[lineOf(i)] = CleanNote(t.substr(i + 2, end - i - 2));
			blank(i, end);
			i = end;
			continue;
		}
		if (ch == '"' || ch == '\'')
		{
			// raw strings are rare in these files: a simple literal
			for (++i; i < t.size() && t[i] != ch && t[i] != '\n'; ++i)
				if (t[i] == '\\')
					++i;
			++i;
			continue;
		}
		++i;
	}
}

// ================================================================ declarations of the sources

struct Declaration
{
	std::string ret;
	std::string params; // the text between the parentheses
	std::string owner;	// class of a member
	int file = -1;
};

struct Index
{
	std::unordered_map<std::string, std::vector<Declaration>> functions;
	std::unordered_map<std::string, std::string> members; // Class::member -> type
};

const std::set<std::string> &Keywords()
{
	static const std::set<std::string> words = {"return", "if", "else", "while", "for", "switch", "case", "new", "delete", "sizeof", "throw",
		"do", "goto", "typedef", "using", "namespace", "operator", "decltype", "static_assert", "alignof", "catch", "VERIFY", "R_ASSERT",
		"THROW", "R_ASSERT2", "VERIFY2", "Msg", "xr_new", "xr_delete", "define", "defined", "template"};
	return words;
}

std::string StripSpecifiers(std::string ret)
{
	static const char *words[] = {"static", "inline", "IC", "ICF", "ICN", "virtual", "extern", "explicit", "friend", "constexpr",
		"__forceinline", "_inline", "__inline", "public:", "private:", "protected:", "XRCORE_API", "ENGINE_API", "XRSCRIPTENGINE_API",
		"XRUICORE_API", "GAME_API", "_declspec(dllexport)", "__declspec(dllexport)", "__stdcall", "__cdecl", "__fastcall", "NODISCARD",
		"[[nodiscard]]", "IC_INLINE"};
	ret = Collapse(ret);
	bool changed = true;
	while (changed)
	{
		changed = false;
		for (const char *w : words)
		{
			const size_t n = std::strlen(w);
			if (ret.compare(0, n, w) == 0 && (ret.size() == n || !IsIdent(ret[n]) || !IsIdent(w[n - 1])))
			{
				ret = Trim(ret.substr(n));
				changed = true;
			}
		}
		if (StartsWith(ret, "template"))
		{
			const size_t open = ret.find('<');
			if (open != std::string::npos)
			{
				const size_t close = Match(ret, open);
				ret = Trim(ret.substr(close));
				changed = true;
			}
		}
	}
	return ret;
}

void IndexFile(const Source &src, int fileIndex, Index &index)
{
	const std::string &code = src.code;
	// classes around the positions: (body start, body end, name)
	struct Scope
	{
		size_t begin, end;
		std::string name;
	};
	std::vector<Scope> scopes;
	for (size_t i = 0; i + 6 < code.size(); ++i)
	{
		if (!IsIdentStart(code[i]) || (i > 0 && IsIdent(code[i - 1])))
			continue;
		const bool isClass = code.compare(i, 5, "class") == 0 && !IsIdent(code[i + 5]);
		const bool isStruct = code.compare(i, 6, "struct") == 0 && !IsIdent(code[i + 6]);
		if (!isClass && !isStruct)
			continue;
		size_t k = SkipSpace(code, i + (isClass ? 5 : 6));
		// macros between the keyword and the name (XRCORE_API...)
		std::string name;
		while (k < code.size() && IsIdentStart(code[k]))
		{
			size_t e = k;
			while (e < code.size() && IsIdent(code[e]))
				++e;
			name = code.substr(k, e - k);
			k = SkipSpace(code, e);
			if (k < code.size() && code[k] == '<')
				k = SkipSpace(code, Match(code, k));
		}
		if (name.empty())
			continue;
		// the body: "{" before ";"
		size_t brace = k;
		while (brace < code.size() && code[brace] != '{' && code[brace] != ';' && code[brace] != '(' && code[brace] != ')')
			++brace;
		if (brace >= code.size() || code[brace] != '{')
			continue;
		scopes.push_back({brace, Match(code, brace), name});
	}
	const auto ownerAt = [&](size_t pos) {
		const Scope *best = nullptr;
		for (const Scope &s : scopes)
			if (pos > s.begin && pos < s.end && (!best || s.begin > best->begin))
				best = &s;
		return best;
	};

	// functions: a name and "(" after a type, then "{" or ";" after ")"
	for (size_t i = 0; i < code.size(); ++i)
	{
		if (code[i] != '(')
			continue;
		size_t e = i;
		while (e > 0 && std::isspace((unsigned char)code[e - 1]))
			--e;
		size_t s = e;
		while (s > 0 && IsIdent(code[s - 1]))
			--s;
		if (s == e || !IsIdentStart(code[s]))
			continue;
		const std::string name = code.substr(s, e - s);
		// script_bind_macroses.h: _DECLARE_FUNCTION12(Name, Return, P1, P2)
		if (name.find("DECLARE_FUNCTION1") != std::string::npos)
		{
			const size_t close = Match(code, i);
			const std::vector<std::string> args = SplitArgs(code.substr(i + 1, close - i - 2));
			if (args.size() >= 2)
			{
				Declaration d;
				d.ret = args[1];
				static const char *names[] = {"f", "g", "h"};
				for (size_t k = 2; k < args.size() && k < 5; ++k)
					d.params += (k > 2 ? ", " : "") + args[k] + " " + names[k - 2];
				const Scope *scope = ownerAt(s);
				d.owner = scope ? scope->name : std::string();
				d.file = fileIndex;
				index.functions[Trim(args[0])].push_back(d);
			}
			continue;
		}
		if (Keywords().count(name))
			continue;
		// qualification: A::B::name
		size_t q = s;
		std::string qualifier;
		while (q >= 2 && code[q - 1] == ':' && code[q - 2] == ':')
		{
			size_t qs = q - 2;
			while (qs > 0 && IsIdent(code[qs - 1]))
				--qs;
			if (qs == q - 2)
				break;
			qualifier = code.substr(qs, q - 2 - qs);
			q = qs;
		}
		const size_t close = Match(code, i);
		if (close >= code.size())
			continue;
		size_t after = SkipSpace(code, close);
		// const, noexcept, override...
		for (;;)
		{
			bool more = false;
			for (const char *w : {"const", "noexcept", "override", "final", "throw()"})
			{
				const size_t n = std::strlen(w);
				if (code.compare(after, n, w) == 0 && (after + n >= code.size() || !IsIdent(code[after + n]) || w[n - 1] == ')'))
				{
					after = SkipSpace(code, after + n);
					more = true;
				}
			}
			if (!more)
				break;
		}
		if (after >= code.size())
			continue;
		const char next = code[after];
		const bool pure = next == '=' && code.compare(SkipSpace(code, after + 1), 1, "0") == 0;
		if (next != '{' && next != ';' && !pure && next != '-')
			continue;
		// the return type: back to the end of the previous statement
		size_t r = q;
		while (r > 0)
		{
			const char c = code[r - 1];
			if (c == ';' || c == '{' || c == '}' || c == ')' || c == ',' || c == '=' || c == '(' || c == '"')
				break;
			if (c == ':' && !(r >= 2 && code[r - 2] == ':') && !(r < code.size() && code[r] == ':'))
			{
				// "public:" stays a specifier, "a ? b : c" ends here
				size_t w = r - 1;
				while (w > 0 && std::isspace((unsigned char)code[w - 1]))
					--w;
				size_t ws = w;
				while (ws > 0 && IsIdent(code[ws - 1]))
					--ws;
				const std::string word = code.substr(ws, w - ws);
				if (word != "public" && word != "private" && word != "protected")
					break;
			}
			--r;
		}
		std::string ret = StripSpecifiers(code.substr(r, q - r));
		if (next == '-')
		{
			// trailing return type
			const size_t arrow = after;
			if (code.compare(arrow, 2, "->") != 0)
				continue;
			size_t end = arrow + 2;
			while (end < code.size() && code[end] != '{' && code[end] != ';')
				++end;
			ret = Trim(code.substr(arrow + 2, end - arrow - 2));
		}
		if (ret.empty() || ret.find_first_of("?!+|%^") != std::string::npos || ret == "else" || ret == "return")
			continue;
		// "a b c(" where a, b are not types is a call in an expression
		if (Keywords().count(ret) || ret.back() == '.' || (ret.size() >= 2 && ret.compare(ret.size() - 2, 2, "->") == 0))
			continue;
		Declaration d;
		d.ret = ret;
		d.params = Collapse(code.substr(i + 1, close - i - 2));
		const Scope *scope = ownerAt(s);
		d.owner = !qualifier.empty() ? qualifier : scope ? scope->name : std::string();
		d.file = fileIndex;
		index.functions[name].push_back(d);
	}

	// members of classes: "Type name;" right in the body
	for (const Scope &scope : scopes)
	{
		int depth = 0;
		size_t start = scope.begin + 1;
		for (size_t i = scope.begin + 1; i + 1 < scope.end; ++i)
		{
			const char c = code[i];
			if (c == '{' || c == '(')
				++depth;
			else if (c == '}' || c == ')')
			{
				--depth;
				if (depth == 0 && c == '}')
					start = i + 1;
			}
			else if (c == ':' && depth == 0 && i + 1 < code.size() && code[i + 1] != ':' && code[i - 1] != ':')
				start = i + 1; // after "public:"
			else if (c == ';' && depth == 0)
			{
				std::string statement = Collapse(code.substr(start, i - start));
				start = i + 1;
				const size_t eq = statement.find('=');
				if (eq != std::string::npos)
					statement = Trim(statement.substr(0, eq));
				const size_t bracket = statement.find('[');
				if (bracket != std::string::npos)
					statement = Trim(statement.substr(0, bracket));
				if (statement.empty() || statement.find('(') != std::string::npos || StartsWith(statement, "typedef") ||
					StartsWith(statement, "using") || StartsWith(statement, "friend"))
					continue;
				size_t e = statement.size();
				size_t s = e;
				while (s > 0 && IsIdent(statement[s - 1]))
					--s;
				if (s == 0 || s == e)
					continue;
				const std::string type = StripSpecifiers(statement.substr(0, s));
				if (type.empty() || type.back() == ',')
					continue;
				index.members[scope.name + "::" + statement.substr(s)] = type;
			}
		}
	}
}

// ================================================================ types

struct Types
{
	std::unordered_map<std::string, std::string> classes; // C++ name -> Lua name

	static std::string Bare(std::string t)
	{
		t = Collapse(t);
		static const char *words[] = {"const ", "volatile ", "struct ", "class ", "typename ", "enum "};
		for (const char *w : words)
		{
			size_t at;
			while ((at = t.find(w)) != std::string::npos && (at == 0 || !IsIdent(t[at - 1])))
				t.erase(at, std::strlen(w));
		}
		while (!t.empty() && (t.back() == '&' || t.back() == '*' || t.back() == ' '))
			t.pop_back();
		if (StartsWith(t, "const") && t.size() > 5 && !IsIdent(t[5]))
			t = Trim(t.substr(5));
		if (t.size() > 6 && t.compare(t.size() - 6, 6, " const") == 0)
			t.erase(t.size() - 6);
		while (!t.empty() && (t.back() == '&' || t.back() == '*' || t.back() == ' '))
			t.pop_back();
		return Trim(t);
	}

	static std::string Last(const std::string &t)
	{
		// the last part of a qualified name, outside of template arguments
		int angle = 0;
		size_t cut = 0;
		for (size_t i = 0; i + 1 < t.size(); ++i)
		{
			if (t[i] == '<')
				++angle;
			else if (t[i] == '>')
				--angle;
			else if (!angle && t[i] == ':' && t[i + 1] == ':')
				cut = i + 2;
		}
		return t.substr(cut);
	}

	std::string Lua(const std::string &cpp) const
	{
		const std::string raw = Collapse(cpp);
		if (raw.empty())
			return std::string();
		const bool pointerToChar = raw.find("char") != std::string::npos && raw.find('*') != std::string::npos;
		if (pointerToChar)
			return "string";
		const std::string bare = Bare(raw);
		const std::string last = Last(bare);
		if (last == "void")
			return raw.find('*') != std::string::npos ? "userdata" : "nil";
		auto found = classes.find(bare);
		if (found == classes.end())
			found = classes.find(last);
		if (found != classes.end())
			return found->second;
		static const std::unordered_map<std::string, std::string> known = {
			{"bool", "boolean"}, {"BOOL", "boolean"},
			{"float", "number"}, {"double", "number"}, {"int", "number"}, {"unsigned", "number"}, {"long", "number"}, {"short", "number"},
			{"u8", "number"}, {"u16", "number"}, {"u32", "number"}, {"u64", "number"}, {"s8", "number"}, {"s16", "number"},
			{"s32", "number"}, {"s64", "number"}, {"size_t", "number"}, {"int32_t", "number"}, {"uint32_t", "number"},
			{"int64_t", "number"}, {"uint64_t", "number"}, {"uint16_t", "number"}, {"uint8_t", "number"}, {"DWORD", "number"},
			{"WORD", "number"}, {"BYTE", "number"}, {"unsigned int", "number"}, {"unsigned short", "number"}, {"unsigned char", "number"},
			{"char", "number"}, {"ptrdiff_t", "number"}, {"lua_Number", "number"}, {"lua_Integer", "number"},
			{"LPCSTR", "string"}, {"LPSTR", "string"}, {"pcstr", "string"}, {"pstr", "string"}, {"shared_str", "string"},
			{"xr_string", "string"}, {"string", "string"}, {"std::string", "string"}, {"string_path", "string"}, {"str_c", "string"},
			{"Fvector", "vector"}, {"Fvector3", "vector"}, {"_vector3<float>", "vector"}, {"Fvector2", "vector2"},
			{"_vector2<float>", "vector2"}, {"Fmatrix", "matrix"}, {"_matrix<float>", "matrix"}, {"Fbox", "Fbox"},
			{"Frect", "Frect"}, {"Fcolor", "fcolor"}, {"Ivector2", "Ivector2"},
			{"lua_State", "lua_State"},
		};
		auto k = known.find(bare);
		if (k == known.end())
			k = known.find(last);
		if (k != known.end())
			return k->second;
		if (bare.find("functor") != std::string::npos || bare.find("std::function") != std::string::npos)
			return "function";
		if (last == "object" || last == "adl::object" || bare.find("luabind::object") != std::string::npos ||
			bare.find("argument") != std::string::npos)
			return "any";
		if (bare.find("vector<") != std::string::npos || bare.find("xr_map") != std::string::npos || bare.find("xr_set") != std::string::npos)
			return "table";
		// identifiers and enums of the game: ALife::_OBJECT_ID, ETaskState...
		if (!last.empty() && ((last[0] == '_' && last.size() > 1 && std::isupper((unsigned char)last[1])) ||
								 (last[0] == 'E' && last.size() > 1 && std::isupper((unsigned char)last[1]) && last.find('<') == std::string::npos) ||
								 last.find("_ID") != std::string::npos || last.find("Type") == last.size() - 4))
			return "number";
		return last;
	}
};

void ParseParams(const std::string &text, const Types &types, std::vector<Param> &out)
{
	out.clear();
	const std::string t = Trim(text);
	if (t.empty() || t == "void")
		return;
	for (std::string arg : SplitArgs(t))
	{
		const size_t eq = arg.find('=');
		if (eq != std::string::npos)
			arg = Trim(arg.substr(0, eq));
		if (arg.empty() || arg == "...")
			continue;
		Param p;
		// the last word is the name when something stands before it that is not a qualifier
		size_t e = arg.size();
		while (e > 0 && arg[e - 1] == ']')
			e = arg.rfind('[', e - 1);
		size_t s = e;
		while (s > 0 && IsIdent(arg[s - 1]))
			--s;
		std::string type = arg;
		if (s > 0 && s < e)
		{
			const std::string before = Trim(arg.substr(0, s));
			const bool qualifier = before.size() >= 2 && before.compare(before.size() - 2, 2, "::") == 0;
			const bool lonelyConst = before == "const" || before == "unsigned" || before == "signed";
			if (!before.empty() && !qualifier && !lonelyConst && (IsIdent(before.back()) || before.back() == '*' || before.back() == '&' || before.back() == '>'))
			{
				p.name = arg.substr(s, e - s);
				type = before;
			}
		}
		p.cpp = Collapse(type);
		p.type = types.Lua(p.cpp);
		out.push_back(p);
	}
}

void NameParams(std::vector<Param> &params)
{
	std::map<std::string, int> used;
	for (Param &p : params)
		if (!p.name.empty())
			++used[p.name];
	for (Param &p : params)
	{
		if (!p.name.empty())
			continue;
		std::string base = p.type == "game_object" ? "obj" : p.type == "string" ? "str" : p.type == "number" ? "value" :
						   p.type == "boolean" ? "flag" : p.type == "vector" ? "vec" : p.type == "function" ? "callback" :
						   p.type == "any" ? "arg" : p.type.empty() ? "arg" : p.type;
		for (char &c : base)
			c = char(std::tolower((unsigned char)c));
		if (!IsIdentStart(base[0]))
			base = "arg";
		std::string name = base;
		for (int n = 2; used.count(name); ++n)
			name = base + std::to_string(n);
		used[name] = 1;
		p.name = name;
	}
}

// ================================================================ exports

struct Parser
{
	const std::vector<SourceFile> &files;
	std::vector<Source> sources;
	Index index;
	Types types;
	Api &api;

	// classes found: Lua name -> index in api.classes; C++ names of classes known only by their C++ type
	std::map<std::string, size_t> byName;
	std::map<std::string, std::vector<std::string>> templateArgs; // Lua name -> all C++ arguments of class_<...>
	std::map<std::string, size_t> namespaces;

	Parser(const std::vector<SourceFile> &f, Api &a) : files(f), api(a) {}

	Class &ClassByName(const std::string &name, const std::string &cpp)
	{
		auto found = byName.find(name);
		if (found != byName.end())
		{
			Class &c = api.classes[found->second];
			if (c.cpp.empty())
				c.cpp = cpp;
			return c;
		}
		byName[name] = api.classes.size();
		api.classes.push_back(Class());
		api.classes.back().name = name;
		api.classes.back().cpp = cpp;
		return api.classes.back();
	}

	Namespace &NamespaceByName(const std::string &name)
	{
		auto found = namespaces.find(name);
		if (found != namespaces.end())
			return api.namespaces[found->second];
		namespaces[name] = api.namespaces.size();
		api.namespaces.push_back(Namespace());
		api.namespaces.back().name = name;
		return api.namespaces.back();
	}

	// ---- the signature of a bound expression
	struct Bound
	{
		std::string ret;
		std::string params;
		bool known = false;
		bool member = false; // a member function of the class: no "self" in the parameters
	};

	Bound Resolve(std::string expr, const std::string &ownerCpp, int fileIndex)
	{
		Bound b;
		expr = Collapse(expr);
		// (&f), ((R(*)(P)) & f): the outer parentheses go
		for (;;)
		{
			while (!expr.empty() && (expr[0] == '&' || expr[0] == ' '))
				expr.erase(0, 1);
			if (expr.size() > 2 && expr[0] == '(' && Match(expr, 0) == expr.size())
				expr = Trim(expr.substr(1, expr.size() - 2));
			else
				break;
		}
		// a cast to a pointer of a function: (R (C::*)(P) const)(&C::f), (R(*)(P))(f)
		if (!expr.empty() && expr[0] == '(')
		{
			const size_t close = Match(expr, 0);
			const std::string cast = expr.substr(1, close >= 2 ? close - 2 : 0);
			size_t star = cast.find("::*)");
			b.member = star != std::string::npos;
			if (star == std::string::npos)
				star = cast.find("*)");
			if (star != std::string::npos)
			{
				size_t open = cast.rfind('(', star);
				const size_t params = cast.find('(', star);
				if (open != std::string::npos && params != std::string::npos)
				{
					b.ret = Trim(cast.substr(0, open));
					b.params = cast.substr(params + 1, Match(cast, params) - params - 2);
					b.known = true;
					return b;
				}
			}
			// "(expr)": a name in parentheses
			expr = Trim(cast);
			while (!expr.empty() && expr[0] == '&')
				expr.erase(0, 1);
		}
		// a lambda: [](P) -> R { ... }
		if (!expr.empty() && expr[0] == '[')
		{
			const size_t capture = Match(expr, 0);
			const size_t open = expr.find('(', capture);
			const size_t body = expr.find('{', capture);
			if (open != std::string::npos && (body == std::string::npos || open < body))
			{
				const size_t close = Match(expr, open);
				b.params = expr.substr(open + 1, close - open - 2);
				const size_t arrow = expr.find("->", close);
				if (arrow != std::string::npos && (body == std::string::npos || arrow < body))
					b.ret = Trim(expr.substr(arrow + 2, (body == std::string::npos ? expr.size() : body) - arrow - 2));
			}
			else
				b.params.clear();
			if (b.ret.empty())
			{
				const std::string inside = body == std::string::npos ? std::string() : expr.substr(body);
				const size_t ret = inside.find("return");
				b.ret = ret != std::string::npos && SkipSpace(inside, ret + 6) < inside.size() && inside[SkipSpace(inside, ret + 6)] != ';' ? "?" : "void";
			}
			b.known = true;
			return b;
		}
		// a name: C::f, f, f<T>
		std::string name = expr;
		const size_t paren = name.find('(');
		if (paren != std::string::npos)
			return b; // a call making the function, e.g. a factory
		const size_t angle = name.find('<');
		if (angle != std::string::npos)
			name = name.substr(0, angle);
		name = Trim(name);
		std::string qualifier;
		const size_t colons = name.rfind("::");
		if (colons != std::string::npos)
		{
			qualifier = Types::Last(name.substr(0, colons));
			name = name.substr(colons + 2);
		}
		auto found = index.functions.find(name);
		if (found == index.functions.end())
			return b;
		const std::vector<Declaration> &list = found->second;
		const Declaration *best = nullptr;
		int bestScore = -1;
		for (const Declaration &d : list)
		{
			int score = 0;
			if (!qualifier.empty() && d.owner == qualifier)
				score += 8;
			else if (qualifier.empty() && d.owner.empty())
				score += 4;
			else if (!qualifier.empty() && d.owner != qualifier)
				score -= 4;
			if (qualifier.empty() && !ownerCpp.empty() && d.owner == ownerCpp)
				score += 3;
			if (d.file == fileIndex)
				score += 2;
			if (score > bestScore)
			{
				bestScore = score;
				best = &d;
			}
		}
		if (!best || bestScore < 0)
			return b;
		b.ret = best->ret;
		b.params = best->params;
		b.member = !qualifier.empty() || !best->owner.empty();
		b.known = true;
		return b;
	}

	Function MakeFunction(const std::string &name, const std::string &expr, const std::string &ownerCpp, bool method, int fileIndex,
		const Source &src, size_t pos)
	{
		Function f;
		f.name = name;
		f.file = src.file->path;
		f.line = src.Line(pos);
		f.note = src.Note(f.line);
		Bound b = Resolve(expr, ownerCpp, fileIndex);
		f.known = b.known;
		if (b.known)
		{
			f.returnsCpp = Collapse(b.ret);
			f.returns = b.ret == "?" ? "any" : types.Lua(f.returnsCpp);
			if (f.returnsCpp == "?")
				f.returnsCpp.clear();
			ParseParams(b.params, types, f.params);
			// luabind passes the object as the first argument of a free function bound to a class
			if (method && !b.member && !f.params.empty())
				f.params.erase(f.params.begin());
			// a raw function reads the Lua stack itself: its arguments are not known
			for (const Param &p : f.params)
				if (p.type == "lua_State")
				{
					f.params.clear();
					f.known = false;
					break;
				}
			NameParams(f.params);
		}
		return f;
	}

	// ---- the walk through the exports of one file
	void Walk(const Source &src, int fileIndex)
	{
		const std::string &code = src.code;
		struct Level
		{
			std::string head; // Lua name of the class, "#cpp" for a class known by its C++ type
			std::string space;
			bool hasSpace = false;
		};
		std::vector<Level> levels(1);
		levels[0].hasSpace = false;
		std::unordered_map<std::string, std::string> variables; // identifier -> class head
		std::string pendingSpace;
		bool hasPending = false;

		const auto classHead = [&](const std::string &head) -> Class * {
			if (head.empty())
				return nullptr;
			if (head[0] == '#')
			{
				// a class known by its C++ type: the Lua name comes when its class_<...>("name") is met, in any file
				return &ClassByName(head, head.substr(1));
			}
			auto found = byName.find(head);
			return found == byName.end() ? nullptr : &api.classes[found->second];
		};

		for (size_t i = 0; i < code.size();)
		{
			const char ch = code[i];
			if (ch == '"' || ch == '\'')
			{
				for (++i; i < code.size() && code[i] != ch && code[i] != '\n'; ++i)
					if (code[i] == '\\')
						++i;
				++i;
				continue;
			}
			if (ch == '(' || ch == '[' || ch == '{')
			{
				Level level;
				if (ch == '[' && hasPending)
				{
					level.space = pendingSpace;
					level.hasSpace = true;
				}
				else
				{
					level.space = levels.back().space;
					level.hasSpace = levels.back().hasSpace;
				}
				hasPending = false;
				levels.push_back(level);
				++i;
				continue;
			}
			if (ch == ')' || ch == ']' || ch == '}')
			{
				if (levels.size() > 1)
					levels.pop_back();
				++i;
				continue;
			}
			if (ch == ',' || ch == ';')
			{
				levels.back().head.clear();
				if (ch == ';')
					hasPending = false;
				++i;
				continue;
			}
			if (ch == '.' && i + 1 < code.size() && IsIdentStart(code[i + 1]))
			{
				size_t e = i + 1;
				while (e < code.size() && IsIdent(code[e]))
					++e;
				const std::string member = code.substr(i + 1, e - i - 1);
				size_t open = SkipSpace(code, e);
				if (member == "scope" && open < code.size() && code[open] == '[')
				{
					pendingSpace = "@" + levels.back().head;
					hasPending = true;
					i = open;
					continue;
				}
				const bool known = member == "def" || member == "property" || member == "def_readonly" || member == "def_readwrite" ||
								   member == "enum_";
				if (!known || open >= code.size() || code[open] != '(')
				{
					i = e;
					continue;
				}
				const size_t close = Match(code, open);
				const std::vector<std::string> args = SplitArgs(code.substr(open + 1, close - open - 2));
				std::string head = levels.back().head;
				if (head.empty() && args.size() >= 2)
				{
					// a chain without a known start: the class of the bound member
					const size_t colons = args[1].find("::");
					if (colons != std::string::npos)
					{
						std::string cpp = args[1].substr(0, colons);
						while (!cpp.empty() && (cpp[0] == '&' || cpp[0] == '(' || cpp[0] == ' '))
							cpp.erase(0, 1);
						cpp = Types::Last(Trim(cpp));
						if (!cpp.empty() && IsIdentStart(cpp[0]) && cpp.find(' ') == std::string::npos)
							head = "#" + cpp;
					}
					levels.back().head = head;
				}
				Class *cls = classHead(head);
				size_t next = close;
				if (cls)
					Member(*cls, member, args, src, fileIndex, i, code, close, next);
				i = next;
				continue;
			}
			if (IsIdentStart(ch) && (i == 0 || !IsIdent(code[i - 1])))
			{
				size_t e = i;
				while (e < code.size() && IsIdent(code[e]))
					++e;
				const std::string word = code.substr(i, e - i);
				const bool afterDot = i > 0 && code[i - 1] == '.';
				size_t next = SkipSpace(code, e);
				if (word == "class_" && next < code.size() && code[next] == '<')
				{
					const size_t templateEnd = Match(code, next);
					const std::vector<std::string> targs = SplitArgs(code.substr(next + 1, templateEnd - next - 2));
					const std::string cpp = targs.empty() ? std::string() : Types::Last(Types::Bare(targs[0]));
					size_t k = SkipSpace(code, templateEnd);
					std::string name;
					if (k < code.size() && code[k] == '(')
					{
						// class_<C>("name")
						const size_t close = Match(code, k);
						const std::vector<std::string> args = SplitArgs(code.substr(k + 1, close - k - 2));
						if (!args.empty() && StringLiteral(args[0], name))
						{
							Class &c = ClassByName(name, cpp);
							if (c.file.empty())
							{
								c.file = src.file->path;
								c.line = src.Line(i);
							}
							templateArgs[name] = targs;
							if (!cpp.empty() && !types.classes.count(cpp))
								types.classes[cpp] = name;
							levels.back().head = name;
							i = close;
							continue;
						}
					}
					else
					{
						// class_<C> instance("name"); class_<C>&& instance
						while (k < code.size() && (code[k] == '&' || std::isspace((unsigned char)code[k])))
							k = k + 1;
						size_t ve = k;
						while (ve < code.size() && IsIdent(code[ve]))
							++ve;
						const std::string variable = code.substr(k, ve - k);
						const size_t open = SkipSpace(code, ve);
						if (!variable.empty())
						{
							std::string head = "#" + cpp;
							if (open < code.size() && code[open] == '(')
							{
								const size_t close = Match(code, open);
								const std::vector<std::string> args = SplitArgs(code.substr(open + 1, close - open - 2));
								if (!args.empty() && StringLiteral(args[0], name))
								{
									Class &c = ClassByName(name, cpp);
									if (c.file.empty())
									{
										c.file = src.file->path;
										c.line = src.Line(i);
									}
									templateArgs[name] = targs;
									if (!cpp.empty() && !types.classes.count(cpp))
										types.classes[cpp] = name;
									head = name;
									variables[variable] = head;
									i = close;
									continue;
								}
								// a function returning class_<C>: its parameters are read further
								i = ve;
								continue;
							}
							if (!cpp.empty())
								variables[variable] = head;
							i = ve;
							continue;
						}
					}
					i = templateEnd;
					continue;
				}
				if (!afterDot && (word == "move" || word == "forward") && next < code.size() && code[next] == '(')
				{
					// std::move(instance).def(...)
					const size_t close = Match(code, next);
					const std::string inner = Trim(code.substr(next + 1, close - next - 2));
					auto variable = variables.find(inner);
					if (variable != variables.end())
					{
						levels.back().head = variable->second;
						i = close;
						continue;
					}
				}
				if (!afterDot && next < code.size() && code[next] == '.')
				{
					auto variable = variables.find(word);
					if (variable != variables.end())
					{
						levels.back().head = variable->second;
						i = e;
						continue;
					}
				}
				if (!afterDot && word == "module" && next < code.size() && code[next] == '(')
				{
					const size_t close = Match(code, next);
					const std::vector<std::string> args = SplitArgs(code.substr(next + 1, close - next - 2));
					std::string space;
					if (args.size() >= 2)
						StringLiteral(args[1], space);
					const size_t bracket = SkipSpace(code, close);
					if (bracket < code.size() && code[bracket] == '[')
					{
						pendingSpace = space;
						hasPending = true;
						i = bracket;
						continue;
					}
					i = close;
					continue;
				}
				if (!afterDot && word == "namespace_" && next < code.size() && code[next] == '(')
				{
					const size_t close = Match(code, next);
					std::string space;
					StringLiteral(code.substr(next + 1, close - next - 2), space);
					const std::string &outer = levels.back().space;
					pendingSpace = outer.empty() ? space : outer + "." + space;
					hasPending = true;
					i = SkipSpace(code, close);
					continue;
				}
				if (!afterDot && word == "function" && next < code.size() && code[next] == '(')
				{
					// function(L, "bit_and", bit_and): a global of the old engines (script_engine_script.cpp)
					const size_t close = Match(code, next);
					const std::vector<std::string> args = SplitArgs(code.substr(next + 1, close - next - 2));
					std::string name;
					if (args.size() >= 3 && StringLiteral(args[1], name) && !name.empty())
					{
						NamespaceByName(std::string()).functions.push_back(MakeFunction(name, args[2], std::string(), false, fileIndex, src, i));
						i = close;
						continue;
					}
				}
				if (!afterDot && word == "def" && levels.back().hasSpace && next < code.size() && code[next] == '(')
				{
					const size_t close = Match(code, next);
					const std::vector<std::string> args = SplitArgs(code.substr(next + 1, close - next - 2));
					std::string name;
					if (args.size() >= 2 && StringLiteral(args[0], name))
					{
						const std::string &space = levels.back().space;
						if (!space.empty() && space[0] == '@')
						{
							// .scope[def(...)]: a function of the class
							if (Class *cls = classHead(space.substr(1)))
							{
								Function f = MakeFunction(name, args[1], cls->cpp, false, fileIndex, src, i);
								f.isStatic = true;
								cls->methods.push_back(f);
							}
						}
						else
							NamespaceByName(space).functions.push_back(MakeFunction(name, args[1], std::string(), false, fileIndex, src, i));
					}
					i = close;
					continue;
				}
				i = e;
				continue;
			}
			++i;
		}
	}

	void Member(Class &cls, const std::string &member, const std::vector<std::string> &args, const Source &src, int fileIndex, size_t pos,
		const std::string &code, size_t close, size_t &next)
	{
		next = close;
		if (member == "def")
		{
			if (args.empty())
				return;
			std::string name;
			if (StringLiteral(args[0], name))
			{
				if (args.size() >= 2)
					cls.methods.push_back(MakeFunction(name, args[1], cls.cpp, true, fileIndex, src, pos));
				return;
			}
			const std::string a = Collapse(args[0]);
			if (StartsWith(a, "constructor") || StartsWith(a, "luabind::constructor"))
			{
				Function f;
				f.name = cls.name;
				f.constructor = true;
				f.file = src.file->path;
				f.line = src.Line(pos);
				const size_t open = a.find('<');
				if (open != std::string::npos)
					ParseParams(a.substr(open + 1, Match(a, open) - open - 2), types, f.params);
				NameParams(f.params);
				f.returns = cls.name;
				cls.constructors.push_back(f);
			}
			return;
		}
		if (member == "property" || member == "def_readonly" || member == "def_readwrite")
		{
			Property p;
			if (args.size() < 2 || !StringLiteral(args[0], p.name))
				return;
			p.file = src.file->path;
			p.line = src.Line(pos);
			if (member == "property")
			{
				p.readonly = args.size() < 3;
				Bound b = Resolve(args[1], cls.cpp, fileIndex);
				if (b.known)
					p.cpp = Collapse(b.ret);
			}
			else
			{
				p.readonly = member == "def_readonly";
				std::string m = Collapse(args[1]);
				while (!m.empty() && (m[0] == '&' || m[0] == ' '))
					m.erase(0, 1);
				const size_t colons = m.rfind("::");
				if (colons != std::string::npos)
				{
					const std::string key = Types::Last(m.substr(0, colons)) + "::" + m.substr(colons + 2);
					auto found = index.members.find(key);
					if (found != index.members.end())
						p.cpp = found->second;
				}
			}
			p.type = types.Lua(p.cpp);
			cls.properties.push_back(p);
			return;
		}
		if (member == "enum_")
		{
			std::string group;
			if (!args.empty())
				StringLiteral(args[0], group);
			const size_t open = SkipSpace(code, close);
			if (open >= code.size() || code[open] != '[')
				return;
			const size_t end = Match(code, open);
			// value("name", expr) inside
			for (size_t k = open; k < end;)
			{
				const size_t at = code.find("value", k);
				if (at == std::string::npos || at >= end)
					break;
				k = at + 5;
				if (at > 0 && IsIdent(code[at - 1]) && !(at >= 2 && code[at - 1] == ':' && code[at - 2] == ':'))
					continue;
				const size_t paren = SkipSpace(code, at + 5);
				if (paren >= end || code[paren] != '(')
					continue;
				const size_t vclose = Match(code, paren);
				const std::vector<std::string> v = SplitArgs(code.substr(paren + 1, vclose - paren - 2));
				Constant c;
				c.group = group;
				if (v.size() >= 2 && StringLiteral(v[0], c.name))
				{
					c.value = Collapse(v[1]);
					// int(Enum::eValue) -> Enum::eValue
					if (StartsWith(c.value, "int(") || StartsWith(c.value, "u32(") || StartsWith(c.value, "u16("))
						c.value = Trim(c.value.substr(c.value.find('(') + 1, c.value.size() - c.value.find('(') - 2));
					cls.constants.push_back(c);
				}
				k = vclose;
			}
			next = end;
		}
	}

	void Run()
	{
		sources.resize(files.size());
		for (size_t i = 0; i < files.size(); ++i)
		{
			Prepare(files[i], sources[i]);
			IndexFile(sources[i], int(i), index);
		}
		// Lua names of the C++ classes first: a parameter of any file can be a class of another one
		for (size_t i = 0; i < sources.size(); ++i)
		{
			const std::string &code = sources[i].code;
			for (size_t at = code.find("class_"); at != std::string::npos; at = code.find("class_", at + 6))
			{
				if (at > 0 && IsIdent(code[at - 1]))
					continue;
				const size_t open = SkipSpace(code, at + 6);
				if (open >= code.size() || code[open] != '<')
					continue;
				const size_t close = Match(code, open);
				const std::vector<std::string> targs = SplitArgs(code.substr(open + 1, close - open - 2));
				size_t k = SkipSpace(code, close);
				while (k < code.size() && IsIdent(code[k]))
					++k; // class_<C> instance("name")
				k = SkipSpace(code, k);
				if (targs.empty() || k >= code.size() || code[k] != '(')
					continue;
				const size_t argsEnd = Match(code, k);
				const std::vector<std::string> args = SplitArgs(code.substr(k + 1, argsEnd - k - 2));
				std::string name;
				if (!args.empty() && StringLiteral(args[0], name))
				{
					const std::string cpp = Types::Last(Types::Bare(targs[0]));
					if (!cpp.empty() && !types.classes.count(cpp))
						types.classes[cpp] = name;
				}
			}
		}
		for (size_t i = 0; i < sources.size(); ++i)
			Walk(sources[i], int(i));
		Finish();
	}

	void Finish()
	{
		// classes known by their C++ type join the class with the same type and a Lua name
		std::vector<Class> merged;
		std::map<std::string, size_t> byCpp, final;
		for (Class &c : api.classes)
			if (c.name[0] != '#')
			{
				final[c.name] = merged.size();
				if (!byCpp.count(c.cpp))
					byCpp[c.cpp] = merged.size();
				merged.push_back(std::move(c));
			}
		for (Class &c : api.classes)
		{
			if (c.name.empty() || c.name[0] != '#')
				continue;
			auto target = byCpp.find(c.cpp);
			if (target == byCpp.end())
				continue; // never exported under a name
			Class &t = merged[target->second];
			t.methods.insert(t.methods.end(), c.methods.begin(), c.methods.end());
			t.properties.insert(t.properties.end(), c.properties.begin(), c.properties.end());
			t.constants.insert(t.constants.end(), c.constants.begin(), c.constants.end());
			t.constructors.insert(t.constructors.end(), c.constructors.begin(), c.constructors.end());
		}
		// bases: other arguments of class_<> which are exported classes
		for (Class &c : merged)
		{
			auto targs = templateArgs.find(c.name);
			if (targs == templateArgs.end())
				continue;
			for (size_t k = 1; k < targs->second.size(); ++k)
			{
				const std::string cpp = Types::Last(Types::Bare(targs->second[k]));
				auto base = types.classes.find(cpp);
				if (base != types.classes.end() && base->second != c.name &&
					std::find(c.bases.begin(), c.bases.end(), base->second) == c.bases.end())
					c.bases.push_back(base->second);
			}
		}
		api.classes.swap(merged);
		const auto byNameLess = [](const Function &a, const Function &b) { return a.name < b.name; };
		for (Class &c : api.classes)
		{
			std::stable_sort(c.methods.begin(), c.methods.end(), byNameLess);
			std::stable_sort(c.properties.begin(), c.properties.end(), [](const Property &a, const Property &b) { return a.name < b.name; });
			// a property can be exported twice (by several engines' files): keep the first
			c.properties.erase(std::unique(c.properties.begin(), c.properties.end(),
								   [](const Property &a, const Property &b) { return a.name == b.name; }),
				c.properties.end());
		}
		std::sort(api.classes.begin(), api.classes.end(), [](const Class &a, const Class &b) { return a.name < b.name; });
		for (Namespace &n : api.namespaces)
			std::stable_sort(n.functions.begin(), n.functions.end(), byNameLess);
		std::sort(api.namespaces.begin(), api.namespaces.end(), [](const Namespace &a, const Namespace &b) { return a.name < b.name; });
		api.files = int(files.size());
	}
};
} // namespace

std::vector<std::string> WantedHeaders(const std::vector<SourceFile> &files)
{
	// &CActor::is_walking: Actor.h, CActor.h
	std::set<std::string> names;
	for (const SourceFile &f : files)
	{
		const std::string &t = f.text;
		for (size_t at = t.find("::"); at != std::string::npos; at = t.find("::", at + 2))
		{
			size_t s = at;
			while (s > 0 && IsIdent(t[s - 1]))
				--s;
			if (s == at || s == 0)
				continue;
			size_t b = s;
			while (b > 0 && t[b - 1] == ' ')
				--b;
			if (b == 0 || (t[b - 1] != '&' && t[b - 1] != '*'))
				continue;
			std::string cls = t.substr(s, at - s);
			std::string lower;
			for (char c : cls)
				lower += char(std::tolower((unsigned char)c));
			names.insert(lower + ".h");
			if (cls.size() > 2 && cls[0] == 'C' && std::isupper((unsigned char)cls[1]))
				names.insert(lower.substr(1) + ".h");
		}
	}
	return std::vector<std::string>(names.begin(), names.end());
}

void Parse(const std::vector<SourceFile> &files, Api &out)
{
	out.classes.clear();
	out.namespaces.clear();
	Parser parser(files, out);
	parser.Run();
}

// ================================================================ text

std::string Signature(const Function &f, bool withReturn)
{
	std::string s = f.name + "(";
	if (!f.known)
		s += "...";
	for (size_t i = 0; i < f.params.size(); ++i)
	{
		if (i)
			s += ", ";
		s += f.params[i].name;
		if (!f.params[i].type.empty())
			s += ": " + f.params[i].type;
	}
	s += ")";
	if (withReturn && f.known && !f.returns.empty() && f.returns != "nil" && !f.constructor)
		s += " -> " + f.returns;
	return s;
}

std::string CallSnippet(const Function &f, const std::string &owner, bool method)
{
	std::string s;
	if (f.constructor)
		s = f.name + "(";
	else if (method)
		s = (owner.empty() ? std::string("obj") : owner) + ":" + f.name + "(";
	else
		s = (owner.empty() ? std::string() : owner + ".") + f.name + "(";
	for (size_t i = 0; i < f.params.size(); ++i)
		s += (i ? ", " : "") + f.params[i].name;
	return s + ")";
}

// ================================================================ cache

namespace
{
std::string Field(const std::string &s)
{
	std::string out = s;
	for (char &c : out)
		if (c == '\t' || c == '\n' || c == '\r')
			c = ' ';
	return out;
}

std::vector<std::string> Fields(const std::string &line)
{
	std::vector<std::string> out;
	size_t start = 0;
	for (size_t i = 0; i <= line.size(); ++i)
		if (i == line.size() || line[i] == '\t')
		{
			out.push_back(line.substr(start, i - start));
			start = i + 1;
		}
	return out;
}

void WriteFunction(std::ostream &o, char tag, const Function &f)
{
	o << tag << '\t' << Field(f.name) << '\t' << Field(f.returns) << '\t' << Field(f.returnsCpp) << '\t' << Field(f.file) << '\t' << f.line << '\t'
	  << (f.known ? 1 : 0) << '\t' << Field(f.note) << '\t';
	for (size_t i = 0; i < f.params.size(); ++i)
		o << (i ? "\x1f" : "") << Field(f.params[i].name) << '\x1e' << Field(f.params[i].type) << '\x1e' << Field(f.params[i].cpp);
	o << '\n';
}

bool ReadFunction(const std::vector<std::string> &v, Function &f)
{
	if (v.size() < 9)
		return false;
	f.name = v[1];
	f.returns = v[2];
	f.returnsCpp = v[3];
	f.file = v[4];
	f.line = std::atoi(v[5].c_str());
	f.known = v[6] == "1";
	f.note = v[7];
	const std::string &params = v[8];
	size_t start = 0;
	while (start < params.size())
	{
		size_t end = params.find('\x1f', start);
		if (end == std::string::npos)
			end = params.size();
		const std::string p = params.substr(start, end - start);
		Param param;
		const size_t a = p.find('\x1e'), b = a == std::string::npos ? a : p.find('\x1e', a + 1);
		param.name = p.substr(0, a);
		if (a != std::string::npos)
			param.type = p.substr(a + 1, b == std::string::npos ? std::string::npos : b - a - 1);
		if (b != std::string::npos)
			param.cpp = p.substr(b + 1);
		f.params.push_back(param);
		start = end + 1;
	}
	return true;
}
} // namespace

bool Save(const Api &api, const std::wstring &path)
{
	std::ofstream o(path.c_str(), std::ios::binary);
	if (!o)
		return false;
	o << "XRAYAPI\t2\n";
	o << "engine\t" << Field(api.engine) << "\nrepo\t" << Field(api.repo) << "\nref\t" << Field(api.ref) << "\nfetched\t" << Field(api.fetched)
	  << "\nfiles\t" << api.files << "\n";
	for (const Namespace &n : api.namespaces)
	{
		o << "N\t" << Field(n.name) << '\n';
		for (const Function &f : n.functions)
			WriteFunction(o, 'F', f);
	}
	for (const Class &c : api.classes)
	{
		o << "C\t" << Field(c.name) << '\t' << Field(c.cpp) << '\t';
		for (size_t i = 0; i < c.bases.size(); ++i)
			o << (i ? "," : "") << Field(c.bases[i]);
		o << '\t' << Field(c.file) << '\t' << c.line << '\n';
		for (const Function &f : c.constructors)
			WriteFunction(o, 'K', f);
		for (const Function &f : c.methods)
			WriteFunction(o, f.isStatic ? 'S' : 'M', f);
		for (const Property &p : c.properties)
			o << "P\t" << Field(p.name) << '\t' << Field(p.type) << '\t' << Field(p.cpp) << '\t' << (p.readonly ? 1 : 0) << '\t' << Field(p.file) << '\t'
			  << p.line << '\n';
		for (const Constant &k : c.constants)
			o << "E\t" << Field(k.group) << '\t' << Field(k.name) << '\t' << Field(k.value) << '\n';
	}
	return bool(o);
}

bool Load(Api &api, const std::wstring &path)
{
	std::ifstream in(path.c_str(), std::ios::binary);
	if (!in)
		return false;
	std::string line;
	if (!std::getline(in, line) || line != "XRAYAPI\t2")
		return false;
	api = Api();
	Namespace *space = nullptr;
	Class *cls = nullptr;
	while (std::getline(in, line))
	{
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		const std::vector<std::string> v = Fields(line);
		if (v.empty())
			continue;
		const std::string &tag = v[0];
		if (tag == "engine" && v.size() > 1)
			api.engine = v[1];
		else if (tag == "repo" && v.size() > 1)
			api.repo = v[1];
		else if (tag == "ref" && v.size() > 1)
			api.ref = v[1];
		else if (tag == "fetched" && v.size() > 1)
			api.fetched = v[1];
		else if (tag == "files" && v.size() > 1)
			api.files = std::atoi(v[1].c_str());
		else if (tag == "N" && v.size() > 1)
		{
			api.namespaces.push_back(Namespace());
			api.namespaces.back().name = v[1];
			space = &api.namespaces.back();
			cls = nullptr;
		}
		else if (tag == "C" && v.size() > 5)
		{
			api.classes.push_back(Class());
			cls = &api.classes.back();
			cls->name = v[1];
			cls->cpp = v[2];
			size_t start = 0;
			while (start < v[3].size())
			{
				size_t end = v[3].find(',', start);
				if (end == std::string::npos)
					end = v[3].size();
				cls->bases.push_back(v[3].substr(start, end - start));
				start = end + 1;
			}
			cls->file = v[4];
			cls->line = std::atoi(v[5].c_str());
			space = nullptr;
		}
		else if (tag == "F" && space)
		{
			Function f;
			if (ReadFunction(v, f))
				space->functions.push_back(f);
		}
		else if ((tag == "M" || tag == "S" || tag == "K") && cls)
		{
			Function f;
			if (!ReadFunction(v, f))
				continue;
			f.isStatic = tag == "S";
			f.constructor = tag == "K";
			(f.constructor ? cls->constructors : cls->methods).push_back(f);
		}
		else if (tag == "P" && cls && v.size() > 6)
		{
			Property p;
			p.name = v[1];
			p.type = v[2];
			p.cpp = v[3];
			p.readonly = v[4] == "1";
			p.file = v[5];
			p.line = std::atoi(v[6].c_str());
			cls->properties.push_back(p);
		}
		else if (tag == "E" && cls && v.size() > 3)
			cls->constants.push_back({v[1], v[2], v[3]});
	}
	return true;
}
} // namespace ScriptApi
