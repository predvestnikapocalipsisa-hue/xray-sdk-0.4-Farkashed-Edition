#pragma once
// The text editor of the Script Editor: Lua with highlighting, selection, undo, search and the hooks for
// autocompletion and hints. Text is UTF-8, a column is a byte in its line.
#include <string>
#include <vector>
#include <functional>
#include <unordered_map>

struct ImVec2;

class CodeEditor
{
public:
	struct Coord
	{
		int line = 0, col = 0;
		bool operator==(const Coord &o) const { return line == o.line && col == o.col; }
		bool operator!=(const Coord &o) const { return !(*this == o); }
		bool operator<(const Coord &o) const { return line < o.line || (line == o.line && col < o.col); }
		bool operator<=(const Coord &o) const { return !(o < *this); }
	};

	enum EColor
	{
		cText,
		cKeyword,
		cNumber,
		cString,
		cComment,
		cPunct,
		cGlobal,   // a namespace or a global function of the engine
		cClass,	   // a class of the engine
		cMember,   // after "." or ":" when the engine has such a function
		cScript,   // a script of the project: xr_logic, db...
		cConstant, // true, false, nil
		cSelf,
		cUnused, // a parameter nobody reads
		cCount
	};

	// What a word means: the Script Editor answers from the API and the project
	std::function<EColor(const std::string &word, char before)> Classify;
	// Another language: every line is colored by it, without the rules of Lua
	std::function<void(int line, const std::string &text, std::vector<unsigned char> &colors)> ColorizeLine;
	// What else is a part of a word besides letters, digits and "_": ".-" for the names of sections
	std::string WordChars;
	std::string CommentPrefix = "--";
	bool LuaIndent = true; // "then", "do", "end"... move the indent
	// Ctrl+click on a word
	std::function<void(const std::string &word, const std::string &qualifier)> OnGoTo;

	struct Marker
	{
		int line; // 0-based
		std::string message;
		int col = -1;		  // -1: the whole line
		int length = 0;		  // bytes
		bool warning = false; // yellow: the code runs, but something is likely wrong
		bool perf = false;	  // violet: the code is likely slow
	};

	CodeEditor();

	void SetText(const std::string &text);
	std::string GetText() const;
	bool IsModified() const { return m_Version != m_SavedVersion; }
	void SetSaved() { m_SavedVersion = m_Version; }
	unsigned Version() const { return m_Version; }

	// The whole widget; size 0 takes what is left
	void Render(const char *id, const ImVec2 &size);
	bool Focused() const { return m_Focused; }
	void Focus() { m_WantFocus = true; }

	// ---- the cursor
	Coord Cursor() const { return m_Cursor; }
	void SetCursor(Coord c, bool select = false);
	void GoToLine(int line, int col = 0); // 0-based, the line is put in the middle
	bool HasSelection() const { return m_Anchor != m_Cursor; }
	std::string Selected() const;
	void Select(Coord a, Coord b);
	int LineCount() const { return int(m_Lines.size()); }
	const std::string &Line(int i) const { return m_Lines[i]; }

	// ---- editing
	void Insert(const std::string &text); // replaces the selection
	void Undo();
	void Redo();
	bool CanUndo() const { return m_UndoAt > 0; }
	bool CanRedo() const { return m_UndoAt < int(m_Undo.size()); }

	// ---- autocompletion: the word being typed and what stands before it ("level." -> level, '.')
	std::string WordAtCursor(std::string *qualifier = nullptr, char *separator = nullptr) const;
	void ReplaceWordAtCursor(const std::string &text);
	// The screen position under the cursor (the bottom of its line)
	ImVec2 CursorScreen() const;
	float LineHeight() const { return m_LineHeight; }
	// While the list of completion is open its keys belong to it
	bool m_PopupOpen = false;
	// The mouse is over something drawn above the text (the list of completion)
	bool BlockMouse = false;
	bool TypedThisFrame() const { return m_Typed; }
	char LastTyped() const { return m_LastTyped; }

	// ---- the word under the mouse (for a hint)
	bool HoveredWord(std::string &word, std::string &qualifier, ImVec2 &screen, Coord *at = nullptr) const;

