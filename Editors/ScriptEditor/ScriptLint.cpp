#include "ScriptLint.h"
#include <algorithm>
#include <cctype>
#include <cstring>

namespace ScriptLint
{
namespace
{
enum EToken
{
	tName,
	tKeyword,
	tPunct,
	tString,
	tNumber
};

struct Token
{
	EToken type;
	std::string text;
	int line, col;
};

bool IsKeyword(const std::string &w)
{
	static const char *const words[] = {"and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto", "if", "in",
		"local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while"};
	for (const char *k : words)
		if (w == k)
			return true;
	return false;
}

bool NameStart(unsigned char c) { return std::isalpha(c) || c == '_'; }
bool NameChar(unsigned char c) { return std::isalnum(c) || c == '_'; }

// "[" "="* "[" at i: the level, -1 when it is not a long bracket
int LongOpen(const std::string &s, size_t i)
{
	if (i >= s.size() || s[i] != '[')
		return -1;
	size_t k = i + 1;
	int level = 0;
	while (k < s.size() && s[k] == '=')
		++k, ++level;
	return k < s.size() && s[k] == '[' ? level : -1;
}

// Where "]" "="*level "]" ends, npos when not on this line
size_t LongClose(const std::string &s, size_t from, int level)
{
	for (size_t k = from; k < s.size(); ++k)
		if (s[k] == ']')
		{
			size_t e = k + 1;
			int n = 0;
			while (e < s.size() && s[e] == '=')
				++e, ++n;
			if (n == level && e < s.size() && s[e] == ']')
				return e + 1;
		}
	return std::string::npos;
}

std::vector<Token> Tokenize(const std::vector<std::string> &lines)
{
	std::vector<Token> out;
	int longLevel = -1; // inside a long comment or string
	for (int l = 0; l < int(lines.size()); ++l)
	{
		const std::string &s = lines[l];
		size_t i = 0;
		if (longLevel >= 0)
		{
			const size_t end = LongClose(s, 0, longLevel);
			if (end == std::string::npos)
				continue;
			longLevel = -1;
			i = end;
		}
		while (i < s.size())
		{
			const unsigned char c = s[i];
			if (std::isspace(c))
			{
				++i;
				continue;
			}
			if (c == '-' && i + 1 < s.size() && s[i + 1] == '-')
			{
				const int level = LongOpen(s, i + 2);
				if (level >= 0)
				{
					const size_t end = LongClose(s, i + 4 + level, level);
					if (end == std::string::npos)
					{
						longLevel = level;
						break;
					}
					i = end;
					continue;
				}
				break; // the rest of the line
			}
			const int level = LongOpen(s, i);
			if (level >= 0)
			{
				const size_t end = LongClose(s, i + 2 + level, level);
				out.push_back(Token{tString, std::string(), l, int(i)});
				if (end == std::string::npos)
				{
					longLevel = level;
					break;
				}
				i = end;
				continue;
			}
			if (c == '"' || c == '\'')
			{
				size_t k = i + 1;
				while (k < s.size() && s[k] != char(c))
					k += s[k] == '\\' ? 2 : 1;
				out.push_back(Token{tString, s.substr(i + 1, std::min(k, s.size()) - i - 1), l, int(i)});
				i = std::min(k + 1, s.size());
				continue;
			}
			if (std::isdigit(c) || (c == '.' && i + 1 < s.size() && std::isdigit((unsigned char)s[i + 1])))
			{
				size_t k = i;
				while (k < s.size() && (std::isalnum((unsigned char)s[k]) || s[k] == '.' ||
										   ((s[k] == '-' || s[k] == '+') && (s[k - 1] == 'e' || s[k - 1] == 'E'))))
					++k;
				out.push_back(Token{tNumber, s.substr(i, k - i), l, int(i)});
				i = k;
				continue;
			}
			if (NameStart(c))
			{
				size_t k = i;
				while (k < s.size() && NameChar(s[k]))
					++k;
				const std::string word = s.substr(i, k - i);
				out.push_back(Token{IsKeyword(word) ? tKeyword : tName, word, l, int(i)});
				i = k;
				continue;
			}
			// punctuation: the long ones first
			static const char *const longs[] = {"...", "..", "==", "~=", "<=", ">=", "::"};
			std::string p(1, char(c));
			for (const char *t : longs)
				if (s.compare(i, std::strlen(t), t) == 0)
				{
					p = t;
					break;
				}
			out.push_back(Token{tPunct, p, l, int(i)});
			i += p.size();
		}
	}
	return out;
}

bool Is(const std::vector<Token> &t, int i, EToken type, const char *text = nullptr)
{
	return i >= 0 && i < int(t.size()) && t[i].type == type && (!text || t[i].text == text);
}

int Distance(const std::string &a, const std::string &b)
{
	const size_t n = a.size(), m = b.size();
	if (n > m + 3 || m > n + 3)
		return 99;
	std::vector<int> prev(m + 1), cur(m + 1);
	for (size_t j = 0; j <= m; ++j)
		prev[j] = int(j);
	for (size_t i = 1; i <= n; ++i)
	{
		cur[0] = int(i);
		for (size_t j = 1; j <= m; ++j)
		{
			const int cost = std::tolower((unsigned char)a[i - 1]) == std::tolower((unsigned char)b[j - 1]) ? 0 : 1;
			cur[j] = std::min(std::min(prev[j] + 1, cur[j - 1] + 1), prev[j - 1] + cost);
			// two letters swapped is one mistake
			if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1])
				cur[j] = std::min(cur[j], prev[j - 1]);
		}
		std::swap(prev, cur);
	}
	return prev[m];
}
} // namespace

