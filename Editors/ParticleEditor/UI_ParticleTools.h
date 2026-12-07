//---------------------------------------------------------------------------
#ifndef UI_ParticleToolsH
#define UI_ParticleToolsH

//. ?#include "ParticleSystem.h"
#include "..\..\XrRender\Private\ParticleEffect.h"
#include "..\..\XrRender\Private\ParticleGroup.h"

// refs
class CEditableObject;
class CObjectAnimator;

enum EEditMode
{
    emNone,
    emEffect,
    emGroup
};

class CParticleTool : public CToolCustom
{
    typedef CToolCustom inherited;
    void FillChooseParticleType(ChooseItemVec &items, void *param);
    bool m_CreatingParticle;
    xr_string m_CreatingParticlePath;
    CEditableObject *m_EditObject;
    bool m_bModified;

    shared_str m_MotionName;
    shared_str m_ObjectName;
    // PE variables
    PS::CPEDef *m_LibPED;
    PS::CParticleEffect *m_EditPE;

    // PG variables
    PS::CPGDef *m_LibPGD;
    PS::CParticleGroup *m_EditPG;

    Fmatrix m_Transform;
    Fvector m_Vel;

    void OnItemModified(void);

    void OnParticleItemFocused(ListItem *items);
    void OnParticleCloneItem(LPCSTR parent_path, LPCSTR new_full_name);
    void OnParticleCreateItem(LPCSTR path);
    void OnParticleItemRename(LPCSTR old_name, LPCSTR new_name, EItemType type);
    void OnParticleItemRemove(LPCSTR name, EItemType type);

    void RealUpdateProperties();
    void SelectListItem(LPCSTR pref, LPCSTR name, bool bVal, bool bLeaveSel, bool bExpand);

    void RealApplyParent();
    void ApplyParent(bool bForce = false)
    {
        m_Flags.set(flApplyParent, TRUE);
        if (bForce)
            RealApplyParent();
    }
    void RealCompileEffect();
    void CompileEffect(bool bForced = false)
    {
        m_Flags.set(flCompileEffect, TRUE);
        if (bForced)
            RealCompileEffect();
    }
    u32 remove_action_num;
    void RealRemoveAction();

    void OnControlClick(ButtonValue *sender, bool &bDataModified, bool &bSafe);
    void OnPreviewTransformChanged(PropValue*) { ApplyParent(true); }

public:
    void RemoveAction(u32 idx, bool bForced = false)
    {
        remove_action_num = idx;
        m_Flags.set(flRemoveAction, TRUE);
        if (bForced)
            RealRemoveAction();
    }

public:
    EEditMode m_EditMode;
    UIPropertiesForm *m_ObjectProps;
    UIPropertiesForm *m_ItemProps;
    UIItemListForm *m_PList;
    UIItemListForm *m_RList;

public:
    // flags
    enum
    {
        flRefreshProps = (1 << 0),
        flApplyParent = (1 << 1),
        flCompileEffect = (1 << 2),
        flRemoveAction = (1 << 3),
        flAnimatedParent = (1 << 4),
        flAnimatedPath = (1 << 5),
        flSelectEffect = (1 << 6),
        flSetXFORM = (1 << 7),
    };
    Flags32 m_Flags;

protected:
    xr_string sel_eff_name;

    void OnChangeMotion(PropValue *sender);
    void OnChangeObject(PropValue *sender);
    CObjectAnimator *m_ParentAnimator;

    void PrepareLighting();

public:
    CParticleTool();
    virtual ~CParticleTool();

    virtual void Render();
    virtual bool SupportsViewportEffects() { return m_bReady && EDevice.dwFillMode == D3DFILL_SOLID; }
    virtual void RenderShadowCasters();
    virtual bool ShadowFocus(Fvector &center, float &radius, float &floor);
    // The gizmo of the SDK moves the emitter
    virtual IGizmoTarget *GizmoTarget();
    const Fmatrix &EmitterTransform() const { return m_Transform; }
    void SetEmitterTransform(const Fmatrix &m)
    {
        m_Transform = m;
        ApplyParent(true);
        UI->RedrawScene();
    }
    void DrawEmitterMarker();
    virtual void RenderEnvironment();
    virtual void OnFrame();

