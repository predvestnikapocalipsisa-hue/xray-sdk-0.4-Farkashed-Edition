#include "ConfigApi.h"
#include "ScriptProject.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <cstdlib>
#include <sstream>

namespace ConfigApi
{
namespace
{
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

std::string Lower(std::string s)
{
	for (char &c : s)
		c = char(std::tolower((unsigned char)c));
	return s;
}

bool StartsWith(const std::string &s, const char *prefix) { return s.compare(0, std::strlen(prefix), prefix) == 0; }

// ================================================================ the text of a source without comments and the branches of #else

struct Clean
{
	std::string text;					   // the same lines, comments and preprocessor lines are spaces
	std::vector<std::string> defines;	   // "#define NAME value" lines
	std::vector<size_t> lineStarts;
	int LineOf(size_t pos) const { return int(std::upper_bound(lineStarts.begin(), lineStarts.end(), pos) - lineStarts.begin()) - 1; }
};

Clean CleanSource(const std::string &src)
{
	Clean out;
	// 1. comments become spaces, strings stay
	std::string t = src;
	for (size_t i = 0; i < t.size(); ++i)
	{
		const char c = t[i];
		if (c == '"' || c == '\'')
		{
			size_t k = i + 1;
			while (k < t.size() && t[k] != c && t[k] != '\n')
				k += t[k] == '\\' ? 2 : 1;
			i = std::min(k, t.size() - 1);
			continue;
		}
		if (c == '/' && i + 1 < t.size() && t[i + 1] == '/')
		{
			while (i < t.size() && t[i] != '\n')
				t[i++] = ' ';
			continue;
		}
		if (c == '/' && i + 1 < t.size() && t[i + 1] == '*')
		{
			t[i] = t[i + 1] = ' ';
			i += 2;
			while (i < t.size() && !(t[i] == '*' && i + 1 < t.size() && t[i + 1] == '/'))
			{
				if (t[i] != '\n')
					t[i] = ' ';
				++i;
			}
			if (i < t.size())
				t[i] = ' ';
			if (i + 1 < t.size())
				t[i + 1] = ' ';
			++i;
		}
	}
	// 2. the preprocessor: only the first branch of every #if is kept
	int skipFrom = -1; // the depth of the #if whose other branches are skipped
	int depth = 0;
	size_t start = 0;
	while (start < t.size())
	{
		size_t end = t.find('\n', start);
		if (end == std::string::npos)
			end = t.size();
		size_t first = start;
		while (first < end && (t[first] == ' ' || t[first] == '\t'))
			++first;
		if (first < end && t[first] == '#')
		{
			// the directive with the lines it continues to
			std::string directive;
			size_t lineStart = first + 1, lineEnd = end;
			for (;;)
			{
				std::string part = t.substr(lineStart, lineEnd - lineStart);
				while (!part.empty() && (part.back() == '\r' || part.back() == ' '))
					part.pop_back();
				const bool more = !part.empty() && part.back() == '\\' && lineEnd < t.size();
				if (more)
					part.pop_back();
				directive += part + " ";
				for (size_t k = lineStart; k < lineEnd; ++k)
					t[k] = ' ';
				if (!more)
					break;
				lineStart = lineEnd + 1;
				lineEnd = t.find('\n', lineStart);
				if (lineEnd == std::string::npos)
					lineEnd = t.size();
			}
			t[first] = ' ';
			directive = Trim(directive);
			size_t w = 0;
			while (w < directive.size() && IsIdent(directive[w]))
				++w;
			const std::string word = directive.substr(0, w);
			if (word == "if" || word == "ifdef" || word == "ifndef")
				++depth;
			else if (word == "else" || word == "elif")
			{
				if (skipFrom < 0)
					skipFrom = depth;
			}
			else if (word == "endif")
			{
				if (skipFrom == depth)
					skipFrom = -1;
				--depth;
			}
			else if (word == "define" && skipFrom < 0)
				out.defines.push_back(Trim(directive.substr(6)));
			start = lineEnd + 1;
			continue;
		}
		if (skipFrom >= 0)
			for (size_t k = start; k < end; ++k)
				if (t[k] != '\r')
					t[k] = ' ';
		start = end + 1;
	}
	out.text = t;
	out.lineStarts.push_back(0);
	for (size_t i = 0; i < t.size(); ++i)
		if (t[i] == '\n')
			out.lineStarts.push_back(i + 1);
	return out;
}

// The arguments of a call: open is the position of "("; end gets the position after ")"
std::vector<std::string> Arguments(const std::string &t, size_t open, size_t *end = nullptr)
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
		if (c == '(' || c == '[' || c == '{')
		{
			if (depth++ == 0)
				continue;
		}
		else if (c == ')' || c == ']' || c == '}')
		{
			if (--depth == 0)
			{
				args.push_back(Trim(current));
				++i;
				break;
			}
		}
		else if (c == ',' && depth == 1)
		{
			args.push_back(Trim(current));
			current.clear();
			continue;
		}
		if (depth >= 1)
			current += c;
	}
	if (end)
		*end = i;
	if (args.size() == 1 && args[0].empty())
		args.clear();
	return args;
}

// "abc" -> abc; false when it is not one literal
bool Literal(const std::string &arg, std::string &value)
{
	const std::string a = Trim(arg);
	if (a.size() < 2 || a.front() != '"' || a.back() != '"')
		return false;
	value = a.substr(1, a.size() - 2);
	return value.find('"') == std::string::npos;
}

std::string TypeOfMethod(const std::string &m)
{
	if (m == "r_float" || m == "r_double")
		return "float";
	if (m == "r_bool" || m == "r_BOOL")
		return "bool";
	if (m == "r_u8" || m == "r_u16" || m == "r_u32" || m == "r_u64" || m == "r_s8" || m == "r_s16" || m == "r_s32" || m == "r_s64" || m == "r_int")
		return "int";
	if (m == "r_string" || m == "r_string_wb" || m == "r_stringZ" || m == "r_line" || m == "r_list")
		return "string";
	if (m == "r_fvector3" || m == "r_vector3")
		return "vector3";
	if (m == "r_fvector2" || m == "r_ivector2")
		return "vector2";
	if (m == "r_fvector4" || m == "r_ivector4")
		return "vector4";
	if (m == "r_ivector3")
		return "vector3";
	if (m == "r_fcolor" || m == "r_color")
		return "color";
	if (m == "r_clsid")
		return "clsid";
	if (m == "r_token")
		return "token";
	if (m == "line_exist")
		return "exists";
	return std::string();
}

