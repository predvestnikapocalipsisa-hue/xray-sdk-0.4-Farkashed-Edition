#pragma once
// The Script Editor: documents, the scripts of the game, the API of the engine, completion and checks
#include "AiAssist.h"
#include "CodeEditor.h"
#include "ScriptApi.h"
#include "ScriptApiFetch.h"
#include "ScriptPerf.h"
#include "ScriptProject.h"
#include <memory>
#include <unordered_map>
#include <unordered_set>

// The API with indexes for the highlighting and the completion
struct ApiIndex
{
	ScriptApi::Api api;
	std::unordered_map<std::string, const ScriptApi::Class *> classes;
	std::unordered_map<std::string, const ScriptApi::Namespace *> namespaces;
	std::unordered_map<std::string, std::vector<const ScriptApi::Function *>> globals;
	// every method and property of every class, by name, with its class
	std::unordered_map<std::string, std::vector<std::pair<const ScriptApi::Class *, const ScriptApi::Function *>>> methods;
	std::unordered_map<std::string, std::vector<std::pair<const ScriptApi::Class *, const ScriptApi::Property *>>> properties;
	void Build();
};

// What the reference shows: one of them is set
struct ApiItem
{
	const ScriptApi::Class *cls = nullptr;
	const ScriptApi::Namespace *ns = nullptr;
	const ScriptApi::Function *fn = nullptr;
	const ScriptApi::Property *prop = nullptr;
	const ScriptApi::Constant *constant = nullptr;
	bool operator==(const ApiItem &o) const { return cls == o.cls && ns == o.ns && fn == o.fn && prop == o.prop && constant == o.constant; }
	bool Empty() const { return !cls && !ns && !fn && !prop && !constant; }
};

class LuaChecker
{
public:
	~LuaChecker();
	// False: no LuaJIT. line is 0-based, -1 when the text is right
	bool Check(const std::string &code, const std::string &name, int &line, std::string &message);
	bool Available() { return Load(); }

private:
	bool Load();
	void *m_Module = nullptr;
	void *m_State = nullptr;
	bool m_Failed = false;
	void *(*m_NewState)() = nullptr;
	int (*m_LoadBuffer)(void *, const char *, size_t, const char *) = nullptr;
	const char *(*m_ToString)(void *, int, size_t *) = nullptr;
	void (*m_SetTop)(void *, int) = nullptr;
	void (*m_Close)(void *) = nullptr;
};

class ScriptIde
{
	friend class IdeLint;

public:
	ScriptIde();
	~ScriptIde();

	void Init();
	void Shutdown();

	bool AnyModified() const;
	// Asks about every modified document: false when the user cancels
	bool AskSaveAll();

	void DrawMenu();
	void DrawToolbarExtras();
	void DrawPanels();
	void DrawCentral(const ImVec2 &min, const ImVec2 &max);
	// Another editor (the dialogs) asks to show a script at a line: done on the next frame of the Script Editor
	static void RequestOpen(const std::wstring &path, int line);
	void DrawOverlays();

	void Undo();
	void Redo();
	bool SaveActive();
	bool SaveAll();
	bool WantsKeyboard() const;
	const char *Caption() const;

private:
	struct Document
	{
		std::wstring path; // empty: not saved yet
		unsigned long long diskWriteTime = 0;
		std::string title;
		int id = 0;
		CodeEditor editor;
		ScriptProject::Encoding encoding;
		unsigned checked = ~0u;
		double changedAt = 0;
		unsigned lastVersion = 0;
		std::vector<CodeEditor::Marker> errors;
		std::vector<ScriptProject::Symbol> outline;
		unsigned outlineVersion = ~0u;
		// the cost of the script
		ScriptPerf::Report perf;
		unsigned perfVersion = ~0u;
		std::vector<CodeEditor::Marker> perfMarkers;
	};

	struct Candidate
	{
		enum EKind
		{
			kKeyword,
			kFunction,
			kMethod,
			kProperty,
			kClass,
			kNamespace,
			kConstant,
			kModule,
			kScript,
			kWord,
			kLibrary,
			kSnippet
		};
		EKind kind = kWord;
		std::string text, insert, detail, owner;
		const ScriptApi::Function *fn = nullptr;
		int score = 0;
	};

	// ---- documents
	Document *Active() { return m_Active >= 0 && m_Active < int(m_Docs.size()) ? m_Docs[m_Active].get() : nullptr; }
	Document *Open(const std::wstring &path, int line = -1, int col = 0);
	void NewDocument();
	bool Save(Document &doc, bool as = false);
	bool SaveToPath(Document &doc, const std::wstring &path);
	void OpenPicker();
	bool Close(int index); // false: canceled
	void Setup(Document &doc);
	void Check(Document &doc, bool now = false);
	void UpdateOutline(Document &doc);
	void Activate(int index);

	// ---- the scripts folder
	void SetRoot(const std::wstring &root);
	std::wstring DefaultRoot() const;
	void Reindex();

