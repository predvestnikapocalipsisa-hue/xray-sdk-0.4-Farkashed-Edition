#pragma once
// The configs of the game (.ltx): the sections with their parents and parameters, the folder of all of them,
// and what the scripts of the game read from them. Plain STL and Win32.
#include <string>
#include <vector>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <thread>
#include <atomic>
#include <unordered_map>
#include <unordered_set>

namespace Ltx
{
struct Entry
{
	std::string key, value; // the value without its comment, trimmed
	int line = 0, keyCol = 0, valueCol = -1; // bytes; valueCol -1: no "="
	char modifier = 0;						  // DLTX: '!' removes the parameter
};

struct Section
{
	std::string name;
	std::vector<std::string> parents;
	std::vector<int> parentCols;
	int line = 0, nameCol = 0, endLine = 0; // endLine: the last line of the section
	char modifier = 0;						// DLTX: '!' changes a section declared before, '@' adds to it
	std::vector<Entry> entries;
	const Entry *Find(const std::string &key) const;
};

struct Include
{
	std::string path;
	int line = 0, col = 0;
};

struct Problem
{
	int line = 0, col = -1, length = 0;
	std::string message;
};

struct Document
{
	std::vector<Section> sections;
	std::vector<Include> includes;
	std::vector<Problem> problems;
	// the section a line is in, -1 before the first one
	int SectionAt(int line) const;
};

Document Parse(const std::vector<std::string> &lines);
Document Parse(const std::string &text);

// The parts of one line
struct Line
{
	enum EKind
	{
		kEmpty,
		kComment,
		kSection,
		kEntry,
		kInclude,
		kBroken
	};
	EKind kind = kEmpty;
	int commentCol = -1;   // where ";" starts
	int nameCol = -1, nameEnd = -1; // section name / key
	int valueCol = -1, valueEnd = -1;
	int colonCol = -1;     // ":" of the parents
};
Line Split(const std::string &line);

std::string Lower(std::string s);

struct File
{
	std::wstring path;
	std::string relative; // UTF-8, from the root
	std::vector<Section> sections;
	std::vector<Include> includes;
};

// A class registered by the scripts: cs_register(object_factory, "ce_smart_zone", "se_smart_terrain.se_smart_terrain", "SMRTTRRN", "smart_terrain")
struct ScriptClass
{
	std::string clsid, client, server, script, file;
	int line = 0;
};

struct Index
{
	std::wstring root, scripts;
	std::vector<File> files;
	// a section by its lowercase name: the file and the section in it, every declaration
	std::unordered_map<std::string, std::vector<std::pair<int, int>>> sections;
	std::unordered_map<std::string, std::vector<std::string>> children; // lowercase parent -> sections inheriting it
	std::unordered_map<std::string, int> keyUses;						// how often a parameter is set in the configs
	std::unordered_set<std::string> scriptKeys;							// the parameters the scripts read
	std::vector<ScriptClass> scriptClasses;
	std::map<std::string, std::string> luaBases; // class "se_smart_terrain" (cse_alife_smart_zone)
	std::vector<std::string> sectionNames;		 // every name as it is written, sorted

	const Section *Find(const std::string &name, const File **file = nullptr) const;
	const ScriptClass *FindScriptClass(const std::string &clsid) const;
};

class Indexer
{
public:
	~Indexer();
	void Start(const std::wstring &root, const std::wstring &scripts);
	bool Busy() const { return m_Busy; }
	std::shared_ptr<Index> Take();

private:
	std::thread m_Thread;
	std::atomic<bool> m_Busy{false}, m_Cancel{false};
	std::mutex m_Lock;
	std::shared_ptr<Index> m_Ready;
};

// What the scripts read and register: for the tests too
void ReadScript(const std::string &text, const std::string &file, Index &index);
} // namespace Ltx