std::string TypeOfTemplate(std::string t)
{
	t = Trim(t);
	if (t == "float" || t == "double")
		return "float";
	if (t == "bool" || t == "BOOL")
		return "bool";
	if (t == "u8" || t == "u16" || t == "u32" || t == "u64" || t == "s8" || t == "s16" || t == "s32" || t == "s64" || t == "int" || t == "unsigned")
		return "int";
	if (t == "LPCSTR" || t == "pcstr" || t == "shared_str" || t == "const char*" || t == "xr_string")
		return "string";
	if (t == "Fvector" || t == "Fvector3")
		return "vector3";
	if (t == "Fvector2" || t == "Ivector2")
		return "vector2";
	if (t == "Fcolor")
		return "color";
	return "string";
}

// The C++ class a name means: the macros of the templates (CStateAbstract -> CState) and the template arguments are cut
std::string BareClass(std::string name, const std::unordered_map<std::string, std::string> &macros)
{
	name = Trim(name);
	const size_t lt = name.find('<');
	if (lt != std::string::npos)
		name = Trim(name.substr(0, lt));
	for (int i = 0; i < 4; ++i)
	{
		auto m = macros.find(name);
		if (m == macros.end())
			break;
		name = m->second;
	}
	const size_t colon = name.rfind("::");
	if (colon != std::string::npos)
		name = name.substr(colon + 2);
	return name;
}

struct Body
{
	size_t start, end; // the braces
	std::string owner, name;
};

struct FileParse
{
	std::vector<Body> bodies;
};

// The classes declared and the bodies of the functions with their classes
void Structure(const Clean &clean, const std::string &file, const std::unordered_map<std::string, std::string> &macros, Api &api, FileParse &fp)
{
	const std::string &t = clean.text;
	enum EKind
	{
		kTransparent,
		kClass,
		kFunction,
		kBlock
	};
	struct Frame
	{
		EKind kind;
		std::string name;
		size_t start;
		size_t body; // the index in fp.bodies for a function
	};
	std::vector<Frame> stack;
	std::string header;
	size_t headerStart = 0;
	const auto inFunction = [&]() {
		for (const Frame &f : stack)
			if (f.kind == kFunction)
				return true;
		return false;
	};
	const auto className = [&]() -> std::string {
		for (size_t i = stack.size(); i-- > 0;)
			if (stack[i].kind == kClass)
				return stack[i].name;
		return std::string();
	};
	for (size_t i = 0; i < t.size(); ++i)
	{
		const char c = t[i];
		if (c == '"' || c == '\'')
		{
			size_t k = i + 1;
			while (k < t.size() && t[k] != c && t[k] != '\n')
				k += t[k] == '\\' ? 2 : 1;
			if (!inFunction())
				header += c == '"' ? "\"\"" : "''";
			i = k;
			continue;
		}
		if (c == ';')
		{
			header.clear();
			headerStart = i + 1;
			continue;
		}
		if (c == '}')
		{
			if (!stack.empty())
			{
				if (stack.back().kind == kFunction)
					fp.bodies[stack.back().body].end = i;
				stack.pop_back();
			}
			header.clear();
			headerStart = i + 1;
			continue;
		}
		if (c != '{')
		{
			if (!inFunction())
				header += c;
			continue;
		}
		// a block opens: what is it?
		Frame frame{kBlock, std::string(), i, 0};
		if (inFunction())
			frame.kind = kBlock;
		else
		{
			const std::string h = Collapse(header);
			// a "public:" at the start belongs to the class, not to the header
			std::string head = h;
			for (const char *access : {"public:", "protected:", "private:"})
			{
				size_t at;
				while ((at = head.find(access)) != std::string::npos)
					head = Trim(head.substr(at + std::strlen(access)));
			}
			size_t paren = std::string::npos;
			{
				int angle = 0;
				for (size_t k = 0; k < head.size(); ++k)
				{
					if (head[k] == '<')
						++angle;
					else if (head[k] == '>' && angle)
						--angle;
					else if (head[k] == '(' && !angle)
					{
						paren = k;
						break;
					}
				}
			}
			// the words of the header
			const auto hasWord = [&](const std::string &s, const char *w, size_t before) {
				const size_t n = std::strlen(w);
				for (size_t at = s.find(w); at != std::string::npos && at < before; at = s.find(w, at + 1))
					if ((at == 0 || !IsIdent(s[at - 1])) && (at + n >= s.size() || !IsIdent(s[at + n])))
						return true;
				return false;
			};
			const bool isNamespace = hasWord(head, "namespace", head.size()) || (StartsWith(head, "extern") && head.find("\"\"") != std::string::npos);
			// the last "class" / "struct" outside of < > and of "enum class"
			size_t classAt = std::string::npos;
			if (head.find('=') == std::string::npos)
			{
				int angle = 0;
				for (size_t k = 0; k < head.size() && (paren == std::string::npos || k < paren); ++k)
				{
					if (head[k] == '<')
						++angle;
					else if (head[k] == '>' && angle)
						--angle;
					if (angle || (k > 0 && IsIdent(head[k - 1])))
						continue;
					for (const char *kw : {"class", "struct", "union"})
					{
						const size_t n = std::strlen(kw);
						if (head.compare(k, n, kw) == 0 && k + n < head.size() && !IsIdent(head[k + n]) && !(k >= 5 && head.compare(k - 5, 5, "enum ") == 0))
							classAt = k;
					}
				}
			}
			if (isNamespace)
				frame.kind = kTransparent;
			else if (classAt != std::string::npos)
			{
				// class XRGAME_API CActor final : public CEntityAlive, public ...
				std::string rest = head.substr(classAt);
				rest = rest.substr(rest.find(' ') == std::string::npos ? rest.size() : rest.find(' ') + 1);
				size_t colon = std::string::npos;
				for (size_t k = 0; k < rest.size(); ++k)
					if (rest[k] == ':' && (k + 1 >= rest.size() || rest[k + 1] != ':') && (k == 0 || rest[k - 1] != ':'))
					{
						colon = k;
						break;
					}
				std::string names = colon == std::string::npos ? rest : rest.substr(0, colon);
				// the last word that is not "final"
				std::string name;
				{
					std::string word;
					for (size_t k = 0; k <= names.size(); ++k)
					{
						if (k < names.size() && (IsIdent(names[k])))
							word += names[k];
						else
						{
							if (!word.empty() && word != "final" && word != "sealed")
								name = word;
							word.clear();
							if (k < names.size() && names[k] == '<')
								break; // a specialization: class X<int>
						}
					}
				}
				frame.kind = kClass;
				frame.name = name;
				if (!name.empty())
				{
					Class cls;
					cls.name = name;
					cls.file = file;
					cls.line = clean.LineOf(i) + 1;
					if (colon != std::string::npos)
					{
						const std::string bases = rest.substr(colon + 1);
						int angle = 0;
						std::string current;
						for (size_t k = 0; k <= bases.size(); ++k)
						{
							const char b = k < bases.size() ? bases[k] : ',';
							if (b == '<')
								++angle;
							else if (b == '>')
								--angle;
							if (b == ',' && angle == 0)
							{
								std::string base = Trim(current);
								for (const char *w : {"public ", "protected ", "private ", "virtual "})
								{
									size_t at;
									while ((at = base.find(w)) != std::string::npos)
										base.erase(at, std::strlen(w));
								}
								base = BareClass(base, macros);
								if (!base.empty() && IsIdentStart(base[0]))
									cls.bases.push_back(base);
								current.clear();
							}
							else
								current += b;
						}
					}
					api.classes.push_back(cls);
				}
			}
			else if (paren != std::string::npos && head.find('=') > paren)
			{
				// a function: the name before "(" with its owner
				size_t e = paren;
				while (e > 0 && head[e - 1] == ' ')
					--e;
				size_t s = e;
				while (s > 0 && IsIdent(head[s - 1]))
					--s;
				if (s > 0 && head[s - 1] == '~')
					--s;
				const std::string fname = head.substr(s, e - s);
				std::string owner;
				if (s >= 2 && head[s - 1] == ':' && head[s - 2] == ':')
				{
					// the qualifier: Class<T>::
					size_t q = s - 2;
					size_t qe = q;
					if (q > 0 && head[q - 1] == '>')
					{
						int angle = 0;
						size_t k = q;
						while (k > 0)
						{
							--k;
							if (head[k] == '>')
								++angle;
							else if (head[k] == '<' && --angle == 0)
								break;
						}
						qe = k;
					}
					size_t qs = qe;
					while (qs > 0 && IsIdent(head[qs - 1]))
						--qs;
					owner = BareClass(head.substr(qs, qe - qs), macros);
				}
				else
					owner = className();
				if (!fname.empty() && fname != "if" && fname != "while" && fname != "for" && fname != "switch")
				{
					frame.kind = kFunction;
					frame.body = fp.bodies.size();
					fp.bodies.push_back(Body{i, t.size(), owner, fname});
				}
			}
		}
		stack.push_back(frame);
		header.clear();
		headerStart = i + 1;
	}
	(void)headerStart;
}

