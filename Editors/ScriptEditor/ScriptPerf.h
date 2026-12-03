#pragma once
// The cost of a script: how often every function runs (every frame, for every object, on an event, once) and what
// in it is known to be slow in X-Ray. A guess from the text, not a measurement: what is said is "likely costly".
// Plain STL: tested outside of the SDK.
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ScriptPerf
{
// How often a function runs
enum EFrequency
{
	kOnce,		// loading, saving, a menu
	kEvent,		// a callback of a rare event
	kFrequent,	// a callback of a frequent event (hits, sounds, keys, footsteps)
	kFrame,		// every frame
	kPerObject, // every update of every object (npc_on_update, binders, schemes)
	kFrequencyCount
};
const char *FrequencyName(EFrequency f);	 // "every frame"
const char *FrequencyShort(EFrequency f); // "frame"

enum ESeverity
{
	kLow = 1,
	kMedium = 2,
	kHigh = 3
};

struct Finding
{
	int line = 0, col = 0, length = 0; // 0-based, bytes
	ESeverity severity = kLow;
	std::string rule;  // a short id: "ini-read"
	std::string title; // one line
	std::string why;   // why it costs
	std::string fix;   // what to do, with an example
	int function = -1; // index in Report::functions
	float score = 0.f;
};

struct Function
{
	std::string name; // "my_module.on_update", "binder:update", "<function at 12>"
	int line = 0, endLine = 0;
	EFrequency frequency = kOnce;
	std::string reason;	   // why it is so frequent: "RegisterScriptCallback(\"actor_on_update\")"
	int loops = 0;		   // loops in it
	int maxDepth = 0;	   // the deepest loop
	int calls = 0;		   // calls in it
	bool throttled = false; // checks the time before working
	float score = 0.f;	   // the cost: the findings and the work, weighted by the frequency
	int findings = 0;
	int parent = -1; // the function it is declared in
};

struct Report
{
	std::vector<Function> functions;
	std::vector<Finding> findings; // sorted by the score, the costliest first
	float score = 0.f;
	std::string verdict; // "light", "moderate", "heavy", "very heavy"
};

// What a score means
const char *Verdict(float score);

// lines: the text of the script; module: its name (the file name without .script)
Report Analyze(const std::vector<std::string> &lines, const std::string &module);
Report Analyze(const std::string &text, const std::string &module);

// The source of a function with the numbers of the lines, for a question to a model
std::string FunctionSource(const std::vector<std::string> &lines, const Function &f, int maxLines = 160);

// The cost of every script of a folder, on a thread
struct FileResult
{
	std::wstring path;
	std::string name; // the module
	float score = 0.f;
	std::string verdict;
	int findings = 0;
	std::string top; // the costliest finding
	int topLine = -1;
	std::string topFunction; // the costliest function
	int functionLine = -1;
};

class Scanner
{
public:
	using Reader = std::function<bool(const std::wstring &path, std::string &text)>;
	~Scanner();
	// files: the path and the module of every script
	void Start(std::vector<std::pair<std::wstring, std::string>> files, Reader read);
	void Cancel();
	bool Busy() const { return m_Busy; }
	int Done() const { return m_Done; }
	int Total() const { return m_Total; }
	// The results when the scan is over (sorted, the costliest first): true once
	bool Take(std::vector<FileResult> &results);

private:
	std::thread m_Thread;
	std::atomic<bool> m_Busy{false}, m_Cancel{false}, m_Ready{false};
	std::atomic<int> m_Done{0}, m_Total{0};
	std::mutex m_Lock;
	std::vector<FileResult> m_Results;
};
} // namespace ScriptPerf
