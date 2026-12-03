#include "stdafx.h"
#include "CodeEditor.h"
#include "../XrEUI/ModernUI.h"
#include <cmath>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <set>

namespace
{
bool IsWordByte(unsigned char c) { return std::isalnum(c) || c == '_' || c >= 0x80; }
bool IsContinuation(unsigned char c) { return (c & 0xC0) == 0x80; }

const std::set<std::string> &LuaKeywords()
{
	static const std::set<std::string> words = {"and", "break", "do", "else", "elseif", "end", "for", "function", "goto", "if", "in", "local",
		"not", "or", "repeat", "return", "then", "until", "while"};
	return words;
}

ImU32 Palette(int color)
{
	static const ImU32 colors[CodeEditor::cCount] = {
		IM_COL32(218, 220, 226, 255), // text
		IM_COL32(224, 108, 150, 255), // keyword
		IM_COL32(181, 206, 168, 255), // number
		IM_COL32(214, 157, 120, 255), // string
		IM_COL32(110, 142, 104, 255), // comment
		IM_COL32(150, 156, 166, 255), // punctuation
		IM_COL32(234, 196, 110, 255), // engine global
		IM_COL32(86, 201, 176, 255),  // engine class
		IM_COL32(226, 208, 150, 255), // engine member
		IM_COL32(130, 178, 255, 255), // script of the project
		IM_COL32(110, 160, 230, 255), // true false nil
		IM_COL32(110, 160, 230, 255), // self
		IM_COL32(120, 124, 134, 255), // nobody reads it
	};
	return colors[color];
}

std::string Lower(std::string s)
{
	for (char &c : s)
		c = char(std::tolower((unsigned char)c));
	return s;
}

void AppendUtf8(std::string &out, unsigned int c)
{
	if (c < 0x80)
		out += char(c);
	else if (c < 0x800)
	{
		out += char(0xC0 | (c >> 6));
		out += char(0x80 | (c & 0x3F));
	}
	else if (c < 0x10000)
	{
		out += char(0xE0 | (c >> 12));
		out += char(0x80 | ((c >> 6) & 0x3F));
		out += char(0x80 | (c & 0x3F));
	}
}
} // namespace

CodeEditor::CodeEditor() { SetText(std::string()); }

bool CodeEditor::IsWord(unsigned char c) const { return IsWordByte(c) || (c && !WordChars.empty() && WordChars.find(char(c)) != std::string::npos); }

// ================================================================ text

void CodeEditor::SetText(const std::string &text)
{
	m_Lines.clear();
	std::string line;
	for (char c : text)
	{
		if (c == '\r')
			continue;
		if (c == '\n')
		{
			m_Lines.push_back(line);
			line.clear();
		}
		else
			line += c;
	}
	m_Lines.push_back(line);
	m_Colors.assign(m_Lines.size(), std::vector<unsigned char>());
	m_State.assign(m_Lines.size() + 1, 0);
	m_Colored = 0;
	m_Cursor = m_Anchor = Coord();
	m_Undo.clear();
	m_UndoAt = 0;
	++m_Version;
	m_SavedVersion = m_Version;
	m_ScrollToCursor = true;
}

std::string CodeEditor::GetText() const
{
	std::string out;
	for (size_t i = 0; i < m_Lines.size(); ++i)
	{
		if (i)
			out += "\r\n";
		out += m_Lines[i];
	}
	return out;
}

CodeEditor::Coord CodeEditor::Clamp(Coord c) const
{
	c.line = std::max(0, std::min(c.line, int(m_Lines.size()) - 1));
	c.col = std::max(0, std::min(c.col, int(m_Lines[c.line].size())));
	while (c.col > 0 && c.col < int(m_Lines[c.line].size()) && IsContinuation(m_Lines[c.line][c.col]))
		--c.col;
	return c;
}

CodeEditor::Coord CodeEditor::Advance(Coord c, const std::string &text) const
{
	for (char ch : text)
	{
		if (ch == '\n')
		{
			++c.line;
			c.col = 0;
		}
		else
			++c.col;
	}
	return c;
}

std::string CodeEditor::Text(Coord a, Coord b) const
{
	if (b < a)
		std::swap(a, b);
	a = Clamp(a);
	b = Clamp(b);
	if (a.line == b.line)
		return m_Lines[a.line].substr(a.col, b.col - a.col);
	std::string out = m_Lines[a.line].substr(a.col);
	for (int l = a.line + 1; l < b.line; ++l)
		out += "\n" + m_Lines[l];
	out += "\n" + m_Lines[b.line].substr(0, b.col);
	return out;
}

void CodeEditor::Apply(Coord a, Coord b, const std::string &text)
{
	if (b < a)
		std::swap(a, b);
	a = Clamp(a);
	b = Clamp(b);
	const std::string head = m_Lines[a.line].substr(0, a.col), tail = m_Lines[b.line].substr(b.col);
	std::vector<std::string> fresh(1, head);
	for (char c : text)
	{
		if (c == '\r')
			continue;
		if (c == '\n')
			fresh.push_back(std::string());
		else
			fresh.back() += c;
	}
	fresh.back() += tail;
	m_Lines.erase(m_Lines.begin() + a.line, m_Lines.begin() + b.line + 1);
	m_Lines.insert(m_Lines.begin() + a.line, fresh.begin(), fresh.end());
	const int removed = b.line - a.line + 1, added = int(fresh.size());
	if (added != removed)
	{
		m_Colors.erase(m_Colors.begin() + a.line, m_Colors.begin() + a.line + removed);
		m_Colors.insert(m_Colors.begin() + a.line, added, std::vector<unsigned char>());
		m_State.erase(m_State.begin() + a.line + 1, m_State.begin() + a.line + 1 + removed);
		m_State.insert(m_State.begin() + a.line + 1, added, 0);
		// markers of errors move with their lines
		for (Marker &m : m_Markers)
			if (m.line > b.line)
				m.line += added - removed;
	}
	Changed(a.line);
}

void CodeEditor::Changed(int line)
{
	m_Colored = std::min(m_Colored, line);
	++m_Version;
}

void CodeEditor::Replace(Coord a, Coord b, const std::string &text, bool merge)
{
	if (b < a)
		std::swap(a, b);
	a = Clamp(a);
	b = Clamp(b);
	Edit e;
	e.start = a;
	e.removed = Text(a, b);
	e.inserted = text;
	e.cursorBefore = m_Cursor;
	e.anchorBefore = m_Anchor;
	Apply(a, b, text);
	m_Cursor = m_Anchor = Advance(a, text);
	e.cursorAfter = m_Cursor;
	e.time = ImGui::GetTime();
	m_Undo.resize(m_UndoAt);
	// letters typed one after another are one step of undo
	if (merge && !m_Undo.empty() && e.removed.empty() && text.find('\n') == std::string::npos && text != " ")
	{
		Edit &last = m_Undo.back();
		if (last.removed.empty() && last.inserted.find('\n') == std::string::npos && Advance(last.start, last.inserted) == a &&
			e.time - last.time < 1.5 && last.inserted.back() != ' ')
		{
			last.inserted += text;
			last.cursorAfter = m_Cursor;
			last.time = e.time;
			m_UndoAt = int(m_Undo.size());
			m_ScrollToCursor = true;
			return;
		}
	}
	m_Undo.push_back(e);
	if (m_Undo.size() > 2000)
		m_Undo.erase(m_Undo.begin());
	m_UndoAt = int(m_Undo.size());
	m_ScrollToCursor = true;
	m_WantedColumn = -1;
}

void CodeEditor::Undo()
{
	if (!m_UndoAt)
		return;
	const Edit &e = m_Undo[--m_UndoAt];
	Apply(e.start, Advance(e.start, e.inserted), e.removed);
	m_Cursor = Clamp(e.cursorBefore);
	m_Anchor = Clamp(e.anchorBefore);
	m_ScrollToCursor = true;
}