// The readings of the parameters in the bodies of the functions
void Reads(const Clean &clean, const std::string &file, const FileParse &fp, Api &api)
{
	const std::string &t = clean.text;
	const size_t first = api.reads.size();
	const auto bodyOf = [&](size_t pos) -> const Body * {
		// the last body that starts before pos
		auto it = std::upper_bound(fp.bodies.begin(), fp.bodies.end(), pos, [](size_t p, const Body &b) { return p < b.start; });
		while (it != fp.bodies.begin())
		{
			--it;
			if (it->start < pos && pos < it->end)
				return &*it;
			if (it->end < pos)
				break;
		}
		return nullptr;
	};
	for (size_t i = 0; i < t.size(); ++i)
	{
		const char c = t[i];
		if (c == '"' || c == '\'')
		{
			size_t k = i + 1;
			while (k < t.size() && t[k] != c && t[k] != '\n')
				k += t[k] == '\\' ? 2 : 1;
			i = k;
			continue;
		}
		if (!IsIdentStart(c) || (i > 0 && IsIdent(t[i - 1])))
			continue;
		size_t e = i;
		while (e < t.size() && IsIdent(t[e]))
			++e;
		const std::string word = t.substr(i, e - i);
		const bool macro = word == "READ_IF_EXISTS";
		const bool method = StartsWith(word, "r_") || word == "line_exist" || word == "read_if_exists";
		if (!macro && !method)
		{
			i = e - 1;
			continue;
		}
		// the receiver: pSettings-> / ini.
		std::string receiver;
		if (method)
		{
			size_t b = i;
			while (b > 0 && t[b - 1] == ' ')
				--b;
			if (b >= 2 && t[b - 1] == '>' && t[b - 2] == '-')
				b -= 2;
			else if (b >= 1 && t[b - 1] == '.')
				b -= 1;
			else
			{
				i = e - 1;
				continue;
			}
			while (b > 0 && t[b - 1] == ' ')
				--b;
			size_t rs = b;
			while (rs > 0 && (IsIdent(t[rs - 1]) || t[rs - 1] == ')' || t[rs - 1] == '(' || t[rs - 1] == '*'))
				--rs;
			receiver = t.substr(rs, b - rs);
		}
		size_t open = e;
		std::string templateArg;
		while (open < t.size() && t[open] == ' ')
			++open;
		if (open < t.size() && t[open] == '<')
		{
			const size_t gt = t.find('>', open);
			if (gt == std::string::npos)
				continue;
			templateArg = t.substr(open + 1, gt - open - 1);
			open = gt + 1;
			while (open < t.size() && t[open] == ' ')
				++open;
		}
		if (open >= t.size() || t[open] != '(')
		{
			i = e - 1;
			continue;
		}
		size_t close = open;
		std::vector<std::string> args = Arguments(t, open, &close);
		std::string sectionArg, keyArg, type, def;
		bool optional = false;
		if (macro)
		{
			// READ_IF_EXISTS(ini, r_float, section, "key", default)
			if (args.size() < 4)
				continue;
			receiver = args[0];
			type = TypeOfMethod(Trim(args[1]));
			sectionArg = args[2];
			keyArg = args[3];
			def = args.size() > 4 ? args[4] : std::string();
			optional = true;
		}
		else if (word == "read_if_exists")
		{
			if (args.size() < 2)
				continue;
			type = TypeOfTemplate(templateArg);
			sectionArg = args[0];
			keyArg = args[1];
			def = args.size() > 2 ? args[2] : std::string();
			optional = true;
		}
		else
		{
			if (args.size() < 2)
				continue;
			type = TypeOfMethod(word);
			if (type.empty())
				continue;
			sectionArg = args[0];
			keyArg = args[1];
			optional = word == "line_exist";
		}
		std::string key;
		if (!Literal(keyArg, key) || key.empty())
			continue;
		const std::string lowReceiver = Lower(receiver);
		if (lowReceiver.find("userdata") != std::string::npos || lowReceiver.find("user_data") != std::string::npos ||
			lowReceiver.find("packet") != std::string::npos)
			continue;
		Read r;
		r.key = key;
		r.type = type;
		r.def = def.size() > 40 ? def.substr(0, 40) + "..." : def;
		r.file = file;
		r.line = clean.LineOf(i) + 1;
		r.optional = optional;
		std::string literalSection;
		if (Literal(sectionArg, literalSection))
			r.section = literalSection;
		r.from = Collapse(sectionArg);
		if (r.from.size() > 40)
			r.from = r.from.substr(0, 40) + "...";
		r.hud = Lower(sectionArg).find("hud") != std::string::npos;
		const Body *body = bodyOf(i);
		if (body)
		{
			r.owner = body->owner;
			r.function = body->name;
			// the statement the reading is in
			size_t s = i;
			int depth = 0;
			while (s > body->start + 1)
			{
				const char p = t[s - 1];
				if (p == ')')
					++depth;
				else if (p == '(')
				{
					if (depth == 0)
					{
						// inside a condition: if (pSettings->line_exist(...))
						size_t w = s - 1;
						while (w > 0 && t[w - 1] == ' ')
							--w;
						size_t ws = w;
						while (ws > 0 && IsIdent(t[ws - 1]))
							--ws;
						const std::string kw = t.substr(ws, w - ws);
						if (kw == "if" || kw == "while" || kw == "for" || kw == "switch")
							r.optional = r.optional || false;
					}
					else
						--depth;
				}
				if ((p == ';' || p == '{' || p == '}') && depth == 0)
					break;
				--s;
			}
			const std::string statement = Collapse(t.substr(s, i - s));
			bool conditional = false;
			{
				const auto hasWord = [&](const char *w) {
					const size_t n = std::strlen(w);
					for (size_t at = statement.find(w); at != std::string::npos; at = statement.find(w, at + 1))
						if ((at == 0 || !IsIdent(statement[at - 1])) && (at + n >= statement.size() || !IsIdent(statement[at + n])))
							return true;
					return false;
				};
				conditional = hasWord("if") || hasWord("else") || hasWord("case") || hasWord("while") || hasWord("for") ||
							  statement.find('?') != std::string::npos || statement.find("&&") != std::string::npos ||
							  statement.find("||") != std::string::npos;
			}
			// deeper than the body: under a condition
			// and after a "return": if (!line_exist(...)) return;
			int braces = 0;
			for (size_t k = body->start + 1; k < i; ++k)
			{
				if (t[k] == 'r' && t.compare(k, 6, "return") == 0 && !IsIdent(t[k - 1]) && (k + 6 >= t.size() || !IsIdent(t[k + 6])))
					conditional = true;
				if (t[k] == '"' || t[k] == '\'')
				{
					const char q = t[k];
					++k;
					while (k < i && t[k] != q && t[k] != '\n')
						k += t[k] == '\\' ? 2 : 1;
					continue;
				}
				if (t[k] == '{')
					++braces;
				else if (t[k] == '}')
					--braces;
			}
			conditional |= braces > 0;
			// m_fWeight = pSettings->r_float(...)
			const size_t eq = statement.rfind('=');
			if (eq != std::string::npos && eq > 0 && statement[eq - 1] != '=' && statement[eq - 1] != '!' && statement[eq - 1] != '<' &&
				statement[eq - 1] != '>' && (eq + 1 >= statement.size() || statement[eq + 1] != '='))
			{
				std::string target = Trim(statement.substr(0, eq));
				const size_t space = target.find_last_of(' ');
				if (space != std::string::npos)
					target = target.substr(space + 1);
				bool plain = !target.empty() && target.size() <= 40;
				for (char ch : target)
					plain &= IsIdent(ch) || ch == '.' || ch == '-' || ch == '>' || ch == '[' || ch == ']' || ch == '*' || ch == '&';
				if (plain)
					r.target = target;
			}
			const std::string &fn = r.function;
			const bool loader = StartsWith(fn, "Load") || StartsWith(fn, "load") || StartsWith(fn, "Reload") || StartsWith(fn, "reload") ||
								(fn == r.owner && !fn.empty());
			// only the section of the object itself: a Load(imm_sect) reads another one
			static const char *const own[] = {"section", "sect", "caSection", "cNameSect()", "*cNameSect()", "cNameSect().c_str()", "cNameSect_str()",
				"section_name", "m_section", "m_section_id", "*m_section_id", "m_section_id.c_str()", "sSection", "pSection", "section.c_str()", "*section",
				"name", "obj_section", "object_section", "m_sSection"};
			bool ownSection = false;
			for (const char *o : own)
				ownSection |= r.from == o;
			r.required = !r.optional && !conditional && loader && ownSection && r.section.empty() && type != "exists";
		}
		api.reads.push_back(r);
		i = e - 1;
	}
	// a parameter whose existence the same function checks is optional there
	for (size_t a = first; a < api.reads.size(); ++a)
	{
		if (!api.reads[a].optional)
			continue;
		for (size_t b = first; b < api.reads.size(); ++b)
			if (api.reads[b].key == api.reads[a].key && api.reads[b].owner == api.reads[a].owner && api.reads[b].function == api.reads[a].function)
			{
				api.reads[b].optional = true;
				api.reads[b].required = false;
			}
	}
}

