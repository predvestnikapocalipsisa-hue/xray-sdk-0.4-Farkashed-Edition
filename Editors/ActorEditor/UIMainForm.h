#pragma once
class UIMainForm : public XrUI
{
public:
	// Embedded: a workspace of the SDK. The host owns the engine and the render view.
	UIMainForm(bool embedded = false);
	virtual ~UIMainForm();
	virtual void Draw();
	bool Frame();
	static void ResetWorkspace();
	IC UILeftBarForm *GetLeftBarForm() { return m_LeftBar; }
	IC UITopBarForm *GetTopBarForm() { return m_TopBar; }
	IC UIKeyForm *GetKeyForm() { return m_KeyForm; }

	IC UIRenderForm *GetRenderForm() { return m_Render; }
	IC bool IsEmbedded() const { return m_Embedded; }

	// The parts of the frame, for the workspace
	void DrawMenu();
	void DrawToolbar();
	void DrawPanels();

private:
	UITopBarForm *m_TopBar;
	UIRenderForm *m_Render;
	UIMainMenuForm *m_MainMenu;
	UILeftBarForm *m_LeftBar;
	UIKeyForm *m_KeyForm;
	bool m_Embedded;
};
extern UIMainForm *MainForm;