    virtual bool OnCreate();
    virtual void OnDestroy();

    virtual bool IfModified();
    virtual bool IsModified() { return m_bModified; }
    virtual void Modified();

    virtual LPCSTR GetInfo();

    virtual void ZoomObject(BOOL bSelOnly);

    virtual bool Load(LPCSTR name);
    virtual bool Save(LPCSTR name, bool bInternal = false)
    {
        R_ASSERT(0);
        return true;
    };
    bool Save(bool bAsXR);
    bool SaveXR(LPCSTR path);
    virtual void Reload();

    virtual void OnDeviceCreate();
    virtual void OnDeviceDestroy();

    virtual void Clear() { inherited::Clear(); }

    virtual void OnShowHint(AStringVec &SS);

    virtual bool MouseStart(TShiftState Shift);
    virtual bool MouseEnd(TShiftState Shift);
    virtual void MouseMove(TShiftState Shift);

    virtual bool Pick(TShiftState Shift) { return false; }
    virtual bool RayPick(const Fvector &start, const Fvector &dir, float &dist, Fvector *pt, Fvector *n);

    virtual void ShowProperties(LPCSTR) { ; }
    virtual void UpdateProperties(BOOL bForced = FALSE)
    {
        m_Flags.set(flRefreshProps, TRUE);
        if (bForced)
            RealUpdateProperties();
    }
    virtual void RefreshProperties() { ; }

    bool m_AutoPlay = true;
    bool HasCurrent() const { return m_LibPED || m_LibPGD; }
    bool IsPlaying() const;
    u32 ParticlesCount() const;
    void RefreshPreview() { CompileEffect(); }
    void PlayCurrent(int idx = -1);
    void StopCurrent(bool bFinishPlaying);
    void SelectEffect(LPCSTR name);

    void Rename(LPCSTR src_name, LPCSTR part_name, int part_idx);
    void Rename(LPCSTR src_name, LPCSTR dest_name);

    // PS routine
    void CloneCurrent();
    void ResetCurrent();
    void RemoveCurrent();
    void Remove(LPCSTR name);

    // PG routine
    xr_string DiscordDocument() override;
    PS::CPEDef *FindPE(LPCSTR name);
    PS::CPEDef *AppendPE(PS::CPEDef *src, const char *path);
    void SetCurrentPE(PS::CPEDef *P);
    void CommandJumpToItem();

    // PG routine
    PS::CPGDef *FindPG(LPCSTR name);
    PS::CPGDef *AppendPG(PS::CPGDef *src, const char *path);
    void SetCurrentPG(PS::CPGDef *P);
    void DrawReferenceList();

    void SelectPreviewObject(int p);
    void ResetPreviewObject();
    void FillObjectPrefs();

    bool Validate(bool bMsg);


    CCommandVar Compact(CCommandVar p1, CCommandVar p2);
    CCommandVar CreateGroupFromSelected(CCommandVar p1, CCommandVar p2);
    // commands
    CCommandVar CommandSelectPreviewObj(CCommandVar p1, CCommandVar p2);
    CCommandVar CommandEditPreviewProps(CCommandVar p1, CCommandVar p2);
    CCommandVar CommandSave(CCommandVar p1, CCommandVar p2);
    CCommandVar CommandSaveXR(CCommandVar p1, CCommandVar p2);
    CCommandVar CommandLoadXR(CCommandVar p1, CCommandVar p2);
    CCommandVar CommandSaveBackup(CCommandVar p1, CCommandVar p2);
    CCommandVar CommandReload(CCommandVar p1, CCommandVar p2);
    CCommandVar CommandValidate(CCommandVar p1, CCommandVar p2);
    CCommandVar CommandClear(CCommandVar p1, CCommandVar p2);
    CCommandVar CommandPlayCurrent(CCommandVar p1, CCommandVar p2);
    CCommandVar CommandStopCurrent(CCommandVar p1, CCommandVar p2);
    void OnDrawUI();
};
#define SYSTEM_PREFIX "Systems"
#define EFFECT_PREFIX "Effects"
#define GROUP_PREFIX "Groups"
extern CParticleTool *PTools;
//---------------------------------------------------------------------------
#endif