std::string ClsidText(const std::string &chars)
{
	// MK_CLSID('W','P','_','A','K','7','4',' ')
	std::string id;
	for (size_t i = 0; i + 2 < chars.size(); ++i)
		if (chars[i] == '\'' && chars[i + 2] == '\'')
		{
			id += chars[i + 1];
			i += 2;
		}
	return id;
}

std::string TrimClsid(std::string id)
{
	while (!id.empty() && id.back() == ' ')
		id.pop_back();
	return id;
}
} // namespace

// ================================================================ parsing

void Parse(const std::vector<ScriptApi::SourceFile> &files, Api &out)
{
	std::vector<Clean> cleaned;
	cleaned.reserve(files.size());
	// the macros naming template classes: #define CStateMonsterAttackAbstract CStateMonsterAttack<_Object>
	std::unordered_map<std::string, std::string> macros;
	std::unordered_map<std::string, std::string> clsidNames; // CLSID_OBJECT_W_AK74 -> WP_AK74
	for (const ScriptApi::SourceFile &f : files)
	{
		cleaned.push_back(CleanSource(f.text));
		for (const std::string &d : cleaned.back().defines)
		{
			size_t e = 0;
			while (e < d.size() && IsIdent(d[e]))
				++e;
			const std::string name = d.substr(0, e);
			const std::string value = Trim(d.substr(e));
			if (name.empty())
				continue;
			if (StartsWith(name, "CLSID_"))
			{
				const size_t mk = value.find("MK_CLSID");
				if (mk != std::string::npos)
					clsidNames[name] = TrimClsid(ClsidText(value.substr(mk)));
				std::string literal;
				const size_t q = value.find('"');
				if (value.find("TEXT2CLSID") != std::string::npos && q != std::string::npos)
					clsidNames[name] = TrimClsid(value.substr(q + 1, value.find('"', q + 1) - q - 1));
				continue;
			}
			// a template class: Name<...>
			size_t ve = 0;
			while (ve < value.size() && (IsIdent(value[ve]) || value[ve] == ':'))
				++ve;
			if (ve > 0 && ve < value.size() && value[ve] == '<' && value.back() == '>' && IsIdentStart(value[0]))
				macros[name] = value.substr(0, ve);
			else if (ve == value.size() && ve > 0 && IsIdentStart(value[0]) && name != value)
				macros.emplace(name, value);
		}
	}
	// constexpr CLASS_ID CLSID_OBJECT_W_AK74 = xray::make_clsid("W_AK74  ");
	for (const Clean &c : cleaned)
	{
		const std::string &t = c.text;
		for (size_t at = t.find("CLSID_"); at != std::string::npos; at = t.find("CLSID_", at + 6))
		{
			if (at > 0 && IsIdent(t[at - 1]))
				continue;
			size_t e = at;
			while (e < t.size() && IsIdent(t[e]))
				++e;
			size_t k = e;
			while (k < t.size() && t[k] == ' ')
				++k;
			if (k >= t.size() || t[k] != '=' || (k + 1 < t.size() && t[k + 1] == '='))
				continue;
			const size_t semi = t.find(';', k);
			const std::string value = t.substr(k + 1, semi == std::string::npos ? 0 : semi - k - 1);
			const size_t q = value.find('"');
			if (q != std::string::npos)
				clsidNames[t.substr(at, e - at)] = TrimClsid(value.substr(q + 1, value.find('"', q + 1) - q - 1));
			else if (value.find("MK_CLSID") != std::string::npos)
				clsidNames[t.substr(at, e - at)] = TrimClsid(ClsidText(value));
		}
	}
	std::set<std::string> seenClasses;
	for (size_t f = 0; f < files.size(); ++f)
	{
		const Clean &c = cleaned[f];
		const std::string &t = c.text;
		const std::string &path = files[f].path;
		FileParse fp;
		const size_t classesBefore = out.classes.size();
		Structure(c, path, macros, out, fp);
		// one declaration of a class is enough
		for (size_t i = classesBefore; i < out.classes.size();)
		{
			if (!seenClasses.insert(out.classes[i].name).second)
			{
				for (Class &known : out.classes)
					if (known.name == out.classes[i].name && known.bases.empty() && &known != &out.classes[i])
					{
						known.bases = out.classes[i].bases;
						break;
					}
				out.classes.erase(out.classes.begin() + i);
			}
			else
				++i;
		}
		std::sort(fp.bodies.begin(), fp.bodies.end(), [](const Body &a, const Body &b) { return a.start < b.start; });
		Reads(c, path, fp, out);

		// ---- the registration of the classes: ADD(CWeaponAK74, CSE_ALifeItemWeaponMagazinedWGL, CLSID_OBJECT_W_AK74, "wpn_ak74")
		for (size_t at = 0; at < t.size(); ++at)
		{
			if (!(t[at] == 'A' || t[at] == 'a') || (at > 0 && IsIdent(t[at - 1])))
				continue;
			size_t e = at;
			while (e < t.size() && IsIdent(t[e]))
				++e;
			const std::string word = t.substr(at, e - at);
			if (word != "ADD" && word != "ADD_MP" && word != "add")
				continue;
			std::vector<std::string> templ;
			size_t open = e;
			while (open < t.size() && t[open] == ' ')
				++open;
			if (word == "add")
			{
				if (open >= t.size() || t[open] != '<')
					continue;
				const size_t gt = t.find('>', open);
				if (gt == std::string::npos)
					continue;
				std::stringstream list(t.substr(open + 1, gt - open - 1));
				std::string item;
				while (std::getline(list, item, ','))
					templ.push_back(Trim(item));
				open = gt + 1;
				while (open < t.size() && t[open] == ' ')
					++open;
			}
			if (open >= t.size() || t[open] != '(')
				continue;
			std::vector<std::string> args = Arguments(t, open);
			ClassId id;
			std::string clsidExpr, script;
			if (word == "ADD" && args.size() == 4)
			{
				id.client = args[0];
				id.server = args[1];
				clsidExpr = args[2];
				script = args[3];
			}
			else if (word == "ADD_MP" && args.size() == 6)
			{
				id.client = args[0];
				id.server = args[2];
				clsidExpr = args[4];
				script = args[5];
			}
			else if (word == "add" && args.size() == 2 && !templ.empty())
			{
				for (const std::string &tp : templ)
					(StartsWith(tp, "CSE_") ? id.server : id.client) = tp;
				clsidExpr = args[0];
				script = args[1];
			}
			else
				continue;
			std::string literal;
			const size_t q = clsidExpr.find('"');
			if (q != std::string::npos)
				id.id = TrimClsid(clsidExpr.substr(q + 1, clsidExpr.find('"', q + 1) - q - 1));
			else
			{
				auto n = clsidNames.find(Trim(clsidExpr));
				if (n == clsidNames.end())
					continue;
				id.id = n->second;
			}
			if (id.id.empty() || id.id.size() > 8)
				continue;
			Literal(script, id.script);
			id.client = BareClass(id.client, macros);
			id.server = BareClass(id.server, macros);
			id.file = path;
			id.line = c.LineOf(at) + 1;
			bool known = false;
			for (ClassId &k : out.clsids)
				if (k.id == id.id)
				{
					known = true;
					if (k.client.empty())
						k.client = id.client;
					if (k.server.empty())
						k.server = id.server;
				}
			if (!known)
				out.clsids.push_back(id);
		}

		// ---- the Lua names of the classes: class_<CSE_ALifeSmartZone, ...>("cse_alife_smart_zone"), luabind_class_alife1(CSE_X, "cse_x", ...)
		for (size_t at = t.find("class_"); at != std::string::npos; at = t.find("class_", at + 6))
		{
			if (at > 0 && IsIdent(t[at - 1]))
				continue;
			size_t k = at + 6;
			std::string cpp, lua;
			if (k < t.size() && t[k] == '<')
			{
				++k;
				while (k < t.size() && t[k] == ' ')
					++k;
				size_t ne = k;
				while (ne < t.size() && (IsIdent(t[ne]) || t[ne] == ':'))
					++ne;
				cpp = t.substr(k, ne - k);
				int angle = 1;
				size_t g = ne;
				for (; g < t.size() && angle; ++g)
				{
					if (t[g] == '<')
						++angle;
					else if (t[g] == '>')
						--angle;
					else if (t[g] == ';')
						break;
				}
				while (g < t.size() && t[g] == ' ')
					++g;
				if (g >= t.size() || t[g] != '(')
					continue;
				std::vector<std::string> args = Arguments(t, g);
				if (args.empty() || !Literal(args[0], lua))
					continue;
			}
			else
				continue;
			cpp = BareClass(cpp, macros);
			if (!cpp.empty() && !lua.empty())
				out.exports.emplace(lua, cpp);
		}
		for (size_t at = t.find("luabind_class_"); at != std::string::npos; at = t.find("luabind_class_", at + 14))
		{
			if (at > 0 && IsIdent(t[at - 1]))
				continue;
			size_t e = at;
			while (e < t.size() && IsIdent(t[e]))
				++e;
			while (e < t.size() && t[e] == ' ')
				++e;
			if (e >= t.size() || t[e] != '(')
				continue;
			std::vector<std::string> args = Arguments(t, e);
			std::string lua;
			if (args.size() >= 2 && Literal(args[1], lua) && IsIdentStart(Trim(args[0])[0]))
				out.exports.emplace(lua, BareClass(args[0], macros));
		}
	}
	// the names in strings
	{
		std::set<std::string> literals;
		for (const Clean &c : cleaned)
		{
			const std::string &t = c.text;
			for (size_t i = 0; i < t.size(); ++i)
			{
				if (t[i] != '"')
					continue;
				size_t k = i + 1;
				bool plain = k < t.size() && IsIdentStart(t[k]);
				while (k < t.size() && t[k] != '"' && t[k] != '\n')
				{
					plain &= IsIdent(t[k]);
					k += t[k] == '\\' ? 2 : 1;
				}
				if (plain && k - i - 1 >= 3 && k - i - 1 <= 48)
					literals.insert(t.substr(i + 1, k - i - 1));
				i = k;
			}
		}
		out.literals.assign(literals.begin(), literals.end());
	}
	// the readings by the key, the classes by the name
	std::stable_sort(out.reads.begin(), out.reads.end(), [](const Read &a, const Read &b) { return a.key < b.key; });
	std::sort(out.clsids.begin(), out.clsids.end(), [](const ClassId &a, const ClassId &b) { return a.id < b.id; });
	out.files = int(files.size());
}

