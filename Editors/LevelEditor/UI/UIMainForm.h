#pragma once
class UIStatusBar;
class UIWelcome;
class UIMarkerInfo;
class UIMainForm : public XrUI
{
public:
	UIMainForm();
	virtual ~UIMainForm();
	virtual void Draw();
	bool Frame();
	IC UILeftBarForm     *GetLeftBarForm()    { return m_LeftBar;     }
	IC UITopBarForm      *GetTopBarForm()     { return m_TopBar;      }
	IC UIRenderForm      *GetRenderForm()     { return m_Render;      }
	IC UILPropertiesFrom *GetPropertiesFrom() { return m_Properties;  }
	IC UIMainMenuForm    *GetMainMenu()       { return m_MainMenu;    }

private:
	UITopBarForm      *m_TopBar;
	UIRenderForm      *m_Render;
	UIMainMenuForm    *m_MainMenu;
	UILeftBarForm     *m_LeftBar;
	UILPropertiesFrom *m_Properties;
	UIStatusBar       *m_StatusBar;
	UIWelcome         *m_Welcome;
	UIMarkerInfo      *m_MarkerInfo;

private:
	void DrawContextMenu();
	void DrawWorkspace();
};
extern UIMainForm *MainForm;

namespace GamedataHotReload
{
    bool Enabled();
    void SetEnabled(bool enabled);
    void Request();
    LPCSTR Status();
}
