#pragma once
enum TShiftState_
{
	ssNone = 0,
	ssShift = 1,
	ssLeft = 2,
	ssRight = 4,
	ssCtrl = 8,
	ssAlt = 16,
	ssMiddle = 32,
};
using TShiftState = int;
constexpr int UIToolBarSize = 40;
constexpr int UITitleBarSize = 34;
class XREUI_API XrUIManager
{
public:
	XrUIManager();
	void Push(XrUI *ui, bool need_deleted = true);
	void Draw();
    void UpdateDiscordPresence();
    static const char* GetDiscordStatus();

	virtual ~XrUIManager();

	LRESULT WndProcHandler(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
	void Initialize(HWND hWnd, IDirect3DDevice9 *device, const char *ini_path);
	void Destroy();
    static void SetWindowEffects(const float* glowColor, float glowWidth, float glowStrength,
        bool glowEnabled, bool backgroundBlur, float backgroundOpacity);
    static bool IsBackgroundBlurAvailable();
    static void SetUIScale(float scale);
    static float GetUIScale();
    static void SetMediaPlayerVisible(bool visible);
    static float GetToolBarHeight();
    static float GetTitleBarHeight();
    static void ShowAbout();
    // Editor shortcuts are ignored while a modal view is shown
    static void BlockShortcuts(bool block);
    static bool HandleWindowFrame(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam, LRESULT& result);

	void ResetBegin();
	void ResetEnd();
	virtual bool ApplyShortCut(DWORD Key, TShiftState Shift) = 0;

	inline float GetMenuBarHeight() const { return m_MenuBarHeight; }
	inline TShiftState GetShiftState() const { return m_ShiftState; };
	static xr_string ConvertCP1251ToUTF8(const char *str);
	static xr_string ConvertUTF8ToCP1251(const char *str);

protected:
    virtual xr_string DiscordEnvironment() { return "In Editor"; }
    virtual xr_string DiscordDocument() { return ""; }
    virtual void OnDrawUI();

private:
	float m_MenuBarHeight;
	void ApplyShortCut(DWORD Key);
	TShiftState m_ShiftState;
	xr_vector<XrUI *> m_UIArray;
	string_path m_name_ini;
};