// ================================================================ the cache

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

std::vector<std::string> Split(const std::string &line)
{
	std::vector<std::string> out;
	size_t start = 0;
	for (;;)
	{
		const size_t tab = line.find('\t', start);
		out.push_back(line.substr(start, tab == std::string::npos ? std::string::npos : tab - start));
		if (tab == std::string::npos)
			break;
		start = tab + 1;
	}
	return out;
}
} // namespace

bool Save(const Api &api, const std::wstring &path)
{
	std::string text = "xray_config_api\t1\n";
	text += "engine\t" + Field(api.engine) + "\nrepo\t" + Field(api.repo) + "\nref\t" + Field(api.ref) + "\nfetched\t" + Field(api.fetched) +
			"\nfiles\t" + std::to_string(api.files) + "\n";
	// the files once
	std::map<std::string, int> files;
	const auto fileId = [&](const std::string &f) {
		auto it = files.find(f);
		if (it != files.end())
			return it->second;
		const int id = int(files.size());
		files[f] = id;
		text += "F\t" + std::to_string(id) + "\t" + Field(f) + "\n";
		return id;
	};
	for (const Class &c : api.classes)
	{
		std::string bases;
		for (const std::string &b : c.bases)
			bases += (bases.empty() ? "" : ",") + b;
		const int f = fileId(c.file);
		text += "C\t" + Field(c.name) + "\t" + std::to_string(f) + "\t" + std::to_string(c.line) + "\t" + Field(bases) + "\n";
	}
	for (const ClassId &i : api.clsids)
	{
		const int f = fileId(i.file);
		text += "I\t" + Field(i.id) + "\t" + Field(i.client) + "\t" + Field(i.server) + "\t" + Field(i.script) + "\t" + std::to_string(f) + "\t" +
				std::to_string(i.line) + "\n";
	}
	for (const auto &e : api.exports)
		text += "E\t" + Field(e.first) + "\t" + Field(e.second) + "\n";
	for (const std::string &l : api.literals)
		text += "L\t" + l + "\n";
	for (const Read &r : api.reads)
	{
		const int f = fileId(r.file);
		const std::string flags = std::string(r.optional ? "o" : "") + (r.required ? "r" : "") + (r.hud ? "h" : "");
		text += "R\t" + Field(r.key) + "\t" + Field(r.type) + "\t" + Field(r.owner) + "\t" + Field(r.function) + "\t" + Field(r.section) + "\t" +
				Field(r.def) + "\t" + Field(r.target) + "\t" + std::to_string(f) + "\t" + std::to_string(r.line) + "\t" + flags + "\t" + Field(r.from) +
				"\n";
	}
	ScriptProject::Encoding encoding;
	encoding.utf8 = true;
	encoding.crlf = false;
	return ScriptProject::WriteText(path, text, encoding);
}

