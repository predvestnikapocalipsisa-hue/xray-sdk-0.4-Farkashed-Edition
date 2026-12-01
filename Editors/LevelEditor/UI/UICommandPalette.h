#pragma once
#include <functional>

// Search through commands, tools, recent levels and objects of the scene (Ctrl+Space)
class UICommandPalette
{
public:
	static void Open();
	static void Draw();

private:
	struct SItem
	{
		xr_string title;
		xr_string category;
		xr_string shortcut;
		LPCSTR icon;
		std::function<void()> action;
	};
	struct SMatch
	{
		int item;
		int score;
	};
	static void Collect();
	static void CollectObjects(LPCSTR query);
	static void Filter();

	static xr_vector<SItem> s_Items;
	static xr_vector<SItem> s_Objects;
	static xr_vector<SMatch> s_Matches;
	static char s_Query[128];
	static int s_Selected;
	static bool s_Open;
	static bool s_Focus;
	static bool s_Scroll;
	static float s_Phase;
	static float s_Marker;
};
