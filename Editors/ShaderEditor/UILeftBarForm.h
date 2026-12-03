#pragma once
class UILeftBarForm : public XrUI
{
public:
	UILeftBarForm();
	virtual ~UILeftBarForm();
	virtual void Draw();
	// In the SDK the properties are a panel of their own, in the right drawer
	void DrawProperties();

private:
};