void CodeEditor::Redo()
{
	if (m_UndoAt >= int(m_Undo.size()))
		return;
	const Edit &e = m_Undo[m_UndoAt++];
	Apply(e.start, Advance(e.start, e.removed), e.inserted);
	m_Cursor = m_Anchor = Clamp(e.cursorAfter);
	m_ScrollToCursor = true;
}

void CodeEditor::Insert(const std::string &text)
{
	std::string clean;
	for (char c : text)
		if (c != '\r')
			clean += c;
	Replace(m_Anchor, m_Cursor, clean);
}

// ================================================================ cursor

void CodeEditor::SetCursor(Coord c, bool select)
{
	m_Cursor = Clamp(c);
	if (!select)
		m_Anchor = m_Cursor;
	m_ScrollToCursor = true;
	m_BlinkStart = ImGui::GetTime();
}

void CodeEditor::GoToLine(int line, int col)
{
	SetCursor(Coord{line, col});
	m_CenterCursor = true;
	m_WantFocus = true;
}

void CodeEditor::Select(Coord a, Coord b)
{
	m_Anchor = Clamp(a);
	m_Cursor = Clamp(b);
	m_ScrollToCursor = true;
}

void CodeEditor::SelectAll() { Select(Coord{0, 0}, Coord{int(m_Lines.size()) - 1, int(m_Lines.back().size())}); }

std::string CodeEditor::Selected() const { return Text(m_Anchor, m_Cursor); }

int CodeEditor::NextChar(int line, int col) const
{
	const std::string &s = m_Lines[line];
	if (col >= int(s.size()))
		return col;
	++col;
	while (col < int(s.size()) && IsContinuation(s[col]))
		++col;
	return col;
}

int CodeEditor::PrevChar(int line, int col) const
{
	const std::string &s = m_Lines[line];
	if (col <= 0)
		return 0;
	--col;
	while (col > 0 && IsContinuation(s[col]))
		--col;
	return col;
}

int CodeEditor::Visual(int line, int col) const
{
	const std::string &s = m_Lines[line];
	int v = 0;
	for (int i = 0; i < col && i < int(s.size()); ++i)
	{
		const unsigned char c = s[i];
		if (c == '\t')
			v = (v / TabSize + 1) * TabSize;
		else if (!IsContinuation(c))
			++v;
	}
	return v;
}

int CodeEditor::ColumnAt(int line, float x) const
{
	const std::string &s = m_Lines[line];
	const float target = x / m_CharWidth;
	int v = 0;
	for (int i = 0; i < int(s.size());)
	{
		const int next = NextChar(line, i);
		const int nv = s[i] == '\t' ? (v / TabSize + 1) * TabSize : v + 1;
		if (target < (v + nv) * 0.5f)
			return i;
		v = nv;
		i = next;
	}
	return int(s.size());
}

CodeEditor::Coord CodeEditor::PositionAt(const ImVec2 &mouse) const
{
	Coord c;
	c.line = int((mouse.y - m_OriginY) / m_LineHeight);
	c.line = std::max(0, std::min(c.line, int(m_Lines.size()) - 1));
	c.col = ColumnAt(c.line, mouse.x - m_OriginX);
	return c;
}

CodeEditor::Coord CodeEditor::WordStart(Coord c) const
{
	const std::string &s = m_Lines[c.line];
	while (c.col > 0 && IsWord(s[c.col - 1]))
		--c.col;
	return c;
}

CodeEditor::Coord CodeEditor::WordEnd(Coord c) const
{
	const std::string &s = m_Lines[c.line];
	while (c.col < int(s.size()) && IsWord(s[c.col]))
		++c.col;
	return c;
}

CodeEditor::Coord CodeEditor::MoveWord(Coord c, int dir) const
{
	const std::string &s = m_Lines[c.line];
	if (dir < 0)
	{
		if (c.col == 0)
			return c.line > 0 ? Coord{c.line - 1, int(m_Lines[c.line - 1].size())} : c;
		while (c.col > 0 && std::isspace((unsigned char)s[c.col - 1]))
			--c.col;
		if (c.col > 0 && IsWord(s[c.col - 1]))
			return WordStart(c);
		while (c.col > 0 && !IsWord(s[c.col - 1]) && !std::isspace((unsigned char)s[c.col - 1]))
			--c.col;
		return c;
	}
	if (c.col >= int(s.size()))
		return c.line + 1 < int(m_Lines.size()) ? Coord{c.line + 1, 0} : c;
	if (IsWord(s[c.col]))
		c = WordEnd(c);
	else if (!std::isspace((unsigned char)s[c.col]))
		while (c.col < int(s.size()) && !IsWord(s[c.col]) && !std::isspace((unsigned char)s[c.col]))
			++c.col;
	while (c.col < int(s.size()) && std::isspace((unsigned char)s[c.col]))
		++c.col;
	return c;
}

std::string CodeEditor::IndentOf(int line) const
{
	const std::string &s = m_Lines[line];
	size_t n = 0;
	while (n < s.size() && (s[n] == ' ' || s[n] == '\t'))
		++n;
	return s.substr(0, n);
}

// ================================================================ editing commands

void CodeEditor::Type(unsigned int ch)
{
	std::string text;
	AppendUtf8(text, ch);
	const std::string &line = m_Lines[m_Cursor.line];
	const char next = m_Cursor.col < int(line.size()) ? line[m_Cursor.col] : 0;
	// typing a closing bracket over the one inserted automatically
	if (!HasSelection() && (ch == ')' || ch == ']' || ch == '}') && next == char(ch))
	{
		SetCursor(Coord{m_Cursor.line, m_Cursor.col + 1});
		return;
	}
	Replace(m_Anchor, m_Cursor, text, true);
	m_Typed = true;
	m_LastTyped = ch < 128 ? char(ch) : 'a';
	// pairs of brackets
	const bool free = !next || std::isspace((unsigned char)next) || next == ')' || next == ']' || next == '}' || next == ',';
	if (free && (ch == '(' || ch == '[' || ch == '{'))
	{
		const Coord at = m_Cursor;
		Apply(at, at, ch == '(' ? ")" : ch == '[' ? "]" : "}");
		m_Undo.back().inserted += ch == '(' ? ")" : ch == '[' ? "]" : "}";
		m_Cursor = m_Anchor = at;
	}
	// "end", "else", "until" alone on the line: one level back
	const std::string &now = m_Lines[m_Cursor.line];
	const std::string indent = IndentOf(m_Cursor.line);
	const std::string word = now.substr(indent.size());
	if (LuaIndent && !indent.empty() && m_Cursor.col == int(now.size()) &&
		(word == "end" || word == "else" || word == "elseif" || word == "until" || word == "}"))
	{
		int prev = m_Cursor.line - 1;
		while (prev >= 0 && m_Lines[prev].find_first_not_of(" \t") == std::string::npos)
			--prev;
		if (prev >= 0)
		{
			const std::string prevIndent = IndentOf(prev);
			std::string p = m_Lines[prev];
			while (!p.empty() && std::isspace((unsigned char)p.back()))
				p.pop_back();
			const auto ends = [&](const char *w) {
				const size_t n = std::strlen(w);
				return p.size() >= n && p.compare(p.size() - n, n, w) == 0 && (p.size() == n || !IsWord(p[p.size() - n - 1]));
			};
			const bool opens = ends("then") || ends("do") || ends("else") || ends("repeat") || ends("{") || (p.find("function") != std::string::npos && ends(")"));
			if (Visual(prev, int(prevIndent.size())) == Visual(m_Cursor.line, int(indent.size())) ||
				(opens && Visual(prev, int(prevIndent.size())) < Visual(m_Cursor.line, int(indent.size()))))
			{
				// remove one level
				int cut = 0;
				if (indent.back() == '\t')
					cut = 1;
				else
					while (cut < TabSize && cut < int(indent.size()) && indent[indent.size() - 1 - cut] == ' ')
						++cut;
				const Coord a{m_Cursor.line, int(indent.size()) - cut}, b{m_Cursor.line, int(indent.size())};
				Replace(a, b, std::string());
				m_Cursor = m_Anchor = Coord{m_Cursor.line, int(m_Lines[m_Cursor.line].size())};
			}
		}
	}
}

