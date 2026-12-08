//---------------------------------------------------------------------------
#ifndef LevelPreferencesH
#define LevelPreferencesH

#include "../XrECore/Editor/EditorPreferences.h"

class EScene;

class CLevelPreferences : public CCustomPreferences
{
	typedef CCustomPreferences inherited;
	void OnEnabledChange(PropValue *prop);
	void OnReadonlyChange(PropValue *prop);
	u32 m_ToolVisibility = u32(-1);

protected:
	virtual void Load(CInifile *);
	virtual void Save(CInifile *);

public:
	virtual void FillProp(PropItemVec &items);
	void RememberToolVisibility(u32 cls, bool visible);
	void ApplyToolVisibility(EScene* scene) const;
	bool OpenObjectList;
	bool OpenProperties;
	int LayoutVersion = 0; // of the workspace, see UIWorkspace
};
//---------------------------------------------------------------------------
#endif