bool Load(Api &api, const std::wstring &path)
{
	std::string text;
	if (!ScriptProject::ReadBytes(path, text) || text.compare(0, 15, "xray_config_api") != 0)
		return false;
	api = Api();
	std::map<int, std::string> files;
	std::istringstream in(text);
	std::string line;
	while (std::getline(in, line))
	{
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		const std::vector<std::string> f = Split(line);
		if (f.size() < 2)
			continue;
		const std::string &tag = f[0];
		if (tag == "engine")
			api.engine = f[1];
		else if (tag == "repo")
			api.repo = f[1];
		else if (tag == "ref")
			api.ref = f[1];
		else if (tag == "fetched")
			api.fetched = f[1];
		else if (tag == "files")
			api.files = atoi(f[1].c_str());
		else if (tag == "F" && f.size() >= 3)
			files[atoi(f[1].c_str())] = f[2];
		else if (tag == "C" && f.size() >= 5)
		{
			Class c;
			c.name = f[1];
			c.file = files[atoi(f[2].c_str())];
			c.line = atoi(f[3].c_str());
			std::stringstream bases(f[4]);
			std::string b;
			while (std::getline(bases, b, ','))
				if (!b.empty())
					c.bases.push_back(b);
			api.classes.push_back(c);
		}
		else if (tag == "I" && f.size() >= 7)
		{
			ClassId i;
			i.id = f[1];
			i.client = f[2];
			i.server = f[3];
			i.script = f[4];
			i.file = files[atoi(f[5].c_str())];
			i.line = atoi(f[6].c_str());
			api.clsids.push_back(i);
		}
		else if (tag == "E" && f.size() >= 3)
			api.exports[f[1]] = f[2];
		else if (tag == "L")
			api.literals.push_back(f[1]);
		else if (tag == "R" && f.size() >= 11)
		{
			Read r;
			r.key = f[1];
			r.type = f[2];
			r.owner = f[3];
			r.function = f[4];
			r.section = f[5];
			r.def = f[6];
			r.target = f[7];
			r.file = files[atoi(f[8].c_str())];
			r.line = atoi(f[9].c_str());
			r.optional = f[10].find('o') != std::string::npos;
			r.required = f[10].find('r') != std::string::npos;
			r.hud = f[10].find('h') != std::string::npos;
			if (f.size() > 11)
				r.from = f[11];
			api.reads.push_back(r);
		}
	}
	return !api.Empty();
}

