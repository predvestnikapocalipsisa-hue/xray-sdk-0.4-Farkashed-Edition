#pragma once
typedef fastdelegate::FastDelegate0<> TOnRenderContextMenu;
// Controls floating over the scene
struct SViewportHud
{
	ImVec2 min[8], max[8];
	int count = 0;
	float fade = 0.7f, gizmo = 0.f, width = 0.f;
	// The mouse over this place does not reach the scene
	void Add(const ImVec2 &a, const ImVec2 &b)
	{
		if (count < 8)
		{
			min[count] = a;
			max[count++] = b;
		}
	}
	bool Contains(const ImVec2 &p) const;
	void Draw(const ImVec2 &origin, const ImVec2 &size, bool busy);
};

class ECORE_API UIRenderForm : public XrUI
{
public:
	UIRenderForm();
	virtual ~UIRenderForm();
	virtual void Draw();
	IC Ivector2 GetMousePos() const { return m_mouse_position; }
	IC void SetContextMenuEvent(TOnRenderContextMenu e) { m_OnContextMenu = e; }
	// The scene takes the whole workspace under every panel, it is never docked and has no header
	IC void SetFillWorkspace(bool fill) { m_FillWorkspace = fill; }

private:
	Ivector2 m_mouse_position;
	ref_texture m_rt;
	TOnRenderContextMenu m_OnContextMenu;
	bool m_mouse_down;
	bool m_mouse_move;
	bool m_shiftstate_down;
	bool m_block_menu = false;
	bool m_FillWorkspace = false;
	SViewportHud m_Hud;
};