	// ---- the API
	void SelectEngine(const std::string &id);
	void LoadApi();
	std::wstring ApiCache(const std::string &id) const;
	void FetchApi();
	void RecolorAll();
	void ReloadExternalChanges();

	// ---- understanding the code
	CodeEditor::EColor Classify(const std::string &word, char before) const;
	void GoTo(const std::string &word, const std::string &qualifier);
	void ShowApi(const ApiItem &item, const std::string &search);

	// ---- completion and hints
	void UpdateCompletion(Document &doc);
	void Collect(Document &doc, const std::string &word, const std::string &qualifier, char separator);
	void DrawCompletion(Document &doc);
	void Accept(Document &doc, const Candidate &c);
	void DrawHover(Document &doc);
	bool Describe(const std::string &word, const std::string &qualifier, Document &doc);

	// ---- drawing
	void DrawFiles();
	void DrawOutline();
	void DrawReference();
	void DrawApiTree();
	void DrawApiDetails();
	void DrawProblems();
	void DrawSearch();
	// ---- the cost of the scripts and the model that suggests how to make them faster (ScriptPerfPanel.cpp)
	void UpdatePerf(Document &doc, bool now = false);
	void ApplyMarkers(Document &doc);
	void DrawPerformance();
	void DrawPerfFile(Document *doc);
	void DrawPerfProject();
	void DrawAi(Document *doc);
	void AskAi(Document &doc, int function, const std::string &question = std::string());
	bool ReplaceFunction(Document &doc, const std::string &name, const std::string &code);
	void StartPerfScan();
	void DrawFindBar(Document &doc);
	void DrawStatus(Document *doc, const ImVec2 &min, const ImVec2 &max);
	void DrawWelcome(const ImVec2 &min, const ImVec2 &max);
	void HandleShortcuts();
	void DrawSignature(const ScriptApi::Function &f, const std::string &owner, const char *separator, bool wrap);
	void SignatureLine(const ScriptApi::Function &f, const std::string &owner, const char *separator);
	void RebuildApiSearch();

	// ---- settings
	void LoadSettings();
	void SaveSettings();
	std::wstring SettingsFolder() const;
	void Remember(const std::wstring &path);

	std::vector<std::unique_ptr<Document>> m_Docs;
	int m_Active = -1, m_SelectTab = -1, m_NextId = 1;
	float m_FontScale = 1.f;

	std::wstring m_Root;
	std::shared_ptr<ScriptProject::Index> m_Project;
	ScriptProject::Indexer m_Indexer;
	std::vector<std::wstring> m_Recent;
	char m_FileFilter[128] = {};
	char m_OutlineFilter[128] = {};

	std::string m_Engine = "cop";
	std::string m_Token;
	std::unique_ptr<ApiIndex> m_Api;
	ScriptApi::Fetcher m_Fetcher;
	std::string m_FetchError;
	char m_ApiFilter[128] = {};
	std::string m_ApiFilterBuilt;
	const ApiIndex *m_ApiBuiltFor = nullptr;
	struct ApiHit
	{
		ApiItem item;
		std::string label, owner;
	};
	std::vector<ApiHit> m_ApiHits;
	ApiItem m_ApiSelected;
	bool m_ApiScroll = false;

	LuaChecker m_Lua;

	// completion
	bool m_CompleteOpen = false;
	std::vector<Candidate> m_Candidates;
	int m_CompleteIndex = 0;
	float m_CompleteScroll = 0;
	unsigned m_CompleteVersion = ~0u;
	int m_CompleteLine = -1, m_CompleteCol = -1;
	ImVec2 m_CompleteMin = ImVec2(0, 0), m_CompleteMax = ImVec2(0, 0);
	bool m_CompleteForced = false;

	// hover
	std::string m_HoverKey;
	double m_HoverStart = 0;

	// find bar
	bool m_FindOpen = false, m_FindFocus = false, m_FindCase = false, m_FindWord = false;
	int m_FindMode = 0; // 0 find, 1 replace, 2 go to line
	char m_FindText[256] = {}, m_ReplaceText[256] = {}, m_LineText[16] = {};

	// find in files
	ScriptProject::Searcher m_Searcher;
	std::vector<ScriptProject::Hit> m_Hits;
	char m_SearchText[256] = {};
	bool m_SearchCase = false, m_SearchWord = false, m_SearchFocus = false;
	std::string m_SearchDone;

	// the cost of the scripts
	bool m_PerfMarks = true;
	int m_PerfMode = 0; // 0 this script, 1 all the scripts
	int m_PerfSelected = -1;
	ScriptPerf::Scanner m_PerfScanner;
	std::vector<ScriptPerf::FileResult> m_PerfRows;
	// the model
	AiAssist::Client m_Ai;
	std::string m_AiModel = "qwen2.5-coder:7b", m_AiLanguage = "Russian";
	int m_AiDoc = -1;		   // the id of the document the answer is about
	std::string m_AiFunction; // the function it is about
	bool m_AiProbed = false;
	char m_AiQuestion[512] = {};

	bool m_ShowToken = false;
	char m_TokenText[128] = {};
};

extern ScriptIde *Ide;
