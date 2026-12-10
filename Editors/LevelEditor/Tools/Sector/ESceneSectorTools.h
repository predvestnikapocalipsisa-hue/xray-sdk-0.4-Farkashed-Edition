#pragma once

class CSceneObject;

class ESceneSectorTool : public ESceneCustomOTool
{
    typedef ESceneCustomOTool inherited;
    friend class CSector;

protected:
    enum
    {
        flDrawSolid = (1 << 31),
    };
    Flags32 m_Flags;

    xr_string m_AssignmentStatus;
    CSector* m_pAutoSector = nullptr; 

    virtual void CreateControls();
    virtual void RemoveControls();

public:
    ESceneSectorTool() : ESceneCustomOTool(OBJCLASS_SECTOR) { m_Flags.zero(); }
    // definition
    IC LPCSTR ClassName() { return "sector"; }
    IC LPCSTR ClassDesc() { return "Sector"; }
    IC int RenderPriority() { return 20; }

    virtual void OnObjectRemove(CCustomObject* O, bool bDeleting);
    virtual void OnObjectAppend(CCustomObject* O);

    IC CSector* GetCurrentSector() { return m_pAutoSector; }
    void SetAutoSector(CSector* sector);
    void SelectedGeometry(ObjectList& objects) const;
    bool ReassignMesh(CSector* target, CSceneObject* object, CEditableMesh* mesh, bool onlyUnassigned = false);
    unsigned AssignSelected(CSector* target, bool onlyUnassigned = false);
    unsigned AssignObjects(CSector* target, const ObjectList& objects, bool onlyUnassigned, bool saveUndo = true);
    CSector* CreateSector(LPCSTR name, bool fromSelection);
    void SelectSectorObjects(CSector* sector);
    unsigned RemoveEmptySectors();
    LPCSTR AssignmentStatus() const { return m_AssignmentStatus.c_str(); }

    void _OnObjectRemove(CSceneObject *O);
    virtual void OnBeforeObjectChange(CCustomObject *O);

    virtual void FillProp(LPCSTR pref, PropItemVec &items);

    virtual void Clear(bool bSpecific = false)
    {
        inherited::Clear(bSpecific);
        m_Flags.zero();
        m_pAutoSector = nullptr;
        m_AssignmentStatus.clear();
    }
    // IO
    virtual bool IsNeedSave() { return true; }
    virtual bool LoadStream(IReader &);
    virtual bool LoadLTX(CInifile &);
    virtual void SaveStream(IWriter &);
    virtual void SaveLTX(CInifile &, int id);
    virtual bool LoadSelection(IReader &);
    virtual void SaveSelection(IWriter &);

    virtual CCustomObject *CreateObject(LPVOID data, LPCSTR name);
};
