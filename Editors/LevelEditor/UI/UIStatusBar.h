#pragma once

// Strip at the bottom of the window, notifications about errors
class UIStatusBar
{
public:
	void Draw();
	// Refreshed a few times per second: the scene is walked for it
	static int Selected() { return s_Selected; }
	static int Objects() { return s_Objects; }

private:
	void UpdateCounters();
	void WatchErrors();

	static int s_Selected;
	static int s_Objects;
	float m_History[64] = {};
	int m_HistoryPos = 0;
	float m_Fps = 0.f;
	float m_Memory = 0.f;
	u32 m_NextUpdate = 0;
	u32 m_Errors = u32(-1);
	u32 m_PendingErrors = 0;
	u32 m_PendingTime = 0;
	float m_ErrorPulse = 0.f;
};

// Icon of an object class, nullptr for unknown ones
LPCSTR ObjectClassIcon(ObjClassID cls);
xr_string ShortcutText(const xr_shortcut &shortcut);
xr_string CommandShortcutText(u32 command, int sub = 0);