void CodeEditor::NewLine()
{
	Coord at = m_Cursor < m_Anchor ? m_Cursor : m_Anchor;
	std::string indent = IndentOf(at.line);
	if (int(indent.size()) > at.col)
		indent.resize(at.col);
	std::string before = m_Lines[at.line].substr(0, at.col);
	while (!before.empty() && std::isspace((unsigned char)before.back()))
		before.pop_back();
	const auto ends = [&](const char *w) {
		const size_t n = std::strlen(w);
		return before.size() >= n && before.compare(before.size() - n, n, w) == 0 && (before.size() == n || !IsWord(before[before.size() - n - 1]));
	};
	const bool opens = LuaIndent && (ends("then") || ends("do") || ends("else") || ends("repeat") || ends("{") || ends("(") ||
										(before.find("function") != std::string::npos && ends(")")));
	const std::string level = InsertSpaces ? std::string(TabSize, ' ') : std::string("\t");
	const std::string &line = m_Lines[at.line];
	const char next = at.col < int(line.size()) ? line[at.col] : 0;
	if (opens && (next == '}' || next == ')'))
	{
		// between brackets: the closing one goes to its own line
		Replace(m_Anchor, m_Cursor, "\n" + indent + level + "\n" + indent);
		SetCursor(Coord{at.line + 1, int(indent.size() + level.size())});
		return;
	}
	Replace(m_Anchor, m_Cursor, "\n" + indent + (opens ? level : std::string()));
}

void CodeEditor::Backspace(bool word)
{
	if (HasSelection())
	{
		Replace(m_Anchor, m_Cursor, std::string());
		return;
	}
	Coord from = m_Cursor;
	if (word)
		from = MoveWord(m_Cursor, -1);
	else if (m_Cursor.col > 0)
	{
		const std::string &s = m_Lines[m_Cursor.line];
		// a pair of brackets goes together
		const char prev = s[m_Cursor.col - 1], next = m_Cursor.col < int(s.size()) ? s[m_Cursor.col] : 0;
		if ((prev == '(' && next == ')') || (prev == '[' && next == ']') || (prev == '{' && next == '}'))
		{
			Replace(Coord{m_Cursor.line, m_Cursor.col - 1}, Coord{m_Cursor.line, m_Cursor.col + 1}, std::string());
			return;
		}
		from.col = PrevChar(m_Cursor.line, m_Cursor.col);
	}
	else if (m_Cursor.line > 0)
		from = Coord{m_Cursor.line - 1, int(m_Lines[m_Cursor.line - 1].size())};
	Replace(from, m_Cursor, std::string());
}

void CodeEditor::Delete(bool word)
{
	if (HasSelection())
	{
		Replace(m_Anchor, m_Cursor, std::string());
		return;
	}
	Coord to = m_Cursor;
	if (word)
		to = MoveWord(m_Cursor, 1);
	else if (m_Cursor.col < int(m_Lines[m_Cursor.line].size()))
		to.col = NextChar(m_Cursor.line, m_Cursor.col);
	else if (m_Cursor.line + 1 < int(m_Lines.size()))
		to = Coord{m_Cursor.line + 1, 0};
	Replace(m_Cursor, to, std::string());
}

void CodeEditor::Copy()
{
	if (HasSelection())
		ImGui::SetClipboardText(Selected().c_str());
	else
		ImGui::SetClipboardText((m_Lines[m_Cursor.line] + "\n").c_str());
}

void CodeEditor::Cut()
{
	if (!HasSelection())
	{
		ImGui::SetClipboardText((m_Lines[m_Cursor.line] + "\n").c_str());
		DeleteLine();
		return;
	}
	Copy();
	Replace(m_Anchor, m_Cursor, std::string());
}

void CodeEditor::Paste()
{
	const char *text = ImGui::GetClipboardText();
	if (text && *text)
		Insert(text);
}

void CodeEditor::ToggleComment()
{
	const Coord a = std::min(m_Anchor, m_Cursor), b = std::max(m_Anchor, m_Cursor);
	const int first = a.line, last = (b.col == 0 && b.line > a.line) ? b.line - 1 : b.line;
	bool all = true;
	size_t minIndent = std::string::npos;
	for (int l = first; l <= last; ++l)
	{
		const std::string &s = m_Lines[l];
		const size_t n = s.find_first_not_of(" \t");
		if (n == std::string::npos)
			continue;
		minIndent = std::min(minIndent, n);
		if (s.compare(n, CommentPrefix.size(), CommentPrefix) != 0)
			all = false;
	}
	if (minIndent == std::string::npos)
		return;
	std::string block;
	for (int l = first; l <= last; ++l)
	{
		std::string s = m_Lines[l];
		const size_t n = s.find_first_not_of(" \t");
		if (n != std::string::npos)
		{
			if (all)
				s.erase(n, s.compare(n, CommentPrefix.size() + 1, CommentPrefix + " ") == 0 ? CommentPrefix.size() + 1 : CommentPrefix.size());
			else
				s.insert(minIndent, CommentPrefix + " ");
		}
		block += (l > first ? "\n" : "") + s;
	}
	Replace(Coord{first, 0}, Coord{last, int(m_Lines[last].size())}, block);
	Select(Coord{first, 0}, Coord{last, int(m_Lines[last].size())});
}

void CodeEditor::DuplicateLine()
{
	if (HasSelection())
	{
		const std::string text = Selected();
		const Coord end = std::max(m_Anchor, m_Cursor);
		Replace(end, end, text);
		return;
	}
	const Coord keep = m_Cursor;
	const std::string line = m_Lines[m_Cursor.line];
	Replace(Coord{keep.line, int(line.size())}, Coord{keep.line, int(line.size())}, "\n" + line);
	SetCursor(Coord{keep.line + 1, keep.col});
}

void CodeEditor::DeleteLine()
{
	const int first = std::min(m_Anchor, m_Cursor).line, last = std::max(m_Anchor, m_Cursor).line;
	if (last + 1 < int(m_Lines.size()))
		Replace(Coord{first, 0}, Coord{last + 1, 0}, std::string());
	else if (first > 0)
		Replace(Coord{first - 1, int(m_Lines[first - 1].size())}, Coord{last, int(m_Lines[last].size())}, std::string());
	else
		Replace(Coord{0, 0}, Coord{last, int(m_Lines[last].size())}, std::string());
}

void CodeEditor::MoveLines(int direction)
{
	const Coord a = std::min(m_Anchor, m_Cursor), b = std::max(m_Anchor, m_Cursor);
	const int first = a.line, last = (b.col == 0 && b.line > a.line) ? b.line - 1 : b.line;
	if ((direction < 0 && first == 0) || (direction > 0 && last + 1 >= int(m_Lines.size())))
		return;
	const int from = direction < 0 ? first - 1 : first, to = direction < 0 ? last : last + 1;
	std::vector<std::string> block(m_Lines.begin() + from, m_Lines.begin() + to + 1);
	if (direction < 0)
		std::rotate(block.begin(), block.begin() + 1, block.end());
	else
		std::rotate(block.begin(), block.end() - 1, block.end());
	std::string text;
	for (size_t i = 0; i < block.size(); ++i)
		text += (i ? "\n" : "") + block[i];
	const Coord keepA = m_Anchor, keepC = m_Cursor;
	Replace(Coord{from, 0}, Coord{to, int(m_Lines[to].size())}, text);
	m_Anchor = Clamp(Coord{keepA.line + direction, keepA.col});
	m_Cursor = Clamp(Coord{keepC.line + direction, keepC.col});
}