std::string Closest(const std::string &word, const std::vector<std::string> &names, bool strict)
{
	// short names need a closer match: "pos" is not a typo of "fov"
	const int allowed = strict ? (word.size() <= 7 ? 1 : 2) : word.size() <= 4 ? 1 : word.size() <= 9 ? 2 : 3;
	std::string best;
	int bestDistance = allowed + 1;
	for (const std::string &n : names)
	{
		if (n == word)
			continue;
		const int d = Distance(word, n);
		if (d < bestDistance)
		{
			bestDistance = d;
			best = n;
		}
	}
	return best;
}

std::vector<Issue> Check(const std::vector<std::string> &lines, const Context &context)
{
	const std::vector<Token> t = Tokenize(lines);
	const int count = int(t.size());

	// what this script declares itself
	std::set<std::string> declared, fields; // fields: "owner.name" assigned or defined here
	for (int i = 0; i < count; ++i)
	{
		if (Is(t, i, tKeyword, "local"))
		{
			int k = i + 1;
			if (Is(t, k, tKeyword, "function"))
			{
				if (Is(t, k + 1, tName))
					declared.insert(t[k + 1].text);
				continue;
			}
			while (Is(t, k, tName))
			{
				declared.insert(t[k].text);
				// local name <const>
				if (Is(t, k + 1, tPunct, "<"))
					k += 3;
				if (!Is(t, k + 1, tPunct, ","))
					break;
				k += 2;
			}
		}
		else if (Is(t, i, tKeyword, "function"))
		{
			// function a.b:c(params)
			int k = i + 1;
			std::string path;
			while (Is(t, k, tName))
			{
				if (path.empty())
					declared.insert(t[k].text);
				else
					fields.insert(path + "." + t[k].text);
				path = path.empty() ? t[k].text : t[k].text;
				if (Is(t, k + 1, tPunct, ".") || Is(t, k + 1, tPunct, ":"))
					k += 2;
				else
					break;
			}
			// the parameters
			while (k < count && !Is(t, k, tPunct, "("))
				++k;
			for (++k; k < count && !Is(t, k, tPunct, ")"); ++k)
				if (t[k].type == tName)
					declared.insert(t[k].text);
		}
		else if (Is(t, i, tKeyword, "for"))
		{
			for (int k = i + 1; k < count && !Is(t, k, tKeyword, "in") && !Is(t, k, tPunct, "=") && !Is(t, k, tKeyword, "do"); ++k)
				if (t[k].type == tName)
					declared.insert(t[k].text);
		}
		else if (Is(t, i, tName, "class") && Is(t, i + 1, tString))
			declared.insert(t[i + 1].text); // class "name" (base) makes a global
		else if (t[i].type == tName && Is(t, i + 1, tPunct, "="))
		{
			// name = ... and owner.name = ...
			if (Is(t, i - 1, tPunct, ".") && Is(t, i - 2, tName))
				fields.insert(t[i - 2].text + "." + t[i].text);
			else if (!Is(t, i - 1, tPunct, ".") && !Is(t, i - 1, tPunct, ":"))
				declared.insert(t[i].text);
		}
		else if (t[i].type == tName && Is(t, i + 1, tPunct, ","))
		{
			// a, b = ...: the names before "=" at the start of a statement
			int k = i;
			while (Is(t, k, tName) && Is(t, k + 1, tPunct, ","))
				k += 2;
			if (Is(t, k, tName) && Is(t, k + 1, tPunct, "=") && !Is(t, i - 1, tPunct, ".") && !Is(t, i - 1, tPunct, "(") &&
				!Is(t, i - 1, tPunct, ","))
				for (int j = i; j <= k; j += 2)
					declared.insert(t[j].text);
		}
	}

	std::vector<std::string> globals, methods, owners;
	bool globalsRead = false, methodsRead = false, ownersRead = false;
	std::vector<Issue> issues;
	const auto report = [&](const Token &token, const std::string &message) {
		if (issues.size() >= 300)
			return;
		Issue issue;
		issue.line = token.line;
		issue.col = token.col;
		issue.length = int(token.text.size());
		issue.message = message;
		issues.push_back(issue);
	};

	for (int i = 0; i < count; ++i)
	{
		if (t[i].type != tName)
			continue;
		// a call: name(...), name "string", name {table}
		const bool call = Is(t, i + 1, tPunct, "(") || Is(t, i + 1, tString) || Is(t, i + 1, tPunct, "{");
		if (!call)
			continue;
		const std::string &name = t[i].text;
		// the definition itself
		if (Is(t, i - 1, tKeyword, "function"))
			continue;
		if (Is(t, i - 1, tPunct, ":"))
		{
			// a definition: function class:name(
			int k = i - 2;
			while (Is(t, k, tName) && (Is(t, k - 1, tPunct, ".") || Is(t, k - 1, tPunct, ":")))
				k -= 2;
			if (Is(t, k - 1, tKeyword, "function") || !context.checkMethods || context.Method(name) || declared.count(name))
				continue;
			if (!methodsRead)
				context.Methods(methods), methodsRead = true;
			const std::string close = Closest(name, methods, true);
			// objects of scripts that are not in the folder have methods nobody knows: only typos are told
			if (!close.empty())
				report(t[i], "Unknown method ':" + name + "', did you mean ':" + close + "'?");
			continue;
		}
		if (Is(t, i - 1, tPunct, "."))
		{
			// owner.name(: only a simple owner, not a.b.c or f().x
			if (!Is(t, i - 2, tName) || Is(t, i - 3, tPunct, ".") || Is(t, i - 3, tPunct, ":") || !context.checkFields)
				continue;
			const Token &ownerToken = t[i - 2];
			const std::string &owner = ownerToken.text;
			if (fields.count(owner + "." + name))
				continue;
			// a local table: its fields are its own
			if (declared.count(owner))
				continue;
			std::string where;
			std::vector<std::string> names;
			switch (context.Field(owner, name, where, names))
			{
			case Context::kMissing:
			{
				const std::string close = Closest(name, names);
				report(t[i], "'" + name + "' is not in " + where + (close.empty() ? std::string() : ", did you mean '" + close + "'?"));
				break;
			}
			case Context::kUnknownOwner:
			{
				if (!ownersRead)
					context.Owners(owners), ownersRead = true;
				const std::string close = Closest(owner, owners);
				if (!close.empty())
					report(ownerToken, "Unknown script or table '" + owner + "', did you mean '" + close + "'?");
				break;
			}
			default:
				break;
			}
			continue;
		}
		// a global
		if (!context.checkGlobals || declared.count(name) || context.Global(name))
			continue;
		if (!globalsRead)
		{
			context.Globals(globals);
			globals.insert(globals.end(), declared.begin(), declared.end());
			globalsRead = true;
		}
		const std::string close = Closest(name, globals);
		if (!close.empty())
			report(t[i], "Unknown function '" + name + "', did you mean '" + close + "'?");
		else if (context.reportUnknownGlobals)
			report(t[i], "Unknown function '" + name + "': it is not in this script, _g.script or the API of the engine");
	}
	return issues;
}
} // namespace ScriptLint
