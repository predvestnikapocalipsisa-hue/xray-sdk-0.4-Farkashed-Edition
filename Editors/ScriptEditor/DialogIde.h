#pragma once
// The Dialog Editor: the dialogs of the game as graphs of phrases. The texts are edited in place, the conditions and
// the actions are bound to the functions of the scripts (picked from all of them or made on the spot), every change
// can be undone, a dialog can be played through before the game sees it.
#include "DialogModel.h"
#include "ScriptProject.h"
#include <map>
#include <memory>
#include <set>

class DialogIde
{
public:
	DialogIde();
	~DialogIde();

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
	bool SaveActive() { return SaveAll(); }
	bool SaveAll();
	bool WantsKeyboard() const;
	const char *Caption() const;

private:
	// ---- where the phrases are on the canvas, for every dialog
	struct View
	{
		ImVec2 pan = ImVec2(40, 40);
		float zoom = 1.f;
		bool placed = false; // the positions were made (by the layout or by the user)
		bool fit = true;	 // fit the view on the next frame
		std::map<std::string, ImVec2> pos;
	};

	// ---- the undo: a dialog as it was, its texts and where its phrases were
	struct Snapshot
	{
		Dlg::Dialog *target = nullptr;
		Dlg::Dialog copy;
		std::map<std::string, Dlg::Project::StringState> strings;
		std::map<std::string, ImVec2> pos;
		std::string label;
	};

	// The kinds of the bindings of a phrase or a dialog
	enum ESlot
	{
		kPrecondition,
		kHasInfo,
		kDontHasInfo,
		kAction,
		kGiveInfo,
		kDisableInfo,
		kScriptText,
		kInitFunc,
		kSlotCount
	};

	// ---- the project
	void Reload();
	void TakeProject();
	std::wstring DefaultRoot() const;
	Dlg::Dialog *Active();
	void OpenDialog(Dlg::Dialog *dialog, const std::string &phrase = std::string());
	void CloseDialog(int index);
	void Changed(); // the problems are found again

	// ---- changes
	void Capture(Dlg::Dialog *dialog, const char *label);
	void Restore(const Snapshot &s);
	Snapshot Take(Dlg::Dialog *dialog, const char *label);
	void Touch(Dlg::Dialog *dialog);
	Dlg::Phrase *AddPhrase(Dlg::Dialog *dialog, const ImVec2 &at, const std::string &from = std::string());
	void DeletePhrases(Dlg::Dialog *dialog, const std::set<std::string> &ids);
	void Link(Dlg::Dialog *dialog, const std::string &from, const std::string &to);
	void Unlink(Dlg::Dialog *dialog, const std::string &from, const std::string &to);
	void DuplicatePhrases(Dlg::Dialog *dialog);
	Dlg::Dialog *NewDialog(const std::string &id, int file, bool withAnswer);
	Dlg::Dialog *DuplicateDialog(Dlg::Dialog *source);
	void DeleteDialog(Dlg::Dialog *dialog);
	void RenameDialog(Dlg::Dialog *dialog, const std::string &id);
	void SetPhraseText(Dlg::Dialog *dialog, Dlg::Phrase &phrase, const std::string &text);
	std::string ShownText(const Dlg::Phrase &phrase, bool *found = nullptr) const;

	// ---- the canvas
	float CardHeight(const Dlg::Phrase &phrase) const;
	void Arrange(Dlg::Dialog *dialog, View &view);
	void FitView(Dlg::Dialog *dialog, View &view, const ImVec2 &size);
	void DrawCanvas(Dlg::Dialog *dialog, const ImVec2 &min, const ImVec2 &max);
	void DrawCanvasBar(Dlg::Dialog *dialog, View &view, const ImVec2 &min, const ImVec2 &max);
	void CenterOn(Dlg::Dialog *dialog, const std::string &phrase);

	// ---- the panels
	void DrawList();
	void DrawInspector();
	void DrawPhraseInspector(Dlg::Dialog *dialog, Dlg::Phrase &phrase);
	void DrawDialogInspector(Dlg::Dialog *dialog);
	void DrawProblems();
	void DrawPreview();
	void DrawWelcome(const ImVec2 &min, const ImVec2 &max);
	void DrawNewDialogPopup();
	void HandleShortcuts();

