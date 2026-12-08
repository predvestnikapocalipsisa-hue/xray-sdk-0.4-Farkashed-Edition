#include "stdafx.h"
#include "../UI/UIGizmo.h"

void CLevelPreferences::Load(CInifile *I)
{
    inherited::Load(I);
    Gizmo.Load(I);
    {
        OpenObjectList = R_BOOL_SAFE("windows", "object_list", false);
    }
    {
        OpenProperties = R_BOOL_SAFE("windows", "properties", true);
        LayoutVersion = R_U32_SAFE("windows", "layout", 0);
    }
    SceneToolsMapPairIt _I = Scene->FirstTool();
    SceneToolsMapPairIt _E = Scene->LastTool();

    for (; _I != _E; _I++)
        if (_I->second && (_I->first != OBJCLASS_DUMMY))
            _I->second->m_EditFlags.flags = R_U32_SAFE("targets", _I->second->ClassName(), _I->second->m_EditFlags.flags);
    // Migrate existing per-tool settings, then prefer the last visibility choices.
    m_ToolVisibility = u32(-1);
    for (auto it = Scene->FirstTool(); it != Scene->LastTool(); ++it)
        if (it->second && it->first != OBJCLASS_DUMMY)
            RememberToolVisibility(it->first, it->second->IsVisible() != FALSE);
    m_ToolVisibility = R_U32_SAFE("targets", "visibility", m_ToolVisibility);
    ApplyToolVisibility(Scene);
}

void CLevelPreferences::Save(CInifile *I)
{
    inherited::Save(I);
    I->w_bool("windows", "object_list", OpenObjectList);
    I->w_bool("windows", "properties", OpenProperties);
    I->w_u32("windows", "layout", LayoutVersion);
    Gizmo.Save(I);
    I->w_u32("targets", "visibility", m_ToolVisibility);
    SceneToolsMapPairIt _I = Scene->FirstTool();
    SceneToolsMapPairIt _E = Scene->LastTool();
    for (; _I != _E; _I++)
        if (_I->second && (_I->first != OBJCLASS_DUMMY))
            I->w_u32("targets", _I->second->ClassName(), _I->second->m_EditFlags.get());
}

void CLevelPreferences::RememberToolVisibility(u32 cls, bool visible)
{
    if (cls >= OBJCLASS_COUNT) return;
    const u32 bit = 1u << cls;
    if (visible) m_ToolVisibility |= bit;
    else m_ToolVisibility &= ~bit;
}

void CLevelPreferences::ApplyToolVisibility(EScene* scene) const
{
    if (!scene) return;
    for (auto it = scene->FirstTool(); it != scene->LastTool(); ++it)
        if (it->second && it->first < OBJCLASS_COUNT)
        {
            const bool visible = (m_ToolVisibility & (1u << it->first)) != 0;
            it->second->m_EditFlags.set(ESceneToolBase::flVisible, visible);
            it->second->m_Appear = visible ? 1.f : 0.f;
        }
}

void CLevelPreferences::OnEnabledChange(PropValue *prop)
{
    ESceneToolBase *M = Scene->GetTool(prop->tag);
    VERIFY(M);
    ExecCommand(COMMAND_ENABLE_TARGET, prop->tag, M->IsEnabled());
}

void CLevelPreferences::OnReadonlyChange(PropValue *prop)
{
    ESceneToolBase *M = Scene->GetTool(prop->tag);
    VERIFY(M);
    ExecCommand(COMMAND_READONLY_TARGET, prop->tag, M->IsForceReadonly());
}

void CLevelPreferences::FillProp(PropItemVec &items)
{
    inherited::FillProp(items);
    SceneToolsMapPairIt _I = Scene->FirstTool();
    SceneToolsMapPairIt _E = Scene->LastTool();
    for (; _I != _E; _I++)
        if (_I->second && (_I->first != OBJCLASS_DUMMY))
        {
            if (_I->second->AllowEnabling())
            {
                PropValue *V = PHelper().CreateFlag32(items, PrepareKey("Scene\\Targets\\Enable", _I->second->ClassDesc()), &_I->second->m_EditFlags, ESceneToolBase::flEnable);
                V->tag = _I->second->FClassID;
                V->OnChangeEvent.bind(this, &CLevelPreferences::OnEnabledChange);
            }
            PropValue *V = PHelper().CreateFlag32(items, PrepareKey("Scene\\Targets\\Read Only", _I->second->ClassDesc()), &_I->second->m_EditFlags, ESceneToolBase::flForceReadonly);
            V->tag = _I->second->FClassID;
            V->OnChangeEvent.bind(this, &CLevelPreferences::OnReadonlyChange);
        }
}
