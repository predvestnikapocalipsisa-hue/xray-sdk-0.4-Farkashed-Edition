#pragma once
class UILeftBarForm : public XrUI
{
public:
	enum RenderMode
	{
		Render_Editor,
		Render_Engine
	};
	UILeftBarForm();
	virtual ~UILeftBarForm();
	virtual void Draw();
	// In the SDK the properties are a panel of their own, in the right drawer
	void DrawProperties();
	IC RenderMode GetRenderMode() { return m_RenderMode; }
	void SetRenderMode(bool bEngineNode);
	IC int GetPickMode() const { return m_PickMode; }

private:
	int m_PickMode;
	RenderMode m_RenderMode;
};