// ================================================================ values

const char *TypeLabel(const std::string &type)
{
	if (type == "float")
		return "number";
	if (type == "int")
		return "integer";
	if (type == "bool")
		return "true / false";
	if (type == "vector3")
		return "x, y, z";
	if (type == "vector2")
		return "x, y";
	if (type == "vector4")
		return "x, y, z, w";
	if (type == "color")
		return "r, g, b, a";
	if (type == "clsid")
		return "class id";
	if (type == "token")
		return "token";
	if (type == "exists")
		return "presence";
	return "string";
}

namespace
{
bool Number(const std::string &s, bool integer)
{
	const std::string v = Trim(s);
	if (v.empty())
		return false;
	char *end = nullptr;
	if (integer)
	{
		if (v.size() > 2 && v[0] == '0' && (v[1] == 'x' || v[1] == 'X'))
			strtoul(v.c_str(), &end, 16);
		else
			strtol(v.c_str(), &end, 10);
	}
	else
		strtod(v.c_str(), &end);
	while (end && *end && (*end == 'f' || *end == ' '))
		++end;
	return end && *end == 0;
}

bool Numbers(const std::string &s, size_t minCount, size_t maxCount)
{
	std::vector<std::string> parts;
	std::stringstream in(s);
	std::string p;
	while (std::getline(in, p, ','))
		parts.push_back(p);
	if (parts.size() < minCount || parts.size() > maxCount)
		return false;
	for (const std::string &x : parts)
		if (!Number(x, false))
			return false;
	return true;
}
} // namespace

std::string CheckValue(const std::string &type, const std::string &value)
{
	const std::string v = Trim(value);
	if (v.empty())
		return std::string();
	if (type == "float")
		return Number(v, false) ? std::string() : "a number is expected";
	if (type == "int")
		return Number(v, true) ? std::string() : Number(v, false) ? "a whole number is expected: the engine drops the fraction" : "a whole number is expected";
	if (type == "bool")
	{
		const std::string l = Lower(v);
		return l == "true" || l == "false" || l == "on" || l == "off" || l == "yes" || l == "no" || l == "1" || l == "0"
				   ? std::string()
				   : "true or false is expected: anything else is false";
	}
	if (type == "vector3")
		return Numbers(v, 3, 3) ? std::string() : "three numbers are expected: x, y, z";
	if (type == "vector2")
		return Numbers(v, 2, 2) ? std::string() : "two numbers are expected: x, y";
	if (type == "vector4")
		return Numbers(v, 4, 4) ? std::string() : "four numbers are expected";
	if (type == "color")
		return Numbers(v, 3, 4) ? std::string() : "a color is expected: r, g, b, a";
	return std::string();
}

// ================================================================ the index