void CodeEditor::Indent(bool back)
{
	const Coord a = std::min(m_Anchor, m_Cursor), b = std::max(m_Anchor, m_Cursor);
	const int first = a.line, last = (b.col == 0 && b.line > a.line) ? b.line - 1 : b.line;
	const std::string level = InsertSpaces ? std::string(TabSize, ' ') : std::string("\t");
	std::string text;
	for (int l = first; l <= last; ++l)
	{
		std::string s = m_Lines[l];
		if (back)
		{
			if (!s.empty() && s[0] == '\t')
				s.erase(0, 1);
			else
			{
				int n = 0;
				while (n < TabSize && n < int(s.size()) && s[n] == ' ')
					++n;
				s.erase(0, n);
			}
		}
		else if (!s.empty())
			s = level + s;
		text += (l > first ? "\n" : "") + s;
	}
	Replace(Coord{first, 0}, Coord{last, int(m_Lines[last].size())}, text);
	Select(Coord{first, 0}, Coord{last, int(m_Lines[last].size())});
}

// ================================================================ completion and hints

std::string CodeEditor::WordAtCursor(std::string *qualifier, char *separator) const
{
	const std::string &s = m_Lines[m_Cursor.line];
	int start = m_Cursor.col;
	while (start > 0 && IsWord(s[start - 1]))
		--start;
	const std::string word = s.substr(start, m_Cursor.col - start);
	if (qualifier)
		qualifier->clear();
	if (separator)
		*separator = 0;
	if (start > 0 && (s[start - 1] == '.' || s[start - 1] == ':'))
	{
		if (separator)
			*separator = s[start - 1];
		int q = start - 1;
		// a call or an index before the separator: obj():method -> the qualifier is unknown
		if (q > 0 && (s[q - 1] == ')' || s[q - 1] == ']'))
		{
			if (qualifier)
				*qualifier = "?";
			return word;
		}
		int qs = q;
		while (qs > 0 && (IsWord(s[qs - 1]) || s[qs - 1] == '.'))
			--qs;
		if (qualifier)
			*qualifier = s.substr(qs, q - qs);
	}
	return word;
}

void CodeEditor::ReplaceWordAtCursor(const std::string &text)
{
	const std::string &s = m_Lines[m_Cursor.line];
	int start = m_Cursor.col;
	while (start > 0 && IsWord(s[start - 1]))
		--start;
	int end = m_Cursor.col;
	while (end < int(s.size()) && IsWord(s[end]))
		++end;
	Replace(Coord{m_Cursor.line, start}, Coord{m_Cursor.line, end}, text);
	// a call: the cursor between its parentheses
	if (text.size() >= 2 && text.compare(text.size() - 2, 2, "()") != 0 && text.back() == ')')
	{
		const size_t open = text.find('(');
		if (open != std::string::npos)
		{
			// the parameters are selected: they are written over
			Select(Coord{m_Cursor.line, start + int(open) + 1}, Coord{m_Cursor.line, start + int(text.size()) - 1});
		}
	}
}

ImVec2 CodeEditor::CursorScreen() const
{
	return ImVec2(m_OriginX + Visual(m_Cursor.line, m_Cursor.col) * m_CharWidth, m_OriginY + (m_Cursor.line + 1) * m_LineHeight);
}

bool CodeEditor::HoveredWord(std::string &word, std::string &qualifier, ImVec2 &screen, Coord *at) const
{
	if (!m_Hovered || m_HoverX < m_OriginX)
		return false;
	const int line = int((m_HoverY - m_OriginY) / m_LineHeight);
	if (line < 0 || line >= int(m_Lines.size()))
		return false;
	const std::string &s = m_Lines[line];
	const int col = ColumnAt(line, m_HoverX - m_OriginX);
	if (col >= int(s.size()) || !IsWord(s[col]))
		return false;
	// not in comments and strings
	if (line < m_Colored && col < int(m_Colors[line].size()) && (m_Colors[line][col] == cComment || m_Colors[line][col] == cString))
		return false;
	const Coord a = WordStart(Coord{line, col}), b = WordEnd(Coord{line, col});
	word = s.substr(a.col, b.col - a.col);
	if (word.empty() || std::isdigit((unsigned char)word[0]))
		return false;
	qualifier.clear();
	if (a.col > 0 && (s[a.col - 1] == '.' || s[a.col - 1] == ':'))
	{
		int q = a.col - 1, qs = q;
		while (qs > 0 && IsWord(s[qs - 1]))
			--qs;
		qualifier = s.substr(qs, q - qs);
		if (qualifier.empty())
			qualifier = s[a.col - 1] == ':' ? ":" : ".";
		else
			qualifier += s[a.col - 1];
	}
	screen = ImVec2(m_OriginX + Visual(line, a.col) * m_CharWidth, m_OriginY + (line + 1) * m_LineHeight);
	if (at)
		*at = a;
	return true;
}

// ================================================================ search

void CodeEditor::SetSearch(const std::string &text, bool matchCase, bool wholeWord)
{
	if (text == m_Search && matchCase == m_SearchCase && wholeWord == m_SearchWord)
		return;
	m_Search = text;
	m_SearchCase = matchCase;
	m_SearchWord = wholeWord;
	m_MatchesVersion = ~0u;
}

void CodeEditor::UpdateSearch()
{
	if (m_MatchesVersion == m_Version)
		return;
	m_MatchesVersion = m_Version;
	m_Matches.clear();
	if (m_Search.empty())
		return;
	const std::string needle = m_SearchCase ? m_Search : Lower(m_Search);
	for (int l = 0; l < int(m_Lines.size()); ++l)
	{
		const std::string hay = m_SearchCase ? m_Lines[l] : Lower(m_Lines[l]);
		for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + std::max<size_t>(1, needle.size())))
		{
			if (m_SearchWord && ((at > 0 && IsWord(hay[at - 1])) || (at + needle.size() < hay.size() && IsWord(hay[at + needle.size()]))))
				continue;
			m_Matches.push_back({Coord{l, int(at)}, Coord{l, int(at + needle.size())}});
			if (m_Matches.size() > 20000)
				return;
		}
	}
}

int CodeEditor::CurrentMatch() const
{
	const Coord a = std::min(m_Anchor, m_Cursor), b = std::max(m_Anchor, m_Cursor);
	for (size_t i = 0; i < m_Matches.size(); ++i)
		if (m_Matches[i].first == a && m_Matches[i].second == b)
			return int(i);
	return -1;
}

bool CodeEditor::FindNext(bool backwards)
{
	UpdateSearch();
	if (m_Matches.empty())
		return false;
	const Coord from = backwards ? std::min(m_Anchor, m_Cursor) : std::max(m_Anchor, m_Cursor);
	size_t pick = backwards ? m_Matches.size() - 1 : 0;
	if (backwards)
	{
		for (size_t i = m_Matches.size(); i-- > 0;)
			if (m_Matches[i].second <= from && m_Matches[i].first < from)
			{
				pick = i;
				break;
			}
	}
	else
	{
		for (size_t i = 0; i < m_Matches.size(); ++i)
			if (from <= m_Matches[i].first)
			{
				pick = i;
				break;
			}
	}
	Select(m_Matches[pick].first, m_Matches[pick].second);
	m_CenterCursor = true;
	return true;
}

bool CodeEditor::ReplaceOne(const std::string &with)
{
	UpdateSearch();
	if (CurrentMatch() < 0)
		return FindNext();
	Insert(with);
	UpdateSearch();
	return FindNext();
}

int CodeEditor::ReplaceAll(const std::string &with)
{
	UpdateSearch();
	if (m_Matches.empty())
		return 0;
	// one step of undo: the whole text
	std::string text;
	int count = 0;
	size_t match = 0;
	for (int l = 0; l < int(m_Lines.size()); ++l)
	{
		if (l)
			text += "\n";
		const std::string &s = m_Lines[l];
		int col = 0;
		while (match < m_Matches.size() && m_Matches[match].first.line == l)
		{
			text += s.substr(col, m_Matches[match].first.col - col) + with;
			col = m_Matches[match].second.col;
			++match;
			++count;
		}
		text += s.substr(col);
	}
	const Coord keep = m_Cursor;
	Replace(Coord{0, 0}, Coord{int(m_Lines.size()) - 1, int(m_Lines.back().size())}, text);
	SetCursor(keep);
	return count;
}

