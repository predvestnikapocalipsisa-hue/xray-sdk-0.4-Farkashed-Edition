#pragma once

class XREPROPS_API UIPropertiesItem : public UITreeItem
{
public:
	UIPropertiesItem(shared_str Name, UIPropertiesForm* PropertiesFrom);
	virtual ~UIPropertiesItem() = default;
	PropItem* PItem;
	UIPropertiesForm* PropertiesFrom;
	void Draw();
	void DrawRoot();
	bool PassFilter() const;
	void DrawItem(float width = -1.f);
	void DrawProp();

protected:
	virtual UITreeItem* CreateItem(shared_str Name);

private:
	void RemoveMixed();
};