	// ---- the bindings: functions of the scripts and info portions
	bool DrawSlotList(Dlg::Dialog *dialog, const char *title, const char *hint, ESlot slot, std::vector<std::string> &items, const std::string &phraseId);
	bool DrawFunctionSlot(Dlg::Dialog *dialog, const char *label, ESlot slot, std::string &value, const std::string &phraseId);
	bool DrawPicker(Dlg::Dialog *dialog, ESlot slot, const std::string &phraseId, std::string &picked);
	void DrawFunctionTip(const std::string &name);
	void DrawInfoTip(const std::string &info);
	bool FunctionKnown(const std::string &name, const ScriptProject::File **file = nullptr, const ScriptProject::Symbol **symbol = nullptr) const;
	void OpenFunction(const std::string &name);
	bool CreateFunction(const std::string &module, const std::string &name, ESlot slot, const std::string &dialogId, bool open);
	std::string DefaultModule(Dlg::Dialog *dialog) const;
	std::string SuggestFunctionName(Dlg::Dialog *dialog, ESlot slot, const std::string &phraseId) const;
	const std::vector<std::string> &FileLines(const std::wstring &path);

	// ---- the preview
	void PreviewRestart();
	bool PreviewAvailable(const Dlg::Phrase &p, std::string *why) const;
	void PreviewSay(const std::string &id);
	bool PreviewByActor(size_t index) const; // who says the phrase said at this place of the talk
	static bool Silent(const Dlg::Phrase &p);	 // no text: the game says it without showing it
	std::map<std::string, bool> m_Starters;		 // who begins a dialog, where the user set it: true for the character

	// ---- settings
	void LoadSettings();
	void SaveSettings();
	std::wstring SettingsFolder() const;

	// the project
	std::wstring m_Root;
	std::string m_Language;
	std::unique_ptr<Dlg::Project> m_Project;
	Dlg::Loader m_Loader;
	ScriptProject::Indexer m_ScriptIndexer;
	std::shared_ptr<ScriptProject::Index> m_Scripts;
	std::map<std::wstring, std::vector<std::string>> m_FileLines;
	std::vector<std::string> m_SavedOpen; // the dialogs open at the last exit
	std::map<std::string, std::map<std::string, ImVec2>> m_SavedPos;

	// the open dialogs
	std::vector<Dlg::Dialog *> m_Open;
	int m_ActiveTab = -1, m_SelectTab = -1;
	std::map<Dlg::Dialog *, View> m_Views;
	std::set<std::string> m_Sel; // the selected phrases of the active dialog
	std::string m_SelFrom, m_SelTo; // a selected link
	bool m_FocusText = false;
	bool m_CanvasFocused = false;

	// the canvas at work
	enum EDrag
	{
		kNone,
		kMoveNodes,
		kLink,
		kBox,
		kPan
	} m_Drag = kNone;
	std::string m_DragNode;
	ImVec2 m_DragStart, m_BoxStart;
	bool m_DragCaptured = false;
	ImVec2 m_ContextAt;
	std::string m_ContextNode;

	// the undo
	std::vector<Snapshot> m_UndoStack, m_RedoStack;
	unsigned m_Version = 1, m_CheckedVersion = 0;
	std::map<Dlg::Dialog *, std::vector<Dlg::Problem>> m_Problems;
	int m_ProblemCount = 0, m_ErrorCount = 0;

	// the panels
	char m_Filter[128] = {};
	bool m_ProblemsAll = false;
	// the inspector's text being edited
	std::string m_EditText, m_EditId, m_EditDialogId;
	const void *m_EditFor = nullptr;
	bool m_TextActive = false;

	// the picker
	char m_PickFilter[128] = {};
	int m_PickIndex = 0;
	bool m_PickFocus = false;
	std::string m_NewModule;
	char m_NewName[128] = {};
	bool m_NewOpen = true;

	// the new dialog
	bool m_NewDialogOpen = false;
	char m_NewDialogId[128] = {};
	int m_NewDialogFile = 0;
	bool m_NewDialogAnswer = true;
	char m_NewFileName[128] = {};

	// the preview
	Dlg::Dialog *m_PreviewDialog = nullptr;
	std::vector<std::string> m_PreviewSaid;
	std::set<std::string> m_PreviewInfos, m_PreviewStartInfos;
	std::map<std::string, bool> m_PreviewFunctions; // a script condition: does it pass
	bool m_PreviewShowHidden = true;
	bool m_PreviewScroll = false;
	bool m_PreviewFocus = false;
};

extern DialogIde *DlgIde;