// ================================================================ highlighting

void CodeEditor::Colorize(int last)
{
	last = std::min(last, int(m_Lines.size()) - 1);
	if (int(m_State.size()) < int(m_Lines.size()) + 1)
		m_State.resize(m_Lines.size() + 1, 0);
	if (int(m_Colors.size()) < int(m_Lines.size()))
		m_Colors.resize(m_Lines.size());
	for (int l = m_Colored; l <= last; ++l)
	{
		const std::string &s = m_Lines[l];
		std::vector<unsigned char> &colors = m_Colors[l];
		colors.assign(s.size(), cText);
		if (ColorizeLine)
		{
			ColorizeLine(l, s, colors);
			continue;
		}
		int state = l == 0 ? 0 : m_State[l];
		size_t i = 0;
		const auto closeLong = [&](int level) -> size_t {
			// "]" "="*level "]"
			for (size_t k = i; k < s.size(); ++k)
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
		};
		const auto longOpen = [&](size_t at, int &level) -> bool {
			// "[" "="* "["
			if (at >= s.size() || s[at] != '[')
				return false;
			size_t e = at + 1;
			level = 0;
			while (e < s.size() && s[e] == '=')
				++e, ++level;
			return e < s.size() && s[e] == '[';
		};
		char prevSignificant = 0;
		size_t prevPos = 0;
		while (i < s.size())
		{
			if (state)
			{
				const bool comment = state & 1;
				const int level = (state - 1) / 2;
				const size_t end = closeLong(level);
				const size_t stop = end == std::string::npos ? s.size() : end;
				std::fill(colors.begin() + i, colors.begin() + stop, comment ? cComment : cString);
				i = stop;
				if (end != std::string::npos)
					state = 0;
				continue;
			}
			const unsigned char c = s[i];
			if (c == '-' && i + 1 < s.size() && s[i + 1] == '-')
			{
				int level;
				if (longOpen(i + 2, level))
				{
					state = 1 + level * 2;
					std::fill(colors.begin() + i, colors.begin() + i + 4 + level, cComment);
					i += 4 + level;
					continue;
				}
				std::fill(colors.begin() + i, colors.end(), cComment);
				break;
			}
			int level;
			if (c == '[' && longOpen(i, level))
			{
				state = 2 + level * 2;
				std::fill(colors.begin() + i, colors.begin() + i + 2 + level, cString);
				i += 2 + level;
				continue;
			}
			if (c == '"' || c == '\'')
			{
				size_t k = i + 1;
				while (k < s.size() && s[k] != c)
					k += s[k] == '\\' ? 2 : 1;
				k = std::min(k + 1, s.size());
				std::fill(colors.begin() + i, colors.begin() + k, cString);
				i = k;
				prevSignificant = '"';
				continue;
			}
			if (std::isdigit(c) || (c == '.' && i + 1 < s.size() && std::isdigit((unsigned char)s[i + 1])))
			{
				size_t k = i;
				if (c == '0' && i + 1 < s.size() && (s[i + 1] == 'x' || s[i + 1] == 'X'))
					k += 2;
				while (k < s.size() && (std::isalnum((unsigned char)s[k]) || s[k] == '.' ||
										   ((s[k] == '-' || s[k] == '+') && k > 0 && (s[k - 1] == 'e' || s[k - 1] == 'E'))))
					++k;
				std::fill(colors.begin() + i, colors.begin() + k, cNumber);
				i = k;
				prevSignificant = '0';
				continue;
			}
			if (IsWord(c))
			{
				size_t k = i;
				while (k < s.size() && IsWord(s[k]))
					++k;
				const std::string word = s.substr(i, k - i);
				EColor color = cText;
				if (LuaKeywords().count(word))
					color = cKeyword;
				else if (word == "true" || word == "false" || word == "nil")
					color = cConstant;
				else if (word == "self")
					color = cSelf;
				else if (Classify)
				{
					// "a .. b" is a concatenation, not a field
					char before = prevSignificant == '.' || prevSignificant == ':' ? prevSignificant : 0;
					if (before == '.' && prevPos > 0 && s[prevPos - 1] == '.')
						before = 0;
					color = Classify(word, before);
				}
				std::fill(colors.begin() + i, colors.begin() + k, (unsigned char)color);
				i = k;
				prevSignificant = 'a';
				continue;
			}
			if (!std::isspace(c))
			{
				colors[i] = cPunct;
				prevSignificant = char(c);
				prevPos = i;
			}
			++i;
		}
		m_State[l + 1] = state;
	}
	m_Colored = std::max(m_Colored, last + 1);
}

bool CodeEditor::FindBracket(Coord at, Coord &match) const
{
	const auto bracketAt = [&](Coord c) -> char {
		if (c.col < 0 || c.col >= int(m_Lines[c.line].size()))
			return 0;
		if (c.line < m_Colored && c.col < int(m_Colors[c.line].size()) && m_Colors[c.line][c.col] != cPunct)
			return 0;
		const char ch = m_Lines[c.line][c.col];
		return std::strchr("()[]{}", ch) ? ch : 0;
	};
	Coord c = at;
	char b = bracketAt(c);
	if (!b)
	{
		c.col -= 1;
		b = bracketAt(c);
	}
	if (!b)
		return false;
	const bool forward = b == '(' || b == '[' || b == '{';
	const char other = b == '(' ? ')' : b == ')' ? '(' : b == '[' ? ']' : b == ']' ? '[' : b == '{' ? '}' : '{';
	int depth = 0;
	Coord k = c;
	for (int steps = 0; steps < 200000; ++steps)
	{
		const char ch = bracketAt(k);
		if (ch == b)
			++depth;
		else if (ch == other && --depth == 0)
		{
			match = k;
			return true;
		}
		if (forward)
		{
			if (++k.col >= int(m_Lines[k.line].size()))
			{
				if (++k.line >= int(m_Lines.size()) || k.line >= m_Colored)
					return false;
				k.col = -1;
			}
		}
		else
		{
			if (--k.col < 0)
			{
				if (--k.line < 0)
					return false;
				k.col = int(m_Lines[k.line].size());
			}
		}
	}
	return false;
}

// ================================================================ input

