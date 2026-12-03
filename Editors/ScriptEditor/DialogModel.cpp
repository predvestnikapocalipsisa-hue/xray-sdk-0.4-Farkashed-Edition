#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "DialogModel.h"
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <deque>
#include <functional>

using ScriptProject::Narrow;
using ScriptProject::Widen;

namespace Dlg
{
namespace
{
std::string Lower(std::string s)
{
	for (char &c : s)
		c = char(std::tolower((unsigned char)c));
	return s;
}

std::string Trim(const std::string &s)
{
	size_t a = 0, b = s.size();
	while (a < b && std::isspace((unsigned char)s[a]))
		++a;
	while (b > a && std::isspace((unsigned char)s[b - 1]))
		--b;
	return s.substr(a, b - a);
}

bool IsNameChar(char c) { return std::isalnum((unsigned char)c) || c == '_' || c == '-' || c == ':' || c == '.'; }

// ---- XML
struct XmlReader
{
	const std::string &s;
	size_t i = 0;
	size_t counted = 0;
	int line = 0;
	std::string error;

	explicit XmlReader(const std::string &text) : s(text) {}

	int LineAt(size_t pos)
	{
		for (; counted < pos && counted < s.size(); ++counted)
			if (s[counted] == '\n')
				++line;
		return line;
	}
	bool Starts(const char *what) const { return s.compare(i, strlen(what), what) == 0; }
	void SkipTo(const char *what)
	{
		const size_t at = s.find(what, i);
		i = at == std::string::npos ? s.size() : at + strlen(what);
	}
	void SkipSpace()
	{
		while (i < s.size() && std::isspace((unsigned char)s[i]))
			++i;
	}
	// what may be between the elements: comments, declarations, #include
	void SkipMisc(bool top)
	{
		for (;;)
		{
			SkipSpace();
			if (Starts("<!--"))
				SkipTo("-->");
			else if (Starts("<?"))
				SkipTo("?>");
			else if (Starts("<!"))
				SkipTo(">");
			else if (top && i < s.size() && s[i] != '<')
			{
				const size_t nl = s.find('\n', i);
				i = nl == std::string::npos ? s.size() : nl + 1;
			}
			else
				return;
		}
	}
	bool Element(XmlNode &node)
	{
		node.start = i;
		node.line = LineAt(i);
		++i; // <
		const size_t name = i;
		while (i < s.size() && IsNameChar(s[i]))
			++i;
		node.tag = s.substr(name, i - name);
		// the attributes
		for (;;)
		{
			SkipSpace();
			if (i >= s.size())
			{
				error = "the tag <" + node.tag + "> is not closed";
				return false;
			}
			if (s[i] == '/' && i + 1 < s.size() && s[i + 1] == '>')
			{
				i += 2;
				node.innerStart = node.innerEnd = node.end = i;
				return true;
			}
			if (s[i] == '>')
			{
				++i;
				break;
			}
			const size_t an = i;
			while (i < s.size() && s[i] != '=' && s[i] != '>' && s[i] != '/' && !std::isspace((unsigned char)s[i]))
				++i;
			std::string attr = s.substr(an, i - an);
			SkipSpace();
			std::string value;
			if (i < s.size() && s[i] == '=')
			{
				++i;
				SkipSpace();
				if (i < s.size() && (s[i] == '"' || s[i] == '\''))
				{
					const char q = s[i++];
					const size_t vs = i;
					while (i < s.size() && s[i] != q)
						++i;
					value = XmlUnescape(s.substr(vs, i - vs));
					if (i < s.size())
						++i;
				}
				else
				{
					const size_t vs = i;
					while (i < s.size() && s[i] != '>' && !std::isspace((unsigned char)s[i]))
						++i;
					value = s.substr(vs, i - vs);
				}
			}
			if (attr.empty())
				++i; // a stray character
			else
				node.attrs.push_back(std::make_pair(attr, value));
		}
		node.innerStart = i;
		std::string text;
		for (;;)
		{
			const size_t lt = s.find('<', i);
			if (lt == std::string::npos)
			{
				error = "the tag <" + node.tag + "> is not closed";
				node.innerEnd = node.end = i = s.size();
				return false;
			}
			text.append(s, i, lt - i);
			i = lt;
			if (Starts("<!--"))
			{
				SkipTo("-->");
				continue;
			}
			if (Starts("<![CDATA["))
			{
				i += 9;
				const size_t e = s.find("]]>", i);
				const size_t stop = e == std::string::npos ? s.size() : e;
				text.append(s, i, stop - i);
				i = e == std::string::npos ? s.size() : e + 3;
				continue;
			}
			if (Starts("<?"))
			{
				SkipTo("?>");
				continue;
			}
			if (Starts("</"))
			{
				node.innerEnd = i;
				SkipTo(">");
				node.end = i;
				break;
			}
			if (i + 1 < s.size() && (std::isalpha((unsigned char)s[i + 1]) || s[i + 1] == '_'))
			{
				node.children.emplace_back();
				if (!Element(node.children.back()))
					return false;
				continue;
			}
			// a lonely '<' in the text
			text += '<';
			++i;
		}
		node.text = XmlUnescape(Trim(text));
		return true;
	}
};

std::string Join(const std::vector<std::string> &items, const char *sep)
{
	std::string out;
	for (const std::string &s : items)
		out += (out.empty() ? "" : sep) + s;
	return out;
}

std::vector<std::wstring> ListFiles(const std::wstring &folder, const wchar_t *mask)
{
	std::vector<std::wstring> out;
	WIN32_FIND_DATAW data;
	HANDLE find = FindFirstFileW((folder + L"\\" + mask).c_str(), &data);
	if (find == INVALID_HANDLE_VALUE)
		return out;
	do
		if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
			out.push_back(folder + L"\\" + data.cFileName);
	while (FindNextFileW(find, &data));
	FindClose(find);
	std::sort(out.begin(), out.end());
	return out;
}

std::vector<std::wstring> ListFolders(const std::wstring &folder)
{
	std::vector<std::wstring> out;
	WIN32_FIND_DATAW data;
	HANDLE find = FindFirstFileW((folder + L"\\*").c_str(), &data);
	if (find == INVALID_HANDLE_VALUE)
		return out;
	do
		if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && data.cFileName[0] != L'.')
			out.push_back(data.cFileName);
	while (FindNextFileW(find, &data));
	FindClose(find);
	std::sort(out.begin(), out.end());
	return out;
}

void ListFilesDeep(const std::wstring &folder, const wchar_t *ext, std::vector<std::wstring> &out, int depth = 0)
{
	if (depth > 12)
		return;
	WIN32_FIND_DATAW data;
	HANDLE find = FindFirstFileW((folder + L"\\*").c_str(), &data);
	if (find == INVALID_HANDLE_VALUE)
		return;
	do
	{
		if (data.cFileName[0] == L'.')
			continue;
		const std::wstring path = folder + L"\\" + data.cFileName;
		if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			ListFilesDeep(path, ext, out, depth + 1);
		else
		{
			const size_t n = wcslen(data.cFileName), e = wcslen(ext);
			if (n > e && _wcsicmp(data.cFileName + n - e, ext) == 0)
				out.push_back(path);
		}
	} while (FindNextFileW(find, &data));
	FindClose(find);
}

std::string Stem(const std::wstring &path)
{
	std::string name = Narrow(ScriptProject::FileName(path));
	const size_t dot = name.rfind('.');
	return dot == std::string::npos ? name : name.substr(0, dot);
}

// The value of a key of a section of an LTX text: the line itself as [start, end) of the value
bool FindLtxValue(const std::string &text, const char *section, const char *key, size_t &valueStart, size_t &valueEnd)
{
	bool inSection = false;
	size_t pos = 0;
	while (pos < text.size())
	{
		size_t eol = text.find('\n', pos);
		if (eol == std::string::npos)
			eol = text.size();
		size_t a = pos;
		while (a < eol && (text[a] == ' ' || text[a] == '\t'))
			++a;
		if (a < eol && text[a] == '[')
		{
			const size_t close = text.find(']', a);
			inSection = close != std::string::npos && close < eol && Lower(text.substr(a + 1, close - a - 1)) == section;
		}
		else if (inSection)
		{
			size_t k = a;
			while (k < eol && IsNameChar(text[k]))
				++k;
			if (Lower(text.substr(a, k - a)) == key)
			{
				size_t eq = text.find('=', k);
				if (eq != std::string::npos && eq < eol)
				{
					size_t comment = text.find(';', eq);
					size_t stop = comment != std::string::npos && comment < eol ? comment : eol;
					while (stop > eq + 1 && std::isspace((unsigned char)text[stop - 1]))
						--stop;
					size_t v = eq + 1;
					while (v < stop && (text[v] == ' ' || text[v] == '\t'))
						++v;
					valueStart = v;
					valueEnd = stop;
					return true;
				}
			}
		}
		pos = eol + 1;
	}
	return false;
}

std::vector<std::string> SplitList(const std::string &value)
{
	std::vector<std::string> out;
	std::string cur;
	for (char c : value)
	{
		if (c == ',' || std::isspace((unsigned char)c))
		{
			if (!cur.empty())
				out.push_back(cur);
			cur.clear();
		}
		else
			cur += c;
	}
	if (!cur.empty())
		out.push_back(cur);
	return out;
}

// Info portions the scripts and the logic of the game use: give_info("x"), has_alife_info("x"), {+x} %-x%
void ScanInfos(const std::string &text, bool ltx, std::set<std::string> &infos)
{
	static const char *calls[] = {"give_info", "disable_info", "has_alife_info", "dont_has_alife_info", "has_info", "dont_has_info"};
	if (!ltx)
	{
		for (const char *call : calls)
		{
			const size_t n = strlen(call);
			for (size_t at = text.find(call); at != std::string::npos; at = text.find(call, at + n))
			{
				if (at > 0 && IsNameChar(text[at - 1]))
					continue;
				size_t k = at + n;
				while (k < text.size() && (text[k] == ' ' || text[k] == '('))
					++k;
				if (k >= text.size() || (text[k] != '"' && text[k] != '\''))
					continue;
				const char q = text[k];
				const size_t e = text.find(q, k + 1);
				if (e == std::string::npos || e - k > 120)
					continue;
				const std::string id = text.substr(k + 1, e - k - 1);
				bool ok = !id.empty();
				for (char c : id)
					ok &= IsNameChar(c);
				if (ok)
					infos.insert(id);
			}
		}
		return;
	}
	// the conditions {...} and the effects %...% of the logic
	for (size_t i = 0; i < text.size(); ++i)
	{
		const char open = text[i];
		if (open != '{' && open != '%')
			continue;
		const char close = open == '{' ? '}' : '%';
		const size_t e = text.find(close, i + 1);
		const size_t nl = text.find('\n', i + 1);
		if (e == std::string::npos || (nl != std::string::npos && nl < e))
			continue;
		for (size_t k = i + 1; k < e; ++k)
			if ((text[k] == '+' || text[k] == '-') && (k == i + 1 || std::isspace((unsigned char)text[k - 1]) || text[k - 1] == ','))
			{
				size_t m = k + 1;
				while (m < e && IsNameChar(text[m]))
					++m;
				if (m > k + 1 && !std::isdigit((unsigned char)text[k + 1]))
					infos.insert(text.substr(k + 1, m - k - 1));
				k = m;
			}
		i = e;
	}
}

Phrase ReadPhrase(const XmlNode &node, const std::string &source)
{
	Phrase p;
	if (const char *id = node.Attr("id"))
		p.id = id;
	{
		// <phrase id="1">  <!-- ... --> : the comment stays with the phrase
		size_t i = node.innerStart;
		while (i < source.size() && (source[i] == ' ' || source[i] == '\t'))
			++i;
		if (source.compare(i, 4, "<!--") == 0)
		{
			const size_t close = source.find("-->", i);
			const size_t eol = source.find('\n', i);
			if (close != std::string::npos && (eol == std::string::npos || close < eol))
				p.comment = source.substr(i, close + 3 - i);
		}
	}
	bool hasText = false;
	for (const XmlNode &c : node.children)
	{
		if (c.tag == "text" && !hasText)
		{
			p.text = c.text;
			hasText = true;
		}
		else if (c.tag == "script_text")
			p.scriptText = c.text;
		else if (c.tag == "next")
			p.next.push_back(c.text);
		else if (c.tag == "precondition")
			p.preconditions.push_back(c.text);
		else if (c.tag == "has_info")
			p.hasInfo.push_back(c.text);
		else if (c.tag == "dont_has_info")
			p.dontHasInfo.push_back(c.text);
		else if (c.tag == "action")
			p.actions.push_back(c.text);
		else if (c.tag == "give_info")
			p.giveInfo.push_back(c.text);
		else if (c.tag == "disable_info")
			p.disableInfo.push_back(c.text);
		else if (c.tag == "is_final")
			p.isFinal = c.text.empty() || c.text == "1" || Lower(c.text) == "true";
		else
			p.extra.push_back(source.substr(c.start, c.end - c.start));
	}
	return p;
}

std::unique_ptr<Dialog> ReadDialog(const XmlNode &node, const std::string &source, int file)
{
	std::unique_ptr<Dialog> d(new Dialog());
	if (const char *id = node.Attr("id"))
		d->id = id;
	if (const char *priority = node.Attr("priority"))
		d->priority = priority;
	d->file = file;
	d->start = node.start;
	d->end = node.end;
	d->line = node.line;
	for (const XmlNode &c : node.children)
	{
		if (c.tag == "precondition")
			d->preconditions.push_back(c.text);
		else if (c.tag == "has_info")
			d->hasInfo.push_back(c.text);
		else if (c.tag == "dont_has_info")
			d->dontHasInfo.push_back(c.text);
		else if (c.tag == "init_func")
			d->initFunc = c.text;
		else if (c.tag == "phrase_list")
		{
			for (const XmlNode &p : c.children)
				if (p.tag == "phrase")
					d->phrases.push_back(ReadPhrase(p, source));
		}
		else
			d->extra.push_back(source.substr(c.start, c.end - c.start));
	}
	return d;
}

// The node of the root element (game_dialogs, string_table) or null
const XmlNode *RootElement(const XmlNode &doc, const char *tag)
{
	for (const XmlNode &c : doc.children)
		if (c.tag == tag)
			return &c;
	return nullptr;
}

void ReadStrings(const XmlNode &table, int file, std::unordered_map<std::string, StringEntry> &strings)
{
	for (const XmlNode &s : table.children)
	{
		if (s.tag != "string")
			continue;
		const char *id = s.Attr("id");
		if (!id)
			continue;
		StringEntry e;
		e.file = file;
		e.start = s.start;
		e.end = s.end;
		e.line = s.line;
		if (const XmlNode *t = s.Child("text"))
		{
			e.text = t->text;
			e.innerStart = t->innerStart;
			e.innerEnd = t->innerEnd;
			e.hasText = true;
		}
		strings[id] = e; // the later file wins, as in the engine
	}
}

bool ForceUtf8(const std::string &source)
{
	const size_t decl = source.find("<?xml");
	if (decl == std::string::npos || decl > 16)
		return false;
	const size_t end = source.find("?>", decl);
	const std::string head = Lower(source.substr(decl, end == std::string::npos ? 80 : end - decl));
	return head.find("utf-8") != std::string::npos || head.find("utf8") != std::string::npos;
}

bool ReadXmlFile(const std::wstring &path, std::string &source, ScriptProject::Encoding &encoding)
{
	if (!ScriptProject::ReadText(path, source, encoding))
		return false;
	if (ForceUtf8(source))
		encoding.utf8 = true;
	return true;
}

std::string NewLine(const ScriptProject::Encoding &e) { return e.crlf ? "\r\n" : "\n"; }

// The whitespace before a position on its line
std::string IndentBefore(const std::string &s, size_t pos)
{
	size_t a = pos;
	while (a > 0 && (s[a - 1] == ' ' || s[a - 1] == '\t'))
		--a;
	return (a == 0 || s[a - 1] == '\n') ? s.substr(a, pos - a) : std::string();
}

struct Edit
{
	size_t start, end;
	std::string text;
};

void Apply(std::string &s, std::vector<Edit> &edits)
{
	std::sort(edits.begin(), edits.end(), [](const Edit &a, const Edit &b) { return a.start > b.start; });
	for (const Edit &e : edits)
		s.replace(e.start, e.end - e.start, e.text);
}

// A removed element takes its line along when it is alone there
void WholeLines(const std::string &s, size_t &start, size_t &end)
{
	size_t a = start;
	while (a > 0 && (s[a - 1] == ' ' || s[a - 1] == '\t'))
		--a;
	size_t b = end;
	while (b < s.size() && (s[b] == ' ' || s[b] == '\t'))
		++b;
	if ((a == 0 || s[a - 1] == '\n') && (b == s.size() || s[b] == '\r' || s[b] == '\n'))
	{
		if (b < s.size() && s[b] == '\r')
			++b;
		if (b < s.size() && s[b] == '\n')
			++b;
		start = a;
		end = b;
		// a blank line on both sides: one of them goes too, so removing what was added leaves the file as it was
		const auto blankAt = [&](size_t from, size_t &past) {
			size_t i = from;
			while (i < s.size() && (s[i] == ' ' || s[i] == '\t'))
				++i;
			if (i < s.size() && s[i] == '\r')
				++i;
			if (i < s.size() && s[i] == '\n')
			{
				past = i + 1;
				return true;
			}
			return false;
		};
		size_t prev = a;
		if (prev > 0)
		{
			--prev; // the \n ending the line before
			if (prev > 0 && s[prev - 1] == '\r')
				--prev;
			while (prev > 0 && s[prev - 1] != '\n')
				--prev;
		}
		size_t past = 0, unused = 0;
		if (a > 0 && blankAt(prev, unused) && blankAt(b, past))
			end = past;
	}
}

// Where to put new elements: at the start of the line of the closing tag of the root
size_t InsertPoint(const std::string &s, const char *closeTag)
{
	const size_t at = s.rfind(closeTag);
	if (at == std::string::npos)
		return s.size();
	size_t a = at;
	while (a > 0 && (s[a - 1] == ' ' || s[a - 1] == '\t'))
		--a;
	return a;
}

bool IsIdLike(const std::string &s)
{
	if (s.empty())
		return false;
	for (char c : s)
		if (!IsNameChar(c))
			return false;
	return true;
}
} // namespace

