//---------------------------------------------------------------------------
#ifndef LogFormH
#define LogFormH
//---------------------------------------------------------------------------

class UILogForm
{
public:
	static void AddMessage(TMsgDlgType mt, const xr_string &msg);
	static void AddMessage(const xr_string &msg) { AddMessage(mtCustom, msg); }
	static void AddDlgMessage(TMsgDlgType mt, const xr_string &msg);
	static void AddDlgMessage(const xr_string &msg) { AddDlgMessage(mtCustom, msg); }
	static ECORE_API void Show();
	static void Hide();
	static void Update();
	static void Destroy();
	static ECORE_API u32 ErrorCount();
	static ECORE_API u32 WarningCount();
	static ECORE_API LPCSTR LastError();

private:
	static xr_vector<xr_string> *List;
	static xr_vector<xr_string> *GetList();
	static bool bAutoScroll;
	static u32 nErrors, nWarnings;
	static xr_string LastErrorText;
	static int Level; // 0 - everything, 1 - warnings, 2 - errors
	static int selectedLine;
};
//---------------------------------------------------------------------------
#endif