void Index::Build(const Api *api)
{
	m_Api = api;
	m_Clsids.clear();
	m_Classes.clear();
	m_ByOwner.clear();
	m_ByKey.clear();
	m_Fixed.clear();
	m_Cache.clear();
	m_AllKeys.clear();
	m_Literals.clear();
	if (!api)
		return;
	m_Literals.insert(api->literals.begin(), api->literals.end());
	for (const ClassId &i : api->clsids)
		m_Clsids.emplace(i.id, &i);
	for (const Class &c : api->classes)
		m_Classes.emplace(c.name, &c);
	std::map<std::string, std::map<std::string, Key>> fixed;
	for (const Read &r : api->reads)
	{
		m_ByKey[r.key].push_back(&r);
		if (!r.section.empty())
		{
			Key &k = fixed[Lower(r.section)][r.key];
			if (k.reads.empty())
			{
				k.name = r.key;
				k.type = r.type;
			}
			else if (k.type != r.type && r.type != "exists")
				k.type = k.type == "exists" ? r.type : std::string();
			k.reads.push_back(&r);
			k.optional &= r.optional;
			if (k.def.empty())
				k.def = r.def;
		}
		else
			m_ByOwner[r.owner].push_back(&r);
	}
	for (auto &s : fixed)
	{
		std::vector<Key> &keys = m_Fixed[s.first];
		for (auto &k : s.second)
			keys.push_back(k.second);
	}
	for (const auto &k : m_ByKey)
		m_AllKeys.push_back(k.first);
	std::sort(m_AllKeys.begin(), m_AllKeys.end());
}

const ClassId *Index::FindClsid(const std::string &id) const
{
	auto it = m_Clsids.find(id);
	return it == m_Clsids.end() ? nullptr : it->second;
}

const Class *Index::FindClass(const std::string &name) const
{
	auto it = m_Classes.find(name);
	return it == m_Classes.end() ? nullptr : it->second;
}

std::vector<std::string> Index::Ancestors(const std::string &cls) const
{
	std::vector<std::string> out;
	if (cls.empty())
		return out;
	std::set<std::string> seen;
	std::vector<std::string> wave{cls};
	while (!wave.empty() && out.size() < 200)
	{
		std::vector<std::string> next;
		for (const std::string &c : wave)
		{
			if (!seen.insert(c).second)
				continue;
			out.push_back(c);
			if (const Class *k = FindClass(c))
				for (const std::string &b : k->bases)
					next.push_back(b);
		}
		wave.swap(next);
	}
	return out;
}

std::vector<Key> Index::KeysOfClasses(const std::vector<std::string> &classes, bool hud) const
{
	std::map<std::string, Key> keys;
	std::set<std::string> seen;
	for (const std::string &root : classes)
	{
		// the depth of every class from the root
		std::vector<std::pair<std::string, int>> wave{{root, 0}};
		while (!wave.empty())
		{
			std::vector<std::pair<std::string, int>> next;
			for (const auto &c : wave)
			{
				if (c.first.empty() || !seen.insert(c.first).second)
					continue;
				auto reads = m_ByOwner.find(c.first);
				if (reads != m_ByOwner.end())
					for (const Read *r : reads->second)
					{
						if (r->hud != hud)
							continue;
						Key &k = keys[r->key];
						if (k.reads.empty())
						{
							k.name = r->key;
							k.type = r->type;
							k.depth = c.second;
						}
						else if (k.type != r->type && r->type != "exists")
							k.type = k.type == "exists" ? r->type : std::string();
						k.reads.push_back(r);
						k.required |= r->required;
						k.optional &= r->optional;
						if (k.def.empty())
							k.def = r->def;
						k.depth = std::min(k.depth, c.second);
					}
				if (const Class *k = FindClass(c.first))
					for (const std::string &b : k->bases)
						next.push_back(std::make_pair(b, c.second + 1));
			}
			wave.swap(next);
		}
	}
	std::vector<Key> out;
	for (auto &k : keys)
	{
		if (k.second.required)
			k.second.optional = false;
		out.push_back(k.second);
	}
	std::stable_sort(out.begin(), out.end(), [](const Key &a, const Key &b) { return a.depth < b.depth; });
	return out;
}

const std::vector<Key> &Index::KeysOf(const std::string &clsid, bool hud) const
{
	const std::string cacheKey = clsid + (hud ? "#hud" : "");
	auto cached = m_Cache.find(cacheKey);
	if (cached != m_Cache.end())
		return cached->second;
	std::vector<std::string> classes;
	if (const ClassId *id = FindClsid(clsid))
	{
		classes.push_back(id->client);
		classes.push_back(id->server);
	}
	return m_Cache[cacheKey] = KeysOfClasses(classes, hud);
}

const std::vector<Key> &Index::HudKeys() const
{
	auto cached = m_Cache.find("#hud");
	if (cached != m_Cache.end())
		return cached->second;
	std::vector<std::string> owners;
	for (const auto &o : m_ByOwner)
		for (const Read *r : o.second)
			if (r->hud)
			{
				owners.push_back(o.first);
				break;
			}
	std::vector<Key> keys;
	{
		std::map<std::string, Key> all;
		for (const std::string &owner : owners)
			for (const Read *r : m_ByOwner.find(owner)->second)
			{
				if (!r->hud)
					continue;
				Key &k = all[r->key];
				if (k.reads.empty())
				{
					k.name = r->key;
					k.type = r->type;
				}
				else if (k.type != r->type && r->type != "exists")
					k.type = k.type == "exists" ? r->type : std::string();
				k.reads.push_back(r);
				k.optional &= r->optional;
				if (k.def.empty())
					k.def = r->def;
			}
		for (auto &k : all)
			keys.push_back(k.second);
	}
	return m_Cache["#hud"] = keys;
}

const std::vector<const Read *> *Index::ReadsOf(const std::string &key) const
{
	auto it = m_ByKey.find(key);
	return it == m_ByKey.end() ? nullptr : &it->second;
}

const std::vector<Key> *Index::FixedSection(const std::string &section) const
{
	auto it = m_Fixed.find(Lower(section));
	return it == m_Fixed.end() ? nullptr : &it->second;
}

std::string Index::CppOf(const std::string &luaName) const
{
	if (!m_Api)
		return std::string();
	auto it = m_Api->exports.find(luaName);
	return it == m_Api->exports.end() ? std::string() : it->second;
}
} // namespace ConfigApi
