#pragma once
// The scripts of the game on the disk: the files, what they declare, reading and writing with their encoding,
// the search through all of them. Plain STL and Win32.
#include <string>
#include <vector>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <atomic>
#include <set>
#include <unordered_set>
#include <unordered_map>

namespace ScriptProject
{
// A function or a class declared by a script
struct Symbol
{
	enum EKind
	{
		kFunction, // function name(...) / name = function(...)
		kLocal,	   // local function name(...)
		kMethod,   // function class:name(...) / function class.name(...)
		kClass	   // class "name" (base)
	};
	EKind kind = kFunction;
	std::string name;	// for a method: its own name
	std::string owner;	// for a method: the class
	std::string params; // "(a, b)"
	std::string base;	// for a class
	int line = 0;		// 0-based
};

// The declarations of a text, in the order of the lines
std::vector<Symbol> Outline(const std::vector<std::string> &lines);
std::vector<Symbol> Outline(const std::string &text);

struct File
{
	std::wstring path;
	std::string relative; // UTF-8, from the root: "sim\\smart_terrain.script"
	std::string module;	  // the name a script is called by: "smart_terrain"
	std::vector<Symbol> symbols;
	// what other scripts can call as module.name: the functions and the variables at the top of the file
	std::set<std::string> globals;
};

// The names at the top of a script (not local): name = ..., function name(...)
void TopLevelNames(const std::string &text, std::set<std::string> &names);

// Everything known about the folder of the scripts. Built in the background, read on the main thread.
struct Index
{
	std::wstring root;
	std::vector<File> files;
	std::map<std::string, int> modules; // module -> file
	std::unordered_set<std::string> methods; // of every class of every script
	std::unordered_set<std::string> fields;	 // owner.name defined by a script: function string.trim()
	std::unordered_map<std::string, int> uses; // calls in all the scripts: "name" and ":method"
	std::unordered_set<std::string> globals; // class "name" and _G.name of every script: real globals
	const File *FindModule(const std::string &name) const;
	// A global function of a script: module.name()
	const Symbol *FindFunction(const std::string &module, const std::string &name) const;
};

class Indexer
{
public:
	~Indexer();
	void Start(const std::wstring &root);
	bool Busy() const { return m_Busy; }
	// The new index once it is ready
	std::shared_ptr<Index> Take();

private:
	std::thread m_Thread;
	std::atomic<bool> m_Busy{false}, m_Cancel{false};
	std::mutex m_Lock;
	std::shared_ptr<Index> m_Ready;
};

struct Hit
{
	std::wstring path;
	std::string relative;
	int line = 0, col = 0, length = 0;
	std::string text; // the line, UTF-8
};

class Searcher
{
public:
	~Searcher();
	void Start(const std::vector<std::pair<std::wstring, std::string>> &files, const std::string &query, bool matchCase, bool wholeWord);
	void Cancel() { m_Cancel = true; }
	bool Busy() const { return m_Busy; }
	float Progress() const { return m_Total ? float(m_Done) / float(m_Total) : 0.f; }
	// The results found so far are moved out
	void Take(std::vector<Hit> &into);

private:
	std::thread m_Thread;
	std::atomic<bool> m_Busy{false}, m_Cancel{false};
	std::atomic<int> m_Done{0}, m_Total{0};
	std::mutex m_Lock;
	std::vector<Hit> m_Hits;
};

// ---- files
struct Encoding
{
	bool utf8 = false, bom = false, crlf = true;
};
bool ReadText(const std::wstring &path, std::string &utf8, Encoding &encoding);
bool WriteText(const std::wstring &path, const std::string &utf8, const Encoding &encoding);
bool ReadBytes(const std::wstring &path, std::string &bytes);

std::wstring Widen(const std::string &utf8);
std::string Narrow(const std::wstring &wide);
std::wstring FileName(const std::wstring &path);
std::wstring Folder(const std::wstring &path);
bool Exists(const std::wstring &path);
} // namespace ScriptProject