void CodeEditor::HandleKeyboard()
{
	ImGuiIO &io = ImGui::GetIO();
	const bool ctrl = io.KeyCtrl, shift = io.KeyShift, alt = io.KeyAlt;
	const auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, true); };
	const auto moveTo = [&](Coord c) {
		const bool keepColumn = m_WantedColumn >= 0;
		SetCursor(c, shift);
		if (!keepColumn)
			m_WantedColumn = -1;
	};
	const int page = std::max(1, int(m_ViewHeight / m_LineHeight) - 2);

	// keys of the list of completion stay with it
	const bool popup = m_PopupOpen;

	if (ctrl && !alt)
	{
		if (pressed(ImGuiKey_Z))
			shift ? Redo() : Undo();
		else if (pressed(ImGuiKey_Y))
			Redo();
		else if (pressed(ImGuiKey_A))
			SelectAll();
		else if (pressed(ImGuiKey_C) || pressed(ImGuiKey_Insert))
			Copy();
		else if (pressed(ImGuiKey_X))
			Cut();
		else if (pressed(ImGuiKey_V))
			Paste();
		else if (pressed(ImGuiKey_D))
			DuplicateLine();
		else if (pressed(ImGuiKey_Slash))
			ToggleComment();
		else if (shift && pressed(ImGuiKey_K))
			DeleteLine();
	}
	if (shift && !ctrl && pressed(ImGuiKey_Insert))
		Paste();
	if (alt && !ctrl && pressed(ImGuiKey_UpArrow))
		MoveLines(-1);
	else if (alt && !ctrl && pressed(ImGuiKey_DownArrow))
		MoveLines(1);
	else if (!popup && pressed(ImGuiKey_UpArrow))
	{
		if (ctrl)
			ImGui::SetScrollY(ImGui::GetScrollY() - m_LineHeight);
		else
		{
			if (m_WantedColumn < 0)
				m_WantedColumn = Visual(m_Cursor.line, m_Cursor.col);
			const int line = std::max(0, m_Cursor.line - 1);
			const int keep = m_WantedColumn;
			moveTo(Coord{line, ColumnAt(line, keep * m_CharWidth)});
			m_WantedColumn = keep;
		}
	}
	else if (!popup && pressed(ImGuiKey_DownArrow))
	{
		if (ctrl)
			ImGui::SetScrollY(ImGui::GetScrollY() + m_LineHeight);
		else
		{
			if (m_WantedColumn < 0)
				m_WantedColumn = Visual(m_Cursor.line, m_Cursor.col);
			const int line = std::min(int(m_Lines.size()) - 1, m_Cursor.line + 1);
			const int keep = m_WantedColumn;
			moveTo(Coord{line, ColumnAt(line, keep * m_CharWidth)});
			m_WantedColumn = keep;
		}
	}
	else if (pressed(ImGuiKey_LeftArrow))
	{
		m_WantedColumn = -1;
		if (HasSelection() && !shift)
			SetCursor(std::min(m_Anchor, m_Cursor));
		else if (ctrl)
			moveTo(MoveWord(m_Cursor, -1));
		else if (m_Cursor.col > 0)
			moveTo(Coord{m_Cursor.line, PrevChar(m_Cursor.line, m_Cursor.col)});
		else if (m_Cursor.line > 0)
			moveTo(Coord{m_Cursor.line - 1, int(m_Lines[m_Cursor.line - 1].size())});
	}
	else if (pressed(ImGuiKey_RightArrow))
	{
		m_WantedColumn = -1;
		if (HasSelection() && !shift)
			SetCursor(std::max(m_Anchor, m_Cursor));
		else if (ctrl)
			moveTo(MoveWord(m_Cursor, 1));
		else if (m_Cursor.col < int(m_Lines[m_Cursor.line].size()))
			moveTo(Coord{m_Cursor.line, NextChar(m_Cursor.line, m_Cursor.col)});
		else if (m_Cursor.line + 1 < int(m_Lines.size()))
			moveTo(Coord{m_Cursor.line + 1, 0});
	}
	else if (!popup && pressed(ImGuiKey_PageUp))
	{
		const int line = std::max(0, m_Cursor.line - page);
		moveTo(Coord{line, ColumnAt(line, Visual(m_Cursor.line, m_Cursor.col) * m_CharWidth)});
	}
	else if (!popup && pressed(ImGuiKey_PageDown))
	{
		const int line = std::min(int(m_Lines.size()) - 1, m_Cursor.line + page);
		moveTo(Coord{line, ColumnAt(line, Visual(m_Cursor.line, m_Cursor.col) * m_CharWidth)});
	}
	else if (pressed(ImGuiKey_Home))
	{
		if (ctrl)
			moveTo(Coord{0, 0});
		else
		{
			// the first press goes to the text, the second one to the very start
			const int indent = int(IndentOf(m_Cursor.line).size());
			moveTo(Coord{m_Cursor.line, m_Cursor.col == indent ? 0 : indent});
		}
	}
	else if (pressed(ImGuiKey_End))
	{
		if (ctrl)
			moveTo(Coord{int(m_Lines.size()) - 1, int(m_Lines.back().size())});
		else
			moveTo(Coord{m_Cursor.line, int(m_Lines[m_Cursor.line].size())});
	}
	else if (pressed(ImGuiKey_Backspace))
		Backspace(ctrl);
	else if (pressed(ImGuiKey_Delete))
	{
		if (shift && !ctrl)
			Cut();
		else
			Delete(ctrl);
	}
	else if (!popup && (pressed(ImGuiKey_Enter) || pressed(ImGuiKey_KeypadEnter)))
		NewLine();
	else if (!popup && pressed(ImGuiKey_Tab) && !ctrl)
	{
		const bool lines = HasSelection() && m_Anchor.line != m_Cursor.line;
		if (lines || shift)
			Indent(shift);
		else
			Replace(m_Anchor, m_Cursor, InsertSpaces ? std::string(TabSize - Visual(m_Cursor.line, m_Cursor.col) % TabSize, ' ') : "\t");
	}
	else if (!popup && pressed(ImGuiKey_Escape))
		m_Anchor = m_Cursor;

	// characters
	if (!ctrl || alt)
	{
		for (int i = 0; i < io.InputQueueCharacters.Size; ++i)
		{
			const unsigned int c = io.InputQueueCharacters[i];
			if (c >= 32 && c != 127)
				Type(c);
		}
	}
	io.InputQueueCharacters.resize(0);
}

void CodeEditor::HandleMouse(const ImVec2 &origin, bool hovered)
{
	ImGuiIO &io = ImGui::GetIO();
	const ImVec2 mouse = io.MousePos;
	const bool inText = mouse.x >= m_OriginX - 4.f;
	if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
	{
		const double now = ImGui::GetTime();
		m_Clicks = now - m_LastClick < io.MouseDoubleClickTime ? m_Clicks + 1 : 1;
		m_LastClick = now;
		const Coord at = PositionAt(mouse);
		if (!inText)
		{
			// the gutter: the whole line
			Select(Coord{at.line, 0}, at.line + 1 < int(m_Lines.size()) ? Coord{at.line + 1, 0} : Coord{at.line, int(m_Lines[at.line].size())});
			m_Dragging = false;
		}
		else if (io.KeyCtrl && OnGoTo)
		{
			SetCursor(at);
			std::string word, qualifier;
			ImVec2 unused;
			if (HoveredWord(word, qualifier, unused))
				OnGoTo(word, qualifier);
		}
		else if (m_Clicks == 2)
		{
			Select(WordStart(at), WordEnd(at));
			m_Dragging = false;
		}
		else if (m_Clicks >= 3)
		{
			Select(Coord{at.line, 0}, at.line + 1 < int(m_Lines.size()) ? Coord{at.line + 1, 0} : Coord{at.line, int(m_Lines[at.line].size())});
			m_Dragging = false;
		}
		else
		{
			SetCursor(at, io.KeyShift);
			m_Dragging = true;
		}
		m_WantedColumn = -1;
	}
	if (m_Dragging)
	{
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
			m_Dragging = false;
		else
		{
			m_Cursor = PositionAt(mouse);
			// scrolling while dragging out of the text
			const ImVec2 wmin = ImGui::GetWindowPos(), wmax(wmin.x + ImGui::GetWindowWidth(), wmin.y + ImGui::GetWindowHeight());
			if (mouse.y < wmin.y)
				ImGui::SetScrollY(ImGui::GetScrollY() - m_LineHeight);
			else if (mouse.y > wmax.y)
				ImGui::SetScrollY(ImGui::GetScrollY() + m_LineHeight);
		}
	}
	(void)origin;
}

// ================================================================ drawing

