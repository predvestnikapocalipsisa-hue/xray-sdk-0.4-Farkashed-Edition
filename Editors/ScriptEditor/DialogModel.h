#pragma once
// The dialogs of the game: gameplay\dialogs*.xml, the texts of their phrases (text\<language>\*.xml), the characters
// who speak them and the info portions they check. What the Dialog Editor shows and changes. Saving rewrites only the
// dialogs and the strings that were changed: the rest of every file stays as it was, comments included.
// Plain STL and Win32.
#include "ScriptProject.h"
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace Dlg
{
// ---- a small XML reader which knows where everything is in the text
struct XmlNode
{
	std::string tag;
	std::vector<std::pair<std::string, std::string>> attrs;
	std::string text;			// the text inside, decoded (for the elements without children)
	size_t start = 0, end = 0;	// the whole element: from its '<' to the end of its closing tag
	size_t innerStart = 0, innerEnd = 0; // what is between the tags
	int line = 0;				// 0-based
	std::vector<XmlNode> children;
	const char *Attr(const char *name) const;
	const XmlNode *Child(const char *tag) const;
};
// The top-level elements become the children of root. Comments, declarations and #include lines are skipped.
bool ParseXml(const std::string &text, XmlNode &root, std::string *error = nullptr);
std::string XmlEscape(const std::string &text);
std::string XmlUnescape(const std::string &text);

// ---- the dialogs
struct Phrase
{
	std::string id;
	std::string text;		// the id of the string with the text (or the text itself, the engine shows it as it is)
	std::string scriptText; // a script function gives the text
	std::vector<std::string> next;
	// shown only if
	std::vector<std::string> preconditions, hasInfo, dontHasInfo;
	// when said
	std::vector<std::string> actions, giveInfo, disableInfo;
	bool isFinal = false;
	std::vector<std::string> extra; // elements the editor does not know, as they were written
	std::string comment;			// a comment on the line of <phrase>, kept as it was
};

struct Dialog
{
	std::string id, priority, initFunc;
	std::vector<std::string> preconditions, hasInfo, dontHasInfo;
	std::vector<Phrase> phrases;
	std::vector<std::string> extra;
	// Who says phrase 0. The character does in a <start_dialog> (or set_start_dialog of a script): the character
	// begins the talk then. Not in the XML: found when loading, the editor may change it.
	bool npcFirst = false;
	bool npcFirstAuto = false; // what the loading found

	// where it is
	int file = -1;
	size_t start = 0, end = 0;
	int line = 0;
	bool added = false;	   // not in the file yet
	bool modified = false; // to be written again
	bool deleted = false;  // to be removed from the file

	Phrase *Find(const std::string &id);
	const Phrase *Find(const std::string &id) const;
	std::string NewPhraseId() const;
};

struct DialogFile
{
	std::wstring path;
	std::string name; // dialogs_bar
	std::string source;
	ScriptProject::Encoding encoding;
	bool listed = true; // in [dialogs] files of system.ltx
};

// ---- the texts
struct StringEntry
{
	std::string text;
	int file = -1;
	size_t start = 0, end = 0;			 // the <string> element
	size_t innerStart = 0, innerEnd = 0; // the inside of its <text>, when it has one
	bool hasText = false;
	int line = 0;
	bool added = false, modified = false;
};

struct StringFile
{
	std::wstring path;
	std::string name;
	std::string source;
	ScriptProject::Encoding encoding;
	bool created = false; // a new file: written whole
};

// A character who speaks a dialog
struct CharacterUse
{
	std::string character; // specific_character id
	std::string name;	   // the id of the string of the name
	std::string file;
	int line = 0;
	bool start = false; // <start_dialog>: the character starts it
};

struct Problem
{
	std::string dialog, phrase; // where; the phrase may be empty
	std::string message;
	bool error = false;
};

// Who says a phrase: the actor starts every dialog, then they take turns
enum ESpeaker
{
	kUnreached = -1,
	kActor = 0,
	kNpc = 1,
	kBoth = 2
};

struct Project
{
	std::wstring root;			// gamedata\configs
	std::wstring scriptsFolder; // gamedata\scripts
	std::string language;
	std::vector<std::string> languages;

	std::vector<DialogFile> files;
	std::vector<std::unique_ptr<Dialog>> dialogs;
	std::vector<StringFile> stringFiles;
	std::unordered_map<std::string, StringEntry> strings;
	std::unordered_map<std::string, std::vector<CharacterUse>> users; // dialog id -> characters
	std::set<std::string> infos;	  // every info portion known anywhere
	std::set<std::string> characters; // ids of the characters
	std::vector<std::string> warnings; // of the loading

	Dialog *FindDialog(const std::string &id);
	const Dialog *FindDialog(const std::string &id) const;
	// The text of a string in the language, nullptr when there is no such string
	const std::string *Text(const std::string &id) const;
	// What a phrase shows: its string, or the id itself when there is no string
	std::string PhraseText(const Phrase &phrase, bool *found = nullptr) const;
	// A new or changed string. A new one goes to the text file of the dialog file (st_<name>.xml), made when needed.
	void SetText(const std::string &id, const std::string &text, int dialogFile);
	std::string UniqueStringId(const std::string &wanted) const;
	std::string UniqueDialogId(const std::string &wanted) const;

	bool AnyModified() const;
	bool Save(std::string &error);
	// A new dialogs file: listed in system.ltx when saved
	int AddFile(const std::string &name);

	// For the undo: whether a string existed, and its text
	struct StringState
	{
		bool exists = false;
		std::string text;
	};
	StringState GetString(const std::string &id) const;
	void RestoreString(const std::string &id, const StringState &state, int dialogFile);

private:
	int TextFileFor(int dialogFile);
	bool SaveDialogFile(int index, std::string &error);
	bool SaveStringFile(int index, std::string &error);
	bool ListNewFiles(std::string &error);
};

// The XML of a dialog, as the editor writes it. indent: the indent of the <dialog> line; nl: the newlines of the file
std::string WriteDialog(const Dialog &dialog, const std::string &indent, const std::string &nl);

// Who says every phrase of the dialog
void Speakers(const Dialog &dialog, std::map<std::string, ESpeaker> &out);

// The problems of a dialog. scripts may be null: the functions are not checked then.
void Check(const Project &project, const Dialog &dialog, const ScriptProject::Index *scripts, std::vector<Problem> &out);

// Reads everything in the background
class Loader
{
public:
	~Loader();
	void Start(const std::wstring &root, const std::string &language);
	bool Busy() const { return m_Busy; }
	std::unique_ptr<Project> Take();

private:
	std::thread m_Thread;
	std::atomic<bool> m_Busy{false};
	std::mutex m_Lock;
	std::unique_ptr<Project> m_Ready;
};

std::unique_ptr<Project> Load(const std::wstring &root, const std::string &language);
} // namespace Dlg
