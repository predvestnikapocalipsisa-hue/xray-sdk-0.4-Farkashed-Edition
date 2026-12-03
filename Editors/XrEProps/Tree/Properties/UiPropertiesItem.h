#pragma once

class XREPROPS_API UIPropertiesItem : public UITreeItem
{
public:
	UIPropertiesItem(shared_str Name, UIPropertiesForm* PropertiesFrom);
	virtual ~UIPropertiesItem() = default;
	PropItem* PItem;
	UIPropertiesForm* PropertiesFrom;
	void Draw(int depth = 0);
	void DrawRoot();
	bool PassFilter() const;
	void DrawItem(float width = -1.f);
	void DrawProp();

protected:
	virtual UITreeItem* CreateItem(shared_str Name);

private:
	void RemoveMixed();
	// The name on the left, the value in the column of values
	void DrawRow(UIPropertiesItem* transformButtons);
	void DrawValue(UIPropertiesItem* transformButtons);
	// A paired "<name> Copy/Paste" button which is drawn next to a transform vector
	UIPropertiesItem* FindTransformButtons() const;
	bool IsPairedButton() const;
};
