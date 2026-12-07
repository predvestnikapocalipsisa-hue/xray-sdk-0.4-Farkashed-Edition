#pragma once

class XREPROPS_API UIPropertiesForm : public XrUI
{
	friend class UIPropertiesItem;

public:
	void SetModifiedEvent(TOnModifiedEvent modif = 0) { OnModifiedEvent = modif; }

	UIPropertiesForm();
	~UIPropertiesForm() override;

	void Draw() override;
	void AssignItems(PropItemVec &items);
	PropItem *FindItem(const char *path);
	PropItem *FindItemOfName(shared_str name);
	void ClearProperties();
	void SetReadOnly(bool enable) { m_Flags.set(plReadOnly, enable); }
	bool IsModified() const { return m_bModified; }
	void ResetModified() { m_bModified = false; }
	bool Empty() const { return m_Items.empty(); }

	enum
	{
		plReadOnly = (1 << 0),
	};

	Flags32 m_Flags;

	bool IsReadOnly() const { return m_Flags.is(plReadOnly); }

private:
	PropItemVec m_Items;
	PropItem *m_EditChooseValue;
	PropItem *m_EditTextureValue;
	PropItem *m_EditShortcutValue;

	TOnModifiedEvent OnModifiedEvent;

	PropItem *m_EditTextValue;

	char* m_EditTextValueData;
	char* m_EditTextValueInitial;
	int m_EditTextValueDataSize;
	bool m_bModified;

	void DrawEditText();
	int DrawEditText_Callback(ImGuiInputTextCallbackData *data);

	GameTypeChooser m_EditGameTypeChooser;
	PropItem *m_EditGameTypeValue;

	void DrawEditGameType();
	
	void Modified()
	{ 
		m_bModified = true; 
		
		if (!OnModifiedEvent.empty())
			OnModifiedEvent(); 
	}

	UIPropertiesItem m_Root;

public:
	// Rows whose names do not contain the text are hidden
	void SetFilter(LPCSTR text) { m_Filter = text ? text : ""; }
	bool PassFilter(LPCSTR name) const;
	bool HasItems() const { return !m_Items.empty(); }
	bool HasFilter() const { return !m_Filter.empty(); }

private:
	friend class UIPropertiesItem;
	float m_ValueX = 0.f; // screen x of the column of values, the same for every row

private:
	xr_string m_Filter;
};