// ================================================================ XML

const char *XmlNode::Attr(const char *name) const
{
	for (const auto &a : attrs)
		if (a.first == name)
			return a.second.c_str();
	return nullptr;
}

const XmlNode *XmlNode::Child(const char *name) const
{
	for (const XmlNode &c : children)
		if (c.tag == name)
			return &c;
	return nullptr;
}

bool ParseXml(const std::string &text, XmlNode &root, std::string *error)
{
	XmlReader r(text);
	root = XmlNode();
	root.end = text.size();
	for (;;)
	{
		r.SkipMisc(true);
		if (r.i >= text.size())
			break;
		root.children.emplace_back();
		if (!r.Element(root.children.back()))
		{
			if (error)
				*error = r.error + " (line " + std::to_string(r.LineAt(r.i) + 1) + ")";
			return false;
		}
	}
	return true;
}

std::string XmlEscape(const std::string &text)
{
	std::string out;
	out.reserve(text.size());
	for (char c : text)
		switch (c)
		{
		case '&':
			out += "&amp;";
			break;
		case '<':
			out += "&lt;";
			break;
		case '>':
			out += "&gt;";
			break;
		default:
			out += c;
		}
	return out;
}

std::string XmlUnescape(const std::string &text)
{
	if (text.find('&') == std::string::npos)
		return text;
	std::string out;
	out.reserve(text.size());
	for (size_t i = 0; i < text.size(); ++i)
	{
		if (text[i] == '&')
		{
			static const struct
			{
				const char *entity;
				char c;
			} known[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
			bool done = false;
			for (const auto &k : known)
				if (text.compare(i, strlen(k.entity), k.entity) == 0)
				{
					out += k.c;
					i += strlen(k.entity) - 1;
					done = true;
					break;
				}
			if (done)
				continue;
		}
		out += text[i];
	}
	return out;
}

// ================================================================ dialogs

Phrase *Dialog::Find(const std::string &id)
{
	for (Phrase &p : phrases)
		if (p.id == id)
			return &p;
	return nullptr;
}

const Phrase *Dialog::Find(const std::string &id) const
{
	for (const Phrase &p : phrases)
		if (p.id == id)
			return &p;
	return nullptr;
}

std::string Dialog::NewPhraseId() const
{
	int top = -1;
	for (const Phrase &p : phrases)
	{
		char *end = nullptr;
		const long n = strtol(p.id.c_str(), &end, 10);
		if (end && *end == 0 && !p.id.empty())
			top = std::max(top, int(n));
	}
	for (int n = top + 1;; ++n)
		if (!Find(std::to_string(n)))
			return std::to_string(n);
}

std::string WriteDialog(const Dialog &d, const std::string &indent, const std::string &nl)
{
	const std::string i1 = indent + "\t", i2 = i1 + "\t", i3 = i2 + "\t";
	std::string out = "<dialog id=\"" + XmlEscape(d.id) + "\"";
	if (!d.priority.empty())
		out += " priority=\"" + XmlEscape(d.priority) + "\"";
	out += ">" + nl;
	const auto list = [&](const std::string &ind, const char *tag, const std::vector<std::string> &items) {
		for (const std::string &v : items)
			out += ind + "<" + tag + ">" + XmlEscape(v) + "</" + tag + ">" + nl;
	};
	list(i1, "precondition", d.preconditions);
	list(i1, "has_info", d.hasInfo);
	list(i1, "dont_has_info", d.dontHasInfo);
	if (!d.initFunc.empty())
		out += i1 + "<init_func>" + XmlEscape(d.initFunc) + "</init_func>" + nl;
	for (const std::string &x : d.extra)
		out += i1 + x + nl;
	out += i1 + "<phrase_list>" + nl;
	for (const Phrase &p : d.phrases)
	{
		out += i2 + "<phrase id=\"" + XmlEscape(p.id) + "\">";
		if (!p.comment.empty())
			out += "  " + p.comment;
		out += nl;
		if (!p.text.empty())
			out += i3 + "<text>" + XmlEscape(p.text) + "</text>" + nl;
		if (!p.scriptText.empty())
			out += i3 + "<script_text>" + XmlEscape(p.scriptText) + "</script_text>" + nl;
		list(i3, "precondition", p.preconditions);
		list(i3, "has_info", p.hasInfo);
		list(i3, "dont_has_info", p.dontHasInfo);
		list(i3, "next", p.next);
		list(i3, "action", p.actions);
		list(i3, "give_info", p.giveInfo);
		list(i3, "disable_info", p.disableInfo);
		if (p.isFinal)
			out += i3 + "<is_final>1</is_final>" + nl;
		for (const std::string &x : p.extra)
			out += i3 + x + nl;
		out += i2 + "</phrase>" + nl;
	}
	out += i1 + "</phrase_list>" + nl;
	out += indent + "</dialog>";
	return out;
}

void Speakers(const Dialog &d, std::map<std::string, ESpeaker> &out)
{
	out.clear();
	for (const Phrase &p : d.phrases)
		out[p.id] = kUnreached;
	if (!d.Find("0"))
		return;
	std::map<std::string, int> seen; // bit 1: actor, bit 2: npc
	std::deque<std::pair<std::string, int>> queue;
	queue.push_back(std::make_pair(std::string("0"), d.npcFirst ? 1 : 0));
	while (!queue.empty())
	{
		const std::string id = queue.front().first;
		const int side = queue.front().second;
		queue.pop_front();
		int &bits = seen[id];
		if (bits & (1 << side))
			continue;
		bits |= 1 << side;
		if (const Phrase *p = d.Find(id))
			for (const std::string &n : p->next)
				queue.push_back(std::make_pair(n, side ^ 1));
	}
	for (auto &s : seen)
		if (out.count(s.first))
			out[s.first] = s.second == 3 ? kBoth : s.second == 1 ? kActor : kNpc;
}

void Check(const Project &project, const Dialog &d, const ScriptProject::Index *scripts, std::vector<Problem> &out)
{
	const auto problem = [&](const std::string &phrase, const std::string &message, bool error) {
		Problem p;
		p.dialog = d.id;
		p.phrase = phrase;
		p.message = message;
		p.error = error;
		out.push_back(p);
	};
	if (d.id.empty())
		problem("", "The dialog has no id", true);
	{
		int same = 0;
		for (const auto &other : project.dialogs)
			if (!other->deleted && other->id == d.id)
				++same;
		if (same > 1)
			problem("", "Another dialog has the same id: the game keeps only one of them", true);
	}
	// a dialog of the init function alone: its phrases are made by the script
	if (!d.Find("0") && !(d.phrases.empty() && !d.initFunc.empty()))
		problem("", "There is no phrase 0: the dialog starts with it", true);
	std::set<std::string> ids;
	for (const Phrase &p : d.phrases)
		if (!ids.insert(p.id).second)
			problem(p.id, "Two phrases have the id " + p.id, true);

	const auto function = [&](const std::string &phrase, const std::string &name, const char *what) {
		const size_t dot = name.rfind('.');
		if (dot == std::string::npos || dot == 0 || dot + 1 == name.size())
		{
			problem(phrase, std::string(what) + " '" + name + "' should be written as script.function", false);
			return;
		}
		if (!scripts)
			return;
		const std::string module = name.substr(0, dot), func = name.substr(dot + 1);
		if (module.find('.') != std::string::npos)
			return; // a.b.c: a table of a script, not checked
		const ScriptProject::File *file = scripts->FindModule(module);
		if (!file)
			problem(phrase, std::string(what) + " '" + name + "': there is no script " + module + ".script", false);
		else if (!file->globals.count(func))
			problem(phrase, std::string(what) + " '" + name + "': " + module + ".script has no function " + func, false);
	};
	for (const std::string &f : d.preconditions)
		function("", f, "The condition");
	if (!d.initFunc.empty())
		function("", d.initFunc, "The init function");

	std::map<std::string, ESpeaker> speakers;
	Speakers(d, speakers);
	for (const Phrase &p : d.phrases)
	{
		for (const std::string &n : p.next)
			if (!d.Find(n))
				problem(p.id, "Goes to phrase " + n + ", which is not in the dialog", true);
		const ESpeaker side = speakers[p.id];
		if (side == kUnreached && d.Find("0"))
			problem(p.id, "No way leads to this phrase from phrase 0", false);
		else if (side == kBoth)
			problem(p.id, "One way brings it on the turn of one side, another way on the turn of the other side", false);
		if (p.text.empty() && p.scriptText.empty())
			problem(p.id, "The phrase has no text", false);
		else if (!p.text.empty() && IsIdLike(p.text) && !project.Text(p.text))
			problem(p.id, "No text '" + p.text + "' in the language " + project.language, false);
		for (const std::string &f : p.preconditions)
			function(p.id, f, "The condition");
		for (const std::string &f : p.actions)
			function(p.id, f, "The action");
		if (!p.scriptText.empty())
			function(p.id, p.scriptText, "The script text");
	}
}

// ================================================================ the project

Dialog *Project::FindDialog(const std::string &id)
{
	for (auto &d : dialogs)
		if (!d->deleted && d->id == id)
			return d.get();
	return nullptr;
}

const Dialog *Project::FindDialog(const std::string &id) const
{
	for (auto &d : dialogs)
		if (!d->deleted && d->id == id)
			return d.get();
	return nullptr;
}

const std::string *Project::Text(const std::string &id) const
{
	auto it = strings.find(id);
	return it == strings.end() ? nullptr : &it->second.text;
}

std::string Project::PhraseText(const Phrase &phrase, bool *found) const
{
	if (const std::string *t = phrase.text.empty() ? nullptr : Text(phrase.text))
	{
		if (found)
			*found = true;
		return *t;
	}
	if (found)
		*found = false;
	return phrase.text;
}

std::string Project::UniqueStringId(const std::string &wanted) const
{
	if (!strings.count(wanted))
		return wanted;
	for (int n = 2;; ++n)
	{
		const std::string id = wanted + "_" + std::to_string(n);
		if (!strings.count(id))
			return id;
	}
}

std::string Project::UniqueDialogId(const std::string &wanted) const
{
	if (!FindDialog(wanted))
		return wanted;
	for (int n = 2;; ++n)
	{
		const std::string id = wanted + "_" + std::to_string(n);
		if (!FindDialog(id))
			return id;
	}
}

int Project::TextFileFor(int dialogFile)
{
	const std::string name = dialogFile >= 0 && dialogFile < int(files.size()) ? files[dialogFile].name : std::string("dialogs");
	const std::string wanted = Lower("st_" + name);
	for (size_t i = 0; i < stringFiles.size(); ++i)
		if (Lower(stringFiles[i].name) == wanted)
			return int(i);
	// where the most of the texts of this file are
	std::map<int, int> votes;
	for (const auto &d : dialogs)
		if (d->file == dialogFile)
			for (const Phrase &p : d->phrases)
			{
				auto it = strings.find(p.text);
				if (it != strings.end() && it->second.file >= 0)
					++votes[it->second.file];
			}
	int best = -1, count = 0;
	for (const auto &v : votes)
		if (v.second > count)
			best = v.first, count = v.second;
	if (best >= 0)
		return best;
	// a new file of texts
	StringFile f;
	f.name = "st_" + name;
	f.path = root + L"\\text\\" + Widen(language) + L"\\" + Widen(f.name) + L".xml";
	f.created = true;
	f.encoding.crlf = true;
	f.encoding.utf8 = false;
	f.source = "<?xml version=\"1.0\" encoding=\"windows-1251\"?>\r\n<string_table>\r\n</string_table>\r\n";
	stringFiles.push_back(f);
	return int(stringFiles.size()) - 1;
}

void Project::SetText(const std::string &id, const std::string &text, int dialogFile)
{
	if (id.empty())
		return;
	auto it = strings.find(id);
	if (it != strings.end())
	{
		if (it->second.text == text)
			return;
		it->second.text = text;
		if (!it->second.added)
			it->second.modified = true;
		return;
	}
	StringEntry e;
	e.text = text;
	e.file = TextFileFor(dialogFile);
	e.added = true;
	strings[id] = e;
}

Project::StringState Project::GetString(const std::string &id) const
{
	StringState s;
	auto it = strings.find(id);
	if (it != strings.end())
	{
		s.exists = true;
		s.text = it->second.text;
	}
	return s;
}

void Project::RestoreString(const std::string &id, const StringState &state, int dialogFile)
{
	if (id.empty())
		return;
	auto it = strings.find(id);
	if (!state.exists)
	{
		if (it != strings.end() && it->second.added)
			strings.erase(it);
		return;
	}
	SetText(id, state.text, dialogFile);
}

int Project::AddFile(const std::string &name)
{
	DialogFile f;
	f.name = name;
	f.path = root + L"\\gameplay\\" + Widen(name) + L".xml";
	f.encoding.crlf = true;
	f.encoding.utf8 = false;
	f.source = "<?xml version=\"1.0\" encoding=\"windows-1251\"?>\r\n<game_dialogs>\r\n</game_dialogs>\r\n";
	f.listed = false;
	files.push_back(f);
	return int(files.size()) - 1;
}

bool Project::AnyModified() const
{
	for (const auto &d : dialogs)
		if (d->modified || d->added || d->deleted)
			return true;
	for (const auto &s : strings)
		if (s.second.added || s.second.modified)
			return true;
	return false;
}

bool Project::SaveDialogFile(int index, std::string &error)
{
	DialogFile &f = files[index];
	bool touched = !f.listed && !ScriptProject::Exists(f.path);
	std::vector<Edit> edits;
	const std::string nl = NewLine(f.encoding);
	const size_t insert = InsertPoint(f.source, "</game_dialogs>");
	std::string appended;
	for (const auto &d : dialogs)
	{
		if (d->file != index)
			continue;
		if (d->added && d->deleted)
			continue;
		if (d->deleted)
		{
			size_t a = d->start, b = d->end;
			WholeLines(f.source, a, b);
			edits.push_back(Edit{a, b, std::string()});
			touched = true;
		}
		else if (d->added)
		{
			appended += "\t" + WriteDialog(*d, "\t", nl) + nl + nl;
			touched = true;
		}
		else if (d->modified)
		{
			edits.push_back(Edit{d->start, d->end, WriteDialog(*d, IndentBefore(f.source, d->start), nl)});
			touched = true;
		}
	}
	if (!touched)
		return true;
	if (!appended.empty())
		edits.push_back(Edit{insert, insert, appended});
	std::string text = f.source;
	Apply(text, edits);
	if (!ScriptProject::WriteText(f.path, text, f.encoding))
	{
		error = "Can't write " + Narrow(f.path);
		return false;
	}
	f.source = text;
	// where everything is now
	XmlNode doc;
	ParseXml(text, doc);
	std::map<std::string, const XmlNode *> nodes;
	if (const XmlNode *table = RootElement(doc, "game_dialogs"))
		for (const XmlNode &c : table->children)
			if (c.tag == "dialog" && c.Attr("id"))
				nodes[c.Attr("id")] = &c;
	for (size_t i = 0; i < dialogs.size();)
	{
		Dialog &d = *dialogs[i];
		if (d.file == index && d.deleted)
		{
			dialogs.erase(dialogs.begin() + i);
			continue;
		}
		if (d.file == index)
		{
			auto it = nodes.find(d.id);
			if (it != nodes.end())
			{
				d.start = it->second->start;
				d.end = it->second->end;
				d.line = it->second->line;
			}
			d.added = d.modified = false;
		}
		++i;
	}
	return true;
}

bool Project::SaveStringFile(int index, std::string &error)
{
	StringFile &f = stringFiles[index];
	bool touched = f.created;
	std::vector<Edit> edits;
	const std::string nl = NewLine(f.encoding);
	const size_t insert = InsertPoint(f.source, "</string_table>");
	std::string appended;
	std::vector<std::string> ids;
	for (auto &s : strings)
	{
		StringEntry &e = s.second;
		if (e.file != index || !(e.added || e.modified))
			continue;
		touched = true;
		const std::string element =
			"<string id=\"" + XmlEscape(s.first) + "\">" + nl + "\t\t<text>" + XmlEscape(e.text) + "</text>" + nl + "\t</string>";
		if (e.added)
		{
			ids.push_back(s.first);
			continue;
		}
		if (e.hasText)
			edits.push_back(Edit{e.innerStart, e.innerEnd, XmlEscape(e.text)});
		else
			edits.push_back(Edit{e.start, e.end, element});
	}
	if (!touched)
		return true;
	std::sort(ids.begin(), ids.end());
	for (const std::string &id : ids)
		appended += "\t<string id=\"" + XmlEscape(id) + "\">" + nl + "\t\t<text>" + XmlEscape(strings[id].text) + "</text>" + nl + "\t</string>" + nl;
	if (!appended.empty())
		edits.push_back(Edit{insert, insert, appended});
	std::string text = f.source;
	Apply(text, edits);
	if (f.created)
		CreateDirectoryW(ScriptProject::Folder(f.path).c_str(), nullptr);
	if (!ScriptProject::WriteText(f.path, text, f.encoding))
	{
		error = "Can't write " + Narrow(f.path);
		return false;
	}
	f.source = text;
	f.created = false;
	XmlNode doc;
	ParseXml(text, doc);
	if (const XmlNode *table = RootElement(doc, "string_table"))
	{
		std::unordered_map<std::string, StringEntry> fresh;
		ReadStrings(*table, index, fresh);
		for (auto &s : fresh)
		{
			auto it = strings.find(s.first);
			if (it != strings.end() && it->second.file == index)
				it->second = s.second;
		}
	}
	return true;
}

// New files of dialogs go to [dialogs] files of system.ltx, new files of texts to [string_table] files of
// localization.ltx when it lists them (the engines which read every file of the folder have no such list)
bool Project::ListNewFiles(std::string &error)
{
	std::vector<std::string> names;
	for (DialogFile &f : files)
		if (!f.listed && ScriptProject::Exists(f.path))
			names.push_back(f.name);
	if (names.empty())
		return true;
	const std::wstring path = root + L"\\system.ltx";
	std::string text;
	ScriptProject::Encoding encoding;
	if (!ScriptProject::ReadText(path, text, encoding))
	{
		error = "Can't read system.ltx to list the new files of dialogs";
		return false;
	}
	size_t a = 0, b = 0;
	if (!FindLtxValue(text, "dialogs", "files", a, b))
	{
		error = "system.ltx has no [dialogs] files = ...: add " + Join(names, ", ") + " there";
		return false;
	}
	std::string value = text.substr(a, b - a);
	const std::vector<std::string> have = SplitList(value);
	for (const std::string &n : names)
		if (std::find(have.begin(), have.end(), n) == have.end())
			value += (value.empty() ? "" : ", ") + n;
	text.replace(a, b - a, value);
	if (!ScriptProject::WriteText(path, text, encoding))
	{
		error = "Can't write system.ltx";
		return false;
	}
	for (DialogFile &f : files)
		f.listed = true;
	return true;
}

bool Project::Save(std::string &error)
{
	std::vector<bool> createdTexts;
	for (const StringFile &f : stringFiles)
		createdTexts.push_back(f.created);
	for (size_t i = 0; i < files.size(); ++i)
		if (!SaveDialogFile(int(i), error))
			return false;
	for (size_t i = 0; i < stringFiles.size(); ++i)
		if (!SaveStringFile(int(i), error))
			return false;
	// the new files of texts in localization.ltx, when it has a list
	std::vector<std::string> newTexts;
	for (size_t i = 0; i < stringFiles.size(); ++i)
		if (createdTexts[i])
			newTexts.push_back(stringFiles[i].name);
	if (!newTexts.empty())
	{
		const std::wstring path = root + L"\\localization.ltx";
		std::string text;
		ScriptProject::Encoding encoding;
		size_t a = 0, b = 0;
		if (ScriptProject::ReadText(path, text, encoding) && FindLtxValue(text, "string_table", "files", a, b))
		{
			std::string value = text.substr(a, b - a);
			for (const std::string &n : newTexts)
				value += (value.empty() ? "" : ", ") + n;
			text.replace(a, b - a, value);
			ScriptProject::WriteText(path, text, encoding);
		}
	}
	return ListNewFiles(error);
}

// ================================================================ loading

std::unique_ptr<Project> Load(const std::wstring &rootIn, const std::string &languageIn)
{
	std::unique_ptr<Project> p(new Project());
	std::wstring root = rootIn;
	while (!root.empty() && (root.back() == L'\\' || root.back() == L'/'))
		root.pop_back();
	p->root = root;
	const std::wstring scripts = ScriptProject::Folder(root) + L"\\scripts";
	p->scriptsFolder = ScriptProject::Exists(scripts) ? scripts : std::wstring();

	// ---- the language
	std::string ltx;
	ScriptProject::Encoding encoding;
	for (const std::wstring &l : ListFolders(root + L"\\text"))
		p->languages.push_back(Narrow(l));
	std::string language = languageIn;
	if (language.empty() && ScriptProject::ReadText(root + L"\\localization.ltx", ltx, encoding))
	{
		size_t a = 0, b = 0;
		if (FindLtxValue(ltx, "string_table", "language", a, b))
			language = ltx.substr(a, b - a);
	}
	if (language.empty() || std::find(p->languages.begin(), p->languages.end(), language) == p->languages.end())
		language = p->languages.empty() ? std::string("rus") : (std::find(p->languages.begin(), p->languages.end(), "rus") != p->languages.end() ? "rus" : p->languages.front());
	p->language = language;

	// ---- the files of dialogs: as system.ltx lists them, then the others of the folder
	const std::wstring gameplay = root + L"\\gameplay";
	std::vector<std::string> listed;
	if (ScriptProject::ReadText(root + L"\\system.ltx", ltx, encoding))
	{
		size_t a = 0, b = 0;
		if (FindLtxValue(ltx, "dialogs", "files", a, b))
			listed = SplitList(ltx.substr(a, b - a));
	}
	std::vector<std::pair<std::wstring, bool>> dialogFiles;
	std::set<std::string> seen;
	for (const std::string &name : listed)
	{
		const std::wstring path = gameplay + L"\\" + Widen(name) + L".xml";
		if (ScriptProject::Exists(path) && seen.insert(Lower(name)).second)
			dialogFiles.push_back(std::make_pair(path, true));
		else if (!ScriptProject::Exists(path))
			p->warnings.push_back("system.ltx lists " + name + ".xml, which is not in gameplay");
	}
	for (const std::wstring &path : ListFiles(gameplay, L"dialog*.xml"))
		if (seen.insert(Lower(Stem(path))).second)
			dialogFiles.push_back(std::make_pair(path, listed.empty()));
	for (const auto &df : dialogFiles)
	{
		DialogFile f;
		f.path = df.first;
		f.name = Stem(df.first);
		f.listed = df.second;
		if (!ReadXmlFile(f.path, f.source, f.encoding))
			continue;
		const int index = int(p->files.size());
		XmlNode doc;
		std::string error;
		if (!ParseXml(f.source, doc, &error))
			p->warnings.push_back(f.name + ".xml: " + error);
		if (const XmlNode *table = RootElement(doc, "game_dialogs"))
			for (const XmlNode &c : table->children)
				if (c.tag == "dialog")
				{
					std::unique_ptr<Dialog> d = ReadDialog(c, f.source, index);
					for (const Phrase &ph : d->phrases)
					{
						for (const std::string &i : ph.hasInfo)
							p->infos.insert(i);
						for (const std::string &i : ph.dontHasInfo)
							p->infos.insert(i);
						for (const std::string &i : ph.giveInfo)
							p->infos.insert(i);
						for (const std::string &i : ph.disableInfo)
							p->infos.insert(i);
					}
					for (const std::string &i : d->hasInfo)
						p->infos.insert(i);
					for (const std::string &i : d->dontHasInfo)
						p->infos.insert(i);
					p->dialogs.push_back(std::move(d));
				}
		p->files.push_back(std::move(f));
	}

	// ---- the texts of the language
	for (const std::wstring &path : ListFiles(root + L"\\text\\" + Widen(language), L"*.xml"))
	{
		StringFile f;
		f.path = path;
		f.name = Stem(path);
		if (!ReadXmlFile(path, f.source, f.encoding))
			continue;
		XmlNode doc;
		ParseXml(f.source, doc);
		const int index = int(p->stringFiles.size());
		if (const XmlNode *table = RootElement(doc, "string_table"))
			ReadStrings(*table, index, p->strings);
		p->stringFiles.push_back(std::move(f));
	}

	// ---- who speaks the dialogs
	std::vector<std::wstring> characterFiles = ListFiles(gameplay, L"character_desc*.xml");
	for (const std::wstring &path : ListFiles(gameplay, L"npc_profile*.xml"))
		characterFiles.push_back(path);
	for (const std::wstring &path : characterFiles)
	{
		std::string source;
		ScriptProject::Encoding e;
		if (!ReadXmlFile(path, source, e))
			continue;
		XmlNode doc;
		ParseXml(source, doc);
		const std::string file = Narrow(ScriptProject::FileName(path));
		std::function<void(const XmlNode &)> walk = [&](const XmlNode &n) {
			if (n.tag == "specific_character")
			{
				CharacterUse use;
				use.character = n.Attr("id") ? n.Attr("id") : "";
				if (const XmlNode *name = n.Child("name"))
					use.name = name->text;
				use.file = file;
				p->characters.insert(use.character);
				for (const XmlNode &c : n.children)
					if (c.tag == "actor_dialog" || c.tag == "start_dialog")
					{
						CharacterUse u = use;
						u.line = c.line;
						u.start = c.tag == "start_dialog";
						p->users[c.text].push_back(u);
					}
				return;
			}
			for (const XmlNode &c : n.children)
				walk(c);
		};
		walk(doc);
	}

	// ---- the info portions: declared, and used by the scripts and the logic
	for (const std::wstring &path : ListFiles(gameplay, L"info*.xml"))
	{
		std::string source;
		ScriptProject::Encoding e;
		if (!ReadXmlFile(path, source, e))
			continue;
		XmlNode doc;
		ParseXml(source, doc);
		for (const XmlNode &top : doc.children)
			for (const XmlNode &c : top.children)
				if (c.tag == "info_portion" && c.Attr("id"))
					p->infos.insert(c.Attr("id"));
	}
	if (!p->scriptsFolder.empty())
	{
		std::vector<std::wstring> files;
		ListFilesDeep(p->scriptsFolder, L".script", files);
		for (const std::wstring &path : files)
		{
			std::string text;
			if (ScriptProject::ReadBytes(path, text))
				ScanInfos(text, false, p->infos);
		}
	}
	{
		std::vector<std::wstring> files;
		ListFilesDeep(root + L"\\scripts", L".ltx", files);
		for (const std::wstring &path : files)
		{
			std::string text;
			if (ScriptProject::ReadBytes(path, text))
				ScanInfos(text, true, p->infos);
		}
	}
	p->infos.erase("");

	// ---- who begins every dialog: the character, when it is its start dialog
	std::set<std::string> started;
	for (const auto &u : p->users)
		for (const CharacterUse &c : u.second)
			if (c.start)
				started.insert(u.first);
	if (!p->scriptsFolder.empty())
	{
		// npc:set_start_dialog("id") in the scripts
		std::vector<std::wstring> files;
		ListFilesDeep(p->scriptsFolder, L".script", files);
		for (const std::wstring &path : files)
		{
			std::string text;
			if (!ScriptProject::ReadBytes(path, text))
				continue;
			for (size_t at = text.find("set_start_dialog"); at != std::string::npos; at = text.find("set_start_dialog", at + 1))
			{
				size_t i = at + 16;
				while (i < text.size() && (text[i] == ' ' || text[i] == '(' || text[i] == '\t'))
					++i;
				if (i >= text.size() || (text[i] != '"' && text[i] != '\''))
					continue;
				const char quote = text[i++];
				const size_t close = text.find(quote, i);
				if (close != std::string::npos && close - i < 200)
					started.insert(text.substr(i, close - i));
			}
		}
	}
	for (auto &d : p->dialogs)
		d->npcFirst = d->npcFirstAuto = started.count(d->id) > 0;
	return p;
}

Loader::~Loader()
{
	if (m_Thread.joinable())
		m_Thread.join();
}

void Loader::Start(const std::wstring &root, const std::string &language)
{
	if (m_Thread.joinable())
		m_Thread.join();
	m_Busy = true;
	m_Thread = std::thread([this, root, language]() {
		std::unique_ptr<Project> project = Load(root, language);
		{
			std::lock_guard<std::mutex> lock(m_Lock);
			m_Ready = std::move(project);
		}
		m_Busy = false;
	});
}

std::unique_ptr<Project> Loader::Take()
{
	if (m_Busy)
		return nullptr;
	std::lock_guard<std::mutex> lock(m_Lock);
	return std::move(m_Ready);
}
} // namespace Dlg
