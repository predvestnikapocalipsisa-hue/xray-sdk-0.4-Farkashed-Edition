#pragma once
// The Config Editor: the .ltx files of the game with what the engine reads from them at hand:
// the classes of the objects, the parameters every class takes, their types and the checks of all of it
#include "CodeEditor.h"
#include "ConfigApi.h"
#include "LtxLint.h"
#include "LtxProject.h"
#include "ScriptApiFetch.h"
#include "ScriptProject.h"
#include <memory>

class ConfigIde
{
public:
	ConfigIde();
	~ConfigIde();

	void Init();
	void Shutdown();

	bool AnyModified() const;
	bool AskSaveAll();

	void DrawMenu();
	void DrawToolbarExtras();
	void DrawPanels();
	void DrawCentral(const ImVec2 &min, const ImVec2 &max);
	void DrawOverlays() {}

	void Undo();
	void Redo();
	bool SaveActive();
	bool SaveAll();
	bool WantsKeyboard() const;
	const char *Caption() const;

private:
	struct Document
	{
		std::wstring path;
		unsigned long long diskWriteTime = 0;
		std::string title;
		int id = 0;
		CodeEditor editor;
		ScriptProject::Encoding encoding;
		unsigned checked = ~0u;
		double changedAt = 0;
		unsigned lastVersion = 0;
		std::vector<CodeEditor::Marker> errors;
		// the text as sections, up to date with every change
		Ltx::Document parsed;
		unsigned parsedVersion = ~0u;
		std::vector<int> lineSection;	  // the section of every line
		std::vector<LtxLint::Kind> kinds; // of every section
		LtxLint::World world;
	};

	struct Candidate
	{
		enum EKind
		{
			kKey,
			kRequired,
			kClass,
			kSection,
			kValue
		};
		EKind kind = kKey;
		std::string text, detail, note, value; // value: what follows "=" of a new parameter
		int score = 0;
	};

	// ---- documents
	Document *Active() { return m_Active >= 0 && m_Active < int(m_Docs.size()) ? m_Docs[m_Active].get() : nullptr; }
	Document *Open(const std::wstring &path, int line = -1, int col = 0);
	void NewDocument();
	bool Save(Document &doc, bool as = false);
	bool SaveToPath(Document &doc, const std::wstring &path);
	void OpenPicker();
	bool Close(int index);
	void Setup(Document &doc);
	void Parse(Document &doc);
	void Check(Document &doc, bool now = false);
	void Activate(int index);
	void RecolorAll();
	void ReloadExternalChanges();

	// ---- the folder
	void SetRoot(const std::wstring &root);
	std::wstring DefaultRoot() const;
	std::wstring ScriptsFolder() const;
	void Reindex();

	// ---- the API
	void SelectEngine(const std::string &id);
	void LoadApi();
	std::wstring ApiCache(const std::string &id) const;
	void FetchApi();
	bool HasApi() const { return m_ApiData != nullptr; }

	// ---- understanding the text
	void ColorLine(Document &doc, int line, const std::string &text, std::vector<unsigned char> &colors);
	const LtxLint::Kind *KindAt(Document &doc, int line);
	const Ltx::Section *SectionAt(Document &doc, int line);
	void GoTo(Document &doc, const std::string &word);
	bool GoToSection(const std::string &name);
	void OpenSource(const std::string &file, int line);

	// ---- completion and hints
	void UpdateCompletion(Document &doc);
	void Collect(Document &doc);
	void DrawCompletion(Document &doc);
	void Accept(Document &doc, const Candidate &c);
	void DrawHover(Document &doc);
	bool Describe(Document &doc, const std::string &word, CodeEditor::Coord at);
	void DescribeSection(Document &doc, const std::string &name);
	void DescribeKey(const LtxLint::Kind *kind, const std::string &key);
	void DescribeClsid(const std::string &id);
	void AddMissing(Document &doc);

	// ---- drawing
	void DrawFiles();
	void DrawOutline();
	void DrawClasses();
	void DrawClassDetails();
	void DrawProblems();
	void DrawSearch();
	void DrawFindBar(Document &doc);
	void DrawStatus(Document *doc, const ImVec2 &min, const ImVec2 &max);
	void DrawWelcome(const ImVec2 &min, const ImVec2 &max);
	void HandleShortcuts();
	void InsertParameter(const ConfigApi::Key &key);

	// ---- settings
	void LoadSettings();
	void SaveSettings();
	std::wstring SettingsFolder() const;
	void Remember(const std::wstring &path);

	std::vector<std::unique_ptr<Document>> m_Docs;
	int m_Active = -1, m_SelectTab = -1, m_NextId = 1;
	float m_FontScale = 1.f;

	std::wstring m_Root;
	std::shared_ptr<Ltx::Index> m_Project;
	Ltx::Indexer m_Indexer;
	std::vector<std::wstring> m_Recent;
	char m_FileFilter[128] = {};
	char m_OutlineFilter[128] = {};

	std::string m_Engine = "cop";
	std::string m_Token;
	std::unique_ptr<ConfigApi::Api> m_ApiData;
	ConfigApi::Index m_Api;
	ScriptApi::Fetcher m_Fetcher;
	std::string m_FetchError;
	bool m_ShowToken = false;
	char m_TokenText[128] = {};

	// the reference
	char m_ClassFilter[128] = {};
	std::string m_SelClsid, m_SelKey;
	bool m_ClassScroll = false;

	// completion
	bool m_CompleteOpen = false, m_CompleteForced = false;
	std::vector<Candidate> m_Candidates;
	int m_CompleteIndex = 0;
	float m_CompleteScroll = 0;
	unsigned m_CompleteVersion = ~0u;
	int m_CompleteLine = -1, m_CompleteCol = -1;
	ImVec2 m_CompleteMin = ImVec2(0, 0), m_CompleteMax = ImVec2(0, 0);

	std::string m_HoverKey;
	double m_HoverStart = 0;

	// find bar
	bool m_FindOpen = false, m_FindFocus = false, m_FindCase = false, m_FindWord = false;
	int m_FindMode = 0;
	char m_FindText[256] = {}, m_ReplaceText[256] = {}, m_LineText[16] = {};

	// find in files
	ScriptProject::Searcher m_Searcher;
	std::vector<ScriptProject::Hit> m_Hits;
	char m_SearchText[256] = {};
	bool m_SearchCase = false, m_SearchWord = false, m_SearchFocus = false;
	std::string m_SearchDone;
};

extern ConfigIde *CfgIde;