void CodeEditor::Render(const char *id, const ImVec2 &size)
{
	ImFont *font = ModernUI::MonoFont();
	const float fontSize = ImGui::GetFontSize() * 0.95f * FontScale;
	m_CharWidth = font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, "M").x;
	// Consolas may be missing: then the letters are placed one by one
	const bool monospace = std::fabs(font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, "i").x - m_CharWidth) < 0.5f;
	m_LineHeight = std::floor(fontSize * 1.45f);
	m_Typed = false;

	const ImGuiStyle &style = ImGui::GetStyle();
	ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(22, 23, 27, 255));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	if (m_WantFocus)
	{
		ImGui::SetNextWindowFocus();
		m_WantFocus = false;
	}
	ImGui::BeginChild(id, size, false, ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse);
	ImGui::PopStyleVar(2);
	m_Focused = ImGui::IsWindowFocused();
	const bool hovered = ImGui::IsWindowHovered();
	if (m_Focused)
		ImGui::SetNextFrameWantCaptureKeyboard(true);
	if (hovered)
		ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);

	// the gutter fits the numbers
	const int digits = int(std::to_string(m_Lines.size()).size());
	m_Gutter = (std::max(digits, 3) + 2.5f) * m_CharWidth;

	if (m_WidthVersion != m_Version)
	{
		m_WidthVersion = m_Version;
		m_MaxWidth = 0;
		for (int l = 0; l < int(m_Lines.size()); ++l)
			m_MaxWidth = std::max(m_MaxWidth, float(Visual(l, int(m_Lines[l].size()))));
	}

	const ImVec2 windowPos = ImGui::GetWindowPos();
	m_ScrollY = ImGui::GetScrollY();
	m_ScrollX = ImGui::GetScrollX();
	m_ViewHeight = ImGui::GetWindowHeight();
	m_ViewWidth = ImGui::GetWindowWidth();
	const float pad = 6.f;
	m_OriginX = windowPos.x + m_Gutter + 10.f - m_ScrollX;
	m_OriginY = windowPos.y + pad - m_ScrollY;

	if (m_Focused)
		HandleKeyboard();
	if (!BlockMouse)
	{
		HandleMouse(ImVec2(m_OriginX, m_OriginY), hovered);
		// the wheel: three lines, Shift scrolls to the side; Ctrl belongs to the zoom of the owner
		ImGuiIO &wheelIO = ImGui::GetIO();
		if (hovered && !wheelIO.KeyCtrl)
		{
			if (wheelIO.MouseWheel != 0.f && !wheelIO.KeyShift)
				ImGui::SetScrollY(std::max(0.f, ImGui::GetScrollY() - wheelIO.MouseWheel * 3.f * m_LineHeight));
			const float side = wheelIO.KeyShift ? wheelIO.MouseWheel : wheelIO.MouseWheelH;
			if (side != 0.f)
				ImGui::SetScrollX(std::max(0.f, ImGui::GetScrollX() - side * 6.f * m_CharWidth));
		}
	}
	m_Hovered = hovered && !BlockMouse;
	m_HoverX = ImGui::GetIO().MousePos.x;
	m_HoverY = ImGui::GetIO().MousePos.y;

	// the content size gives the scroll bars
	ImGui::SetCursorPos(ImVec2(0, 0));
	ImGui::Dummy(ImVec2(m_Gutter + 10.f + m_MaxWidth * m_CharWidth + 200.f, pad * 2 + m_Lines.size() * m_LineHeight + m_ViewHeight * 0.5f));

	// keep the cursor in sight
	if (m_ScrollToCursor)
	{
		m_ScrollToCursor = false;
		const float y = pad + m_Cursor.line * m_LineHeight;
		if (m_CenterCursor)
			ImGui::SetScrollY(std::max(0.f, y - m_ViewHeight * 0.4f));
		else if (y < m_ScrollY)
			ImGui::SetScrollY(y);
		else if (y + m_LineHeight * 2 > m_ScrollY + m_ViewHeight)
			ImGui::SetScrollY(y + m_LineHeight * 2 - m_ViewHeight);
		const float x = Visual(m_Cursor.line, m_Cursor.col) * m_CharWidth;
		const float textWidth = m_ViewWidth - m_Gutter - 30.f;
		if (x < m_ScrollX)
			ImGui::SetScrollX(std::max(0.f, x - 40.f));
		else if (x > m_ScrollX + textWidth)
			ImGui::SetScrollX(x - textWidth + 40.f);
		m_CenterCursor = false;
	}

	ImDrawList *draw = ImGui::GetWindowDrawList();
	const int first = std::max(0, int((m_ScrollY - pad) / m_LineHeight));
	const int last = std::min(int(m_Lines.size()) - 1, first + int(m_ViewHeight / m_LineHeight) + 1);
	Colorize(last);
	UpdateSearch();

	const ImVec2 clipMin(windowPos.x, windowPos.y), clipMax(windowPos.x + m_ViewWidth, windowPos.y + m_ViewHeight);
	const Coord selA = std::min(m_Anchor, m_Cursor), selB = std::max(m_Anchor, m_Cursor);
	Coord bracket, bracketMatch;
	const bool hasBracket = FindBracket(m_Cursor, bracketMatch) && (bracket = m_Cursor, true);
	Coord bracketSelf = m_Cursor;
	if (hasBracket)
	{
		// the bracket next to the cursor
		const std::string &s = m_Lines[m_Cursor.line];
		if (!(m_Cursor.col < int(s.size()) && std::strchr("()[]{}", s[m_Cursor.col])))
			bracketSelf.col -= 1;
	}
	// the word under the cursor is marked everywhere on the screen
	std::string cursorWord;
	if (!HasSelection())
	{
		const Coord a = WordStart(m_Cursor), b = WordEnd(m_Cursor);
		if (b.col > a.col && m_Cursor.line < m_Colored && m_Colors[m_Cursor.line][a.col] != cKeyword && m_Colors[m_Cursor.line][a.col] != cComment &&
			m_Colors[m_Cursor.line][a.col] != cString)
			cursorWord = m_Lines[m_Cursor.line].substr(a.col, b.col - a.col);
		if (!cursorWord.empty() && std::isdigit((unsigned char)cursorWord[0]))
			cursorWord.clear();
	}

	draw->PushClipRect(clipMin, clipMax, true);
	const float textLeft = windowPos.x + m_Gutter + 4.f;
	for (int l = first; l <= last; ++l)
	{
		const float y = m_OriginY + l * m_LineHeight;
		const std::string &s = m_Lines[l];
		// the current line
		if (l == m_Cursor.line && m_Focused && !HasSelection())
			draw->AddRectFilled(ImVec2(textLeft, y), ImVec2(clipMax.x, y + m_LineHeight), IM_COL32(255, 255, 255, 9));
		// selection
		if (HasSelection() && l >= selA.line && l <= selB.line)
		{
			const float x0 = m_OriginX + (l == selA.line ? Visual(l, selA.col) : 0) * m_CharWidth;
			float x1 = m_OriginX + (l == selB.line ? Visual(l, selB.col) : Visual(l, int(s.size())) + 1) * m_CharWidth;
			draw->AddRectFilled(ImVec2(std::max(x0, textLeft), y), ImVec2(std::max(x1, textLeft), y + m_LineHeight),
				m_Focused ? IM_COL32(200, 60, 70, 90) : IM_COL32(160, 160, 170, 50));
		}
		// matches of the search and of the word under the cursor
		for (const auto &m : m_Matches)
		{
			if (m.first.line != l)
				continue;
			const float x0 = m_OriginX + Visual(l, m.first.col) * m_CharWidth, x1 = m_OriginX + Visual(l, m.second.col) * m_CharWidth;
			draw->AddRectFilled(ImVec2(x0, y + 1), ImVec2(x1, y + m_LineHeight - 1), IM_COL32(230, 170, 60, 70), 2.f);
			draw->AddRect(ImVec2(x0, y + 1), ImVec2(x1, y + m_LineHeight - 1), IM_COL32(230, 170, 60, 150), 2.f);
		}
		if (!cursorWord.empty() && l < m_Colored)
		{
			for (size_t at = s.find(cursorWord); at != std::string::npos; at = s.find(cursorWord, at + 1))
			{
				const size_t end = at + cursorWord.size();
				if ((at > 0 && IsWord(s[at - 1])) || (end < s.size() && IsWord(s[end])))
					continue;
				if (m_Colors[l][at] == cComment || m_Colors[l][at] == cString)
					continue;
				const float x0 = m_OriginX + Visual(l, int(at)) * m_CharWidth, x1 = m_OriginX + Visual(l, int(end)) * m_CharWidth;
				draw->AddRectFilled(ImVec2(x0, y + 1), ImVec2(x1, y + m_LineHeight - 1), IM_COL32(255, 255, 255, 22), 2.f);
			}
		}
		// brackets
		if (hasBracket)
			for (const Coord &b : {bracketSelf, bracketMatch})
				if (b.line == l)
				{
					const float x0 = m_OriginX + Visual(l, b.col) * m_CharWidth;
					draw->AddRect(ImVec2(x0, y + 1), ImVec2(x0 + m_CharWidth, y + m_LineHeight - 1), IM_COL32(220, 220, 230, 140), 2.f);
				}
		// guides of the indentation
		{
			const size_t indent = s.find_first_not_of(" \t");
			const int levels = (indent == std::string::npos ? 0 : Visual(l, int(indent))) / TabSize;
			for (int k = 1; k < levels; ++k)
			{
				const float gx = m_OriginX + k * TabSize * m_CharWidth + 1.f;
				draw->AddLine(ImVec2(gx, y), ImVec2(gx, y + m_LineHeight), IM_COL32(255, 255, 255, 14));
			}
		}
		// text
		const std::vector<unsigned char> &colors = m_Colors[l];
		int v = 0;
		size_t i = 0;
		while (i < s.size())
		{
			if (s[i] == '\t')
			{
				v = (v / TabSize + 1) * TabSize;
				++i;
				continue;
			}
			if (s[i] == ' ')
			{
				++v;
				++i;
				continue;
			}
			// a run of one color without tabs
			const unsigned char color = i < colors.size() ? colors[i] : cText;
			size_t k = i;
			int count = 0;
			while (k < s.size() && s[k] != '\t' && (k >= colors.size() || colors[k] == color || s[k] == ' ') && !(s[k] == ' ' && k + 1 < s.size() && k + 1 < colors.size() && colors[k + 1] != color))
			{
				if (!IsContinuation(s[k]))
					++count;
				++k;
			}
			if (k == i)
			{
				++k;
				count = 1;
			}
			const float x = m_OriginX + v * m_CharWidth;
			if (x < clipMax.x)
			{
				const float ty = y + (m_LineHeight - fontSize) * 0.5f;
				if (monospace)
					draw->AddText(font, fontSize, ImVec2(x, ty), Palette(color), s.data() + i, s.data() + k);
				else
				{
					// not a monospace font: every character in its own column
					int column = v;
					for (size_t c = i; c < k;)
					{
						size_t next = c + 1;
						while (next < k && IsContinuation(s[next]))
							++next;
						if (s[c] != ' ')
							draw->AddText(font, fontSize, ImVec2(m_OriginX + column * m_CharWidth, ty), Palette(color), s.data() + c, s.data() + next);
						++column;
						c = next;
					}
				}
			}
			v += count;
			i = k;
		}
	}
	// markers: a wavy line under the line or under the word, red errors, yellow warnings
	for (const Marker &m : m_Markers)
	{
		if (m.line < first || m.line > last || m.line >= int(m_Lines.size()))
			continue;
		const std::string &s = m_Lines[m.line];
		float x0, x1;
		if (m.col >= 0)
		{
			x0 = m_OriginX + Visual(m.line, m.col) * m_CharWidth;
			x1 = std::max(x0 + m_CharWidth, m_OriginX + Visual(m.line, m.col + m.length) * m_CharWidth);
		}
		else
		{
			const size_t start = s.find_first_not_of(" \t");
			x0 = m_OriginX + Visual(m.line, start == std::string::npos ? 0 : int(start)) * m_CharWidth;
			x1 = std::max(x0 + m_CharWidth * 3, m_OriginX + Visual(m.line, int(s.size())) * m_CharWidth);
		}
		const ImU32 wave = m.perf ? IM_COL32(190, 130, 250, 220) : m.warning ? IM_COL32(230, 190, 70, 230) : IM_COL32(240, 80, 80, 230);
		const float y = m_OriginY + (m.line + 1) * m_LineHeight - 2.f;
		for (float x = x0; x < x1; x += 4.f)
			draw->AddLine(ImVec2(x, y), ImVec2(x + 2.f, y - 2.f), wave, 1.2f), draw->AddLine(ImVec2(x + 2.f, y - 2.f), ImVec2(x + 4.f, y), wave, 1.2f);
	}
	// the cursor blinks
	if (m_Focused)
	{
		const double blink = ImGui::GetTime() - m_BlinkStart;
		if (blink < 0.5 || std::fmod(blink, 1.0) < 0.6)
		{
			const float x = m_OriginX + Visual(m_Cursor.line, m_Cursor.col) * m_CharWidth;
			const float y = m_OriginY + m_Cursor.line * m_LineHeight;
			draw->AddRectFilled(ImVec2(x - 0.5f, y + 1), ImVec2(x + 1.5f, y + m_LineHeight - 1), IM_COL32(240, 90, 100, 255));
		}
	}
	draw->PopClipRect();

	// the gutter over the scrolled text
	draw->PushClipRect(clipMin, clipMax, true);
	draw->AddRectFilled(clipMin, ImVec2(windowPos.x + m_Gutter, clipMax.y), IM_COL32(26, 27, 32, 255));
	draw->AddLine(ImVec2(windowPos.x + m_Gutter, clipMin.y), ImVec2(windowPos.x + m_Gutter, clipMax.y), IM_COL32(255, 255, 255, 12));
	for (int l = first; l <= last; ++l)
	{
		const float y = m_OriginY + l * m_LineHeight;
		char number[16];
		sprintf_s(number, "%d", l + 1);
		const float w = font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, number).x;
		bool error = false, warning = false, perf = false;
		for (const Marker &m : m_Markers)
			if (m.line == l)
				(m.perf ? perf : m.warning ? warning : error) = true;
		const ImU32 mark = error ? IM_COL32(240, 80, 80, 255) : warning ? IM_COL32(230, 190, 70, 255) : IM_COL32(190, 130, 250, 255);
		const ImU32 color = error	  ? IM_COL32(240, 90, 90, 255)
							: warning ? IM_COL32(230, 190, 70, 255)
							: l == m_Cursor.line ? IM_COL32(220, 222, 228, 255)
												 : IM_COL32(110, 114, 124, 255);
		draw->AddText(font, fontSize, ImVec2(windowPos.x + m_Gutter - w - m_CharWidth, y + (m_LineHeight - fontSize) * 0.5f), color, number);
		if (error || warning || perf)
			draw->AddCircleFilled(ImVec2(windowPos.x + m_CharWidth * 0.8f, y + m_LineHeight * 0.5f), 3.f, mark);
	}
	draw->PopClipRect();

	// a hint for an error under the mouse
	if (hovered)
	{
		const int line = int((m_HoverY - m_OriginY) / m_LineHeight);
		const bool gutter = m_HoverX < m_OriginX;
		const int col = line >= 0 && line < int(m_Lines.size()) ? ColumnAt(line, m_HoverX - m_OriginX) : 0;
		bool open = false;
		for (const Marker &m : m_Markers)
			if (m.line == line && (gutter || m.col < 0 || (col >= m.col && col <= m.col + m.length)))
			{
				if (!open)
					ImGui::BeginTooltip();
				open = true;
				ImGui::PushStyleColor(ImGuiCol_Text, m.perf		 ? ImVec4(0.8f, 0.65f, 1.f, 1.f)
														 : m.warning ? ImVec4(0.95f, 0.8f, 0.35f, 1.f)
																	 : ImVec4(1.f, 0.55f, 0.55f, 1.f));
				ImGui::TextUnformatted(m.message.c_str());
				ImGui::PopStyleColor();
			}
		if (open)
			ImGui::EndTooltip();
	}
	ImGui::EndChild();
	ImGui::PopStyleColor();
	(void)style;
}
