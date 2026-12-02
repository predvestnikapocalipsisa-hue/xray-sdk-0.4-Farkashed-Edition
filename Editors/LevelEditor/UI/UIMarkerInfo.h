#pragma once

// Markers of the viewport are buttons: a name under the cursor, a card of the object after a click
class UIMarkerInfo
{
public:
	void Draw();

private:
	struct SRow
	{
		LPCSTR name;
		xr_string value;
	};
	void Open(CCustomObject *object);
	void Choose(CCustomObject *object);
	void Fly(CCustomObject *object);
	void Collect(CCustomObject *object);
	bool DrawCard(CCustomObject *object, const ImVec2 &min, const ImVec2 &max);

	// Objects are remembered by name: they can be deleted at any moment
	xr_string m_Name;
	ObjClassID m_Class = OBJCLASS_DUMMY;
	xr_vector<SRow> m_Rows;
	LPCSTR m_Icon = nullptr;
	float m_Phase = 0.f;
	float m_Content = 0.f; // appearance of the rows
	bool m_Open = false;
	bool m_Placed = false;
	ImVec2 m_Pos = ImVec2(0, 0);
	ImVec2 m_Size = ImVec2(0, 0);
	u32 m_NextUpdate = 0;

	xr_string m_HoverName;
	xr_string m_HoverClass;
	ImVec2 m_HoverPos = ImVec2(0, 0);
	float m_HoverPhase = 0.f;
};
