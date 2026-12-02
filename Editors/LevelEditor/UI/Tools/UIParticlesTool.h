#pragma once
class UIParticlesTool : public UIToolCustom
{
public:
	UIParticlesTool();
	virtual ~UIParticlesTool();
	virtual void Draw();
	IC const char *Current() const { return m_Current; }
	void SelectRef(const char *name)
	{
		m_ParticlesList->SelectItem(name);
		ExecCommand(COMMAND_RENDER_FOCUS);
	}

private:
	void SelByRef(bool flag);
	void OnItemFocused(ListItem *item);
	UIItemListForm *m_ParticlesList;
	const char *m_Current;
};