	// ---- search
	void SetSearch(const std::string &text, bool matchCase, bool wholeWord);
	bool FindNext(bool backwards = false);
	int ReplaceAll(const std::string &with);
	bool ReplaceOne(const std::string &with);
	int MatchCount() const { return int(m_Matches.size()); }
	int CurrentMatch() const;

	// The color of a byte as it is highlighted now (cText when not yet)
	int ColorAt(int line, int col) const
	{
		return line >= 0 && line < m_Colored && line < int(m_Colors.size()) && col >= 0 && col < int(m_Colors[line].size()) ? m_Colors[line][col] : cText;
	}

	// The meaning of words changed (a new API): everything is highlighted again
	void Recolor() { m_Colored = 0; }

	// ---- marks of errors
	void SetMarkers(const std::vector<Marker> &markers) { m_Markers = markers; }

	// ---- commands for menus
	void ToggleComment();
	void DuplicateLine();
	void DeleteLine();
	void MoveLines(int direction);
	void Indent(bool back);
	void SelectAll();
	void Copy();
	void Cut();
	void Paste();

	int TabSize = 4;
	bool InsertSpaces = false;
	float FontScale = 1.f;

private:
	struct Edit
	{
		Coord start;
		std::string removed, inserted;
		Coord cursorBefore, anchorBefore, cursorAfter;
		double time = 0;
	};

	bool IsWord(unsigned char c) const;
	Coord Clamp(Coord c) const;
	Coord Advance(Coord c, const std::string &text) const; // the end of text inserted at c
	std::string Text(Coord a, Coord b) const;
	// Every change of the text goes here
	void Replace(Coord a, Coord b, const std::string &text, bool merge = false);
	void Apply(Coord a, Coord b, const std::string &text);
	void Changed(int line);

	int Visual(int line, int col) const; // visual column with tabs
	int ColumnAt(int line, float x) const;
	Coord PositionAt(const ImVec2 &mouse) const;
	int NextChar(int line, int col) const;
	int PrevChar(int line, int col) const;
	Coord WordStart(Coord c) const;
	Coord WordEnd(Coord c) const;
	Coord MoveWord(Coord c, int dir) const;
	void EnsureVisible();
	void HandleKeyboard();
	void HandleMouse(const ImVec2 &origin, bool hovered);
	void Type(unsigned int ch);
	void NewLine();
	void Backspace(bool word);
	void Delete(bool word);
	std::string IndentOf(int line) const;
	void UpdateSearch();
	void Colorize(int last);
	bool FindBracket(Coord at, Coord &match) const;

	std::vector<std::string> m_Lines;
	// highlighting: colors of the bytes of every line and the state at the start of every line
	std::vector<std::vector<unsigned char>> m_Colors;
	std::vector<int> m_State;
	int m_Colored = 0; // lines before this one are up to date
	float m_MaxWidth = 0; // the longest line, in columns
	unsigned m_WidthVersion = ~0u;

	Coord m_Cursor, m_Anchor;
	int m_WantedColumn = -1; // visual column kept by up and down
	std::vector<Edit> m_Undo;
	int m_UndoAt = 0;
	unsigned m_Version = 0, m_SavedVersion = 0;

	std::vector<Marker> m_Markers;

	std::string m_Search;
	bool m_SearchCase = false, m_SearchWord = false;
	std::vector<std::pair<Coord, Coord>> m_Matches;
	unsigned m_MatchesVersion = ~0u;

	// view
	float m_CharWidth = 8.f, m_LineHeight = 16.f, m_Gutter = 40.f;
	float m_OriginX = 0, m_OriginY = 0, m_ScrollY = 0, m_ViewHeight = 0, m_ViewWidth = 0, m_ScrollX = 0;
	bool m_Focused = false, m_WantFocus = false, m_ScrollToCursor = false, m_CenterCursor = false;
	bool m_Dragging = false, m_Typed = false;
	char m_LastTyped = 0;
	double m_LastClick = -10;
	int m_Clicks = 0;
	double m_BlinkStart = 0;
	float m_HoverX = 0, m_HoverY = 0;
	bool m_Hovered = false;
};
