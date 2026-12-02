#include "stdafx.h"
#include "../XrEUI/ModernUI.h"
#include "../XrEUI/imgui_internal.h"
#include "UIContentBrowser.h"
#include "Entry/Glow/Glow.h"
#include "UI/Tools/UIParticlesTool.h"

static const float kBaseTile = 72.f;
static const float kBasePad = 5.f;
static const float kBaseLabel = 26.f;

// ‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä
UIContentBrowser::UIContentBrowser()
    : m_RealTexture(nullptr)
    , m_RemoveTexture(nullptr)
    , m_bVisible(true)
    , m_bShowPreview(true)
    , m_TileScale(1.f)
    , m_Mode(CBM_OBJECTS)
    , m_ObjectToolRef(nullptr)
    , m_SpawnToolRef(nullptr)
    , m_View(CBV_ALL)
    , m_ViewDirty(false)
    , m_CacheNeedsAssign(false)
    , m_GridDirty(true)
    , m_HoverTime(0.f)
    , m_SideTime(0.f)
{
    m_SearchBuf[0] = 0;
    m_ObjectList = xr_new<UIItemListForm>();
    m_Props = xr_new<UIPropertiesForm>();

    // –°–Ω–∞—á–∞–ª–∞ —á–∏—Ç–∞–µ–º —Å–æ—Ö—Ä–∞–Ω–µ–Ω–Ω–æ–µ —Å–æ—Å—Ç–æ—è–Ω–∏–µ –∏–∑ —Ñ–∞–π–ª–∞!
    LoadUserState();

    m_ObjectList->SetOnItemFocusedEvent(
        TOnILItemFocused(this, &UIContentBrowser::OnItemFocused));
    Refresh();
}

UIContentBrowser::~UIContentBrowser()
{
    SaveUserState();
    if (m_RemoveTexture) m_RemoveTexture->Release();
    if (m_RealTexture)   m_RealTexture->Release();
    m_FolderHelper.ReleaseThumbnails();

    // –°–æ—Ö—Ä–∞–Ω—è–µ–º –∞–∫—Ç—É–∞–ª—å–Ω–æ–µ —Å–æ—Å—Ç–æ—è–Ω–∏–µ –ø—Ä–∏ –∑–∞–∫—Ä—ã—Ç–∏–∏/—É–¥–∞–ª–µ–Ω–∏–∏ –æ–∫–Ω–∞
    SaveUserState();

    xr_delete(m_Props);
    xr_delete(m_ObjectList);
}

// ‚"Ä‚"Ä mode switch ‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä
void UIContentBrowser::SetMode(EContentBrowserMode mode)
{
    if (m_Mode == mode) return;
    m_Mode = mode;
    Refresh();
}

void UIContentBrowser::RefreshObjects()
{
    // Reload cached editable objects from their original files, then rebuild
    // scene-instance surfaces and refresh every object list that is visible.
    Lib.ReloadObjects();

    ESceneObjectTool* objectTool = dynamic_cast<ESceneObjectTool*>(Scene->GetTool(OBJCLASS_SCENEOBJECT));
    if (objectTool)
        objectTool->ReloadReferences();

    Scene->OnObjectsUpdate();
    LTools->OnObjectsUpdate();

    if (objectTool && objectTool->pForm)
    {
        UIObjectTool* objectForm = dynamic_cast<UIObjectTool*>(objectTool->pForm);
        if (objectForm)
            objectForm->RefreshList();
    }

    m_FolderHelper.ReleaseThumbnails();
    Refresh();
}
static xr_string UTF8ToLower(const char* str)
{
    if (!str || !str[0]) return "";

    // –ò—Å–ø–æ–ª—å–∑—É–µ–º –∫–æ–Ω–≤–µ—Ä—Ç–∞—Ü–∏—é —á–µ—Ä–µ–∑ CP1251 –¥–ª—è –±–µ–∑–æ–ø–∞—Å–Ω–æ–≥–æ tolower —Å –ø–æ–¥–¥–µ—Ä–∂–∫–æ–π –∫–∏—Ä–∏–ª–ª–∏—Ü—ã
    xr_string cp1251 = XrUIManager::ConvertUTF8ToCP1251(str);
    if (!cp1251.empty())
        CharLowerBuffA(&cp1251[0], (DWORD)cp1251.size());
    return XrUIManager::ConvertCP1251ToUTF8(cp1251.c_str());
}

// ‚"Ä‚"Ä Refresh ‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä
void UIContentBrowser::Refresh()
{
    if (m_RealTexture) m_RemoveTexture = m_RealTexture;
    m_RealTexture = nullptr;
    m_Props->ClearProperties();
    m_CurrentItem = "";
    m_SearchBuf[0] = 0;
    m_FolderHelper.m_CurrentPath = "";
    m_FolderHelper.ReleaseThumbnails();
    ReleaseObjects();
    m_Icons.Clear();

    m_CachedItems.clear();
    m_IconKeys.clear();
    m_CacheNeedsAssign = true;

    if (m_Mode == CBM_OBJECTS)
    {
        // scene objects (.object files)
        FS_FileSet lst;
        FS.file_list(lst, "$objects$", FS_ListFiles, "*.object");
        for (auto& it : lst)
        {
            xr_string name = it.name;
            size_t dot = name.rfind('.');
            if (dot != xr_string::npos) name.resize(dot);
            AddCachedItem(name.c_str(), ListItem::flDrawThumbnail, 0);
        }
    }
    else if (m_Mode == CBM_SPAWN)
    {
        AddCachedItem(RPOINT_CHOOSE_NAME, 0, RPOINT_CHOOSE_NAME);
        AddCachedItem(ENVMOD_CHOOSE_NAME, 0, ENVMOD_CHOOSE_NAME);
        CInifile::Root& data = ((CInifile*)pSettings)->sections();
        for (CInifile::RootIt it = data.begin(); it != data.end(); it++)
        {
            LPCSTR val;
            if ((*it)->line_exist("$spawn", &val))
            {
                shared_str caption = pSettings->r_string_wb((*it)->Name, "$spawn");
                if (caption.size())
                {
                    AddCachedItem(caption.c_str(), ListItem::flDrawThumbnail, (LPVOID)*(*it)->Name);
                    // The model of the element, when it has one
                    if ((*it)->line_exist("visual", &val) && val && val[0])
                    {
                        xr_string visual = val;
                        if (visual.size() > 4 && !_stricmp(visual.c_str() + visual.size() - 4, ".ogf"))
                            visual.resize(visual.size() - 4);
                        m_IconKeys[caption.c_str()] = "ogf:" + visual;
                    }
                }
            }
        }
    }
    else if (m_Mode == CBM_GROUP)
    {
        FS_FileSet lst;
        FS.file_list(lst, _groups_, FS_ListFiles, "*.group");
        for (auto& it : lst)
        {
            xr_string name = it.name;
            size_t dot = name.rfind('.');
            if (dot != xr_string::npos) name.resize(dot);
            AddCachedItem(name.c_str(), ListItem::flDrawThumbnail, 0);
            m_IconKeys[name] = "grp:" + name;
        }
    }
    else if (m_Mode == CBM_PARTICLES)
    {
        // Effects and groups of effects of the particle library
        for (PS::PEDIt E = ::Render->PSLibrary.FirstPED(); E != ::Render->PSLibrary.LastPED(); E++)
        {
            AddCachedItem(*(*E)->m_Name, ListItem::flDrawThumbnail, 0);
            m_IconKeys[*(*E)->m_Name] = xr_string("ps:") + *(*E)->m_Name;
        }
        for (PS::PGDIt G = ::Render->PSLibrary.FirstPGD(); G != ::Render->PSLibrary.LastPGD(); G++)
        {
            AddCachedItem(*(*G)->m_Name, ListItem::flDrawThumbnail, 0);
            m_IconKeys[*(*G)->m_Name] = xr_string("ps:") + *(*G)->m_Name;
        }
    }
    else
    {
        // Textures of glows: the "glow" folder of the game textures, all textures when there is none
        FS_FileSet lst;
        FS.file_list(lst, _game_textures_, FS_ListFiles | FS_ClampExt, "*.dds");
        bool any = false;
        for (auto& it : lst)
            if (!_strnicmp(it.name.c_str(), "glow", 4))
            {
                AddCachedItem(it.name.c_str(), ListItem::flDrawThumbnail, 0);
                any = true;
            }
        if (!any)
            for (auto& it : lst)
                AddCachedItem(it.name.c_str(), ListItem::flDrawThumbnail, 0);
    }

    ApplyView();
}

// ‚"Ä‚"Ä OnItemFocused ‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä
void UIContentBrowser::AddCachedItem(const char* key, int flags, LPVOID data)
{
    if (!key) return;
    CachedItem entry; entry.key = key; entry.flags = flags; entry.data = data;
    m_CachedItems.push_back(entry);
}

void UIContentBrowser::ApplyView()
{
    m_GridDirty = true;
    if (m_CacheNeedsAssign)
    {
        m_GridItems.clear();
        ListItemsVec items;
        for (const CachedItem& entry : m_CachedItems)
            LHelper().CreateItem(items, entry.key.c_str(), 0, entry.flags, entry.data);
        m_ObjectList->AssignItems(items);
        m_FolderHelper.RebuildFolders(items);
        m_CacheNeedsAssign = false;
    }

    const ListItemsVec& allItems = m_ObjectList->GetItems();
    for (ListItem* item : allItems)
    {
        bool visible = m_View == CBV_ALL;
        if (m_View != CBV_ALL)
        {
            const xr_vector<xr_string>& source = m_View == CBV_RECENT ? m_RecentItems : m_FavoriteItems;
            visible = std::find(source.begin(), source.end(), xr_string(item->Key())) != source.end();
        }
        item->Visible(visible);
    }
    m_ViewDirty = false;
}
void UIContentBrowser::OnItemFocused(ListItem* item)
{
    if (m_RealTexture) m_RemoveTexture = m_RealTexture;
    m_RealTexture = nullptr;
    m_Props->ClearProperties();
    m_CurrentItem = "";

    if (!item) return;
    m_CurrentItem = item->Key();
    RememberItem(*m_CurrentItem);

    if (m_Mode == CBM_OBJECTS)
    {
        // –ó–∞–≥—Ä—É–∑–∏—Ç—å –ø—Ä–µ–≤—å—é—à–∫—É
        m_SideTime = 0.f;
        m_SideOrbit = SOrbit();
        if (m_SideObject.Set(*m_CurrentItem))
        {
            CEditableObject* object = m_SideObject.Get();
            Fvector size;
            object->GetBox().getsize(size);
            string256 buffer;
            PropItemVec info;
            xr_sprintf(buffer, "%.2f x %.2f x %.2f", size.x, size.y, size.z);
            PHelper().CreateCaption(info, "Size", buffer);
            PHelper().CreateCaption(info, "Face Count", xr_string(object->GetFaceCount()).c_str());
            PHelper().CreateCaption(info, "Vertex Count", xr_string(object->GetVertexCount()).c_str());
            PHelper().CreateCaption(info, "Materials", xr_string(object->SurfaceCount()).c_str());
            m_Props->AssignItems(info);
        }
        ExecCommand(COMMAND_CHANGE_TARGET, OBJCLASS_SCENEOBJECT);
        ExecCommand(COMMAND_CHANGE_ACTION, etaAdd);

        ESceneToolBase* base = Scene->GetTool(OBJCLASS_SCENEOBJECT);
        if (base && base->pForm)
        {
            UIObjectTool* t = dynamic_cast<UIObjectTool*>(base->pForm);
            if (t) t->SelectRef(*m_CurrentItem);
        }
    }
    else if (m_Mode == CBM_SPAWN)
    {
        m_SideTime = 0.f;
        m_SideOrbit = SOrbit();
        const xr_string icon = IconKey(*m_CurrentItem);
        if (icon.size() > 4)
            m_SideVisual.Set(CPreviewVisual::vkModel, icon.c_str() + 4);
        else
            m_SideVisual.Clear();
        ExecCommand(COMMAND_CHANGE_TARGET, OBJCLASS_SPAWNPOINT);
        ExecCommand(COMMAND_CHANGE_ACTION, etaAdd);

        ESceneToolBase* base = Scene->GetTool(OBJCLASS_SPAWNPOINT);
        if (base && base->pForm)
        {
            UISpawnTool* t = dynamic_cast<UISpawnTool*>(base->pForm);
            if (t) t->SelectRef(*m_CurrentItem);
        }
    }
    else if (m_Mode == CBM_PARTICLES)
    {
        m_SideTime = 0.f;
        m_SideOrbit = SOrbit();
        m_SideVisual.Set(CPreviewVisual::vkParticles, *m_CurrentItem);
        ExecCommand(COMMAND_CHANGE_TARGET, OBJCLASS_PS);
        ExecCommand(COMMAND_CHANGE_ACTION, etaAdd);
        ESceneToolBase* base = Scene->GetTool(OBJCLASS_PS);
        if (base && base->pForm)
            if (UIParticlesTool* t = dynamic_cast<UIParticlesTool*>(base->pForm))
                t->SelectRef(*m_CurrentItem);
    }
    else if (m_Mode == CBM_GLOW)
    {
        // The texture goes to the selected glows and to the glows added next
        CGlow::DefaultTexture = m_CurrentItem;
        ObjectList glows;
        if (Scene->GetQueryObjects(glows, OBJCLASS_GLOW, 1, 1, 0))
        {
            for (CCustomObject* object : glows)
                if (CGlow* glow = dynamic_cast<CGlow*>(object))
                {
                    glow->m_TexName = m_CurrentItem;
                    glow->OnDeviceDestroy();
                    glow->OnDeviceCreate();
                }
            Scene->UndoSave();
            ExecCommand(COMMAND_UPDATE_PROPERTIES);
        }
        else
        {
            ExecCommand(COMMAND_CHANGE_TARGET, OBJCLASS_GLOW);
            ExecCommand(COMMAND_CHANGE_ACTION, etaAdd);
        }
        EImageThumbnail* thm = ImageLib.CreateThumbnail(*m_CurrentItem, ECustomThumbnail::ETTexture, true);
        if (thm)
        {
            thm->Update((ImTextureID&)m_RealTexture);
            PropItemVec info;
            thm->FillInfo(info);
            m_Props->AssignItems(info);
            xr_delete(thm);
        }
    }
    else
    {
        m_SideTime = 0.f;
        m_SideOrbit = SOrbit();
        m_SideGroup.Set(*m_CurrentItem);
        ESceneGroupTool* tool = dynamic_cast<ESceneGroupTool*>(Scene->GetTool(OBJCLASS_GROUP));
        if (tool && m_CurrentItem.size())
            tool->SetCurrentObject(*m_CurrentItem);

		EGroupThumbnail* thm = xr_new<EGroupThumbnail>(*m_CurrentItem, true);
		if (thm && thm->Valid())
		{
			thm->Update((ImTextureID&)m_RealTexture);
			PropItemVec info;
			thm->FillInfo(info);
			m_Props->AssignItems(info);
		}
		xr_delete(thm);
    }
}

// ‚"Ä‚"Ä breadcrumb ‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä
void UIContentBrowser::DrawBreadcrumb()
{
    if (ImGui::SmallButton("root"))
        m_FolderHelper.m_CurrentPath = "";
    ImGui::SameLine(0, 2);

    const char* cur = *m_FolderHelper.m_CurrentPath;
    if (!cur || !cur[0]) return;

    xr_string path(cur);
    xr_vector<xr_string> parts;
    size_t start = 0, pos;
    while ((pos = path.find('\\', start)) != xr_string::npos)
    {
        parts.push_back(path.substr(start, pos - start));
        start = pos + 1;
    }
    parts.push_back(path.substr(start));

    for (size_t i = 0; i < parts.size(); i++)
    {
        ImGui::TextDisabled("/"); ImGui::SameLine(0, 2);
        xr_string subPath;
        for (size_t j = 0; j <= i; j++)
        {
            if (j > 0) subPath += "\\"; subPath += parts[j];
        }

        const xr_string utf8Part = XrUIManager::ConvertCP1251ToUTF8(parts[i].c_str());
        if (i == parts.size() - 1)
            ImGui::TextUnformatted(utf8Part.c_str());
        else
            if (ImGui::SmallButton(utf8Part.c_str()))
                m_FolderHelper.m_CurrentPath = subPath.c_str();
        ImGui::SameLine(0, 2);
    }
    ImGui::NewLine();
}

// ‚"Ä‚"Ä tile grid ‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä
static void DrawStar(ImDrawList* list, const ImVec2& center, float radius, ImU32 color, bool filled)
{
    ImVec2 points[10];
    for (int i = 0; i < 10; ++i)
    {
        const float a = PI * 0.2f * float(i) - PI_DIV_2, r = i & 1 ? radius * 0.45f : radius;
        points[i] = ImVec2(center.x + _cos(a) * r, center.y + _sin(a) * r);
    }
    if (filled)
    {
        const ImDrawListFlags flags = list->Flags;
        list->Flags &= ~ImDrawListFlags_AntiAliasedFill;
        for (int i = 0; i < 10; ++i)
            list->AddTriangleFilled(center, points[i], points[(i + 1) % 10], color);
        list->Flags = flags;
    }
    list->AddPolyline(points, 10, color, ImDrawFlags_Closed, 1.3f);
}

static void DrawMagnifier(ImDrawList* list, const ImVec2& center, float radius, ImU32 color)
{
    const ImVec2 lens(center.x - radius * 0.2f, center.y - radius * 0.2f);
    const float r = radius * 0.62f;
    list->AddCircle(lens, r, color, 20, 1.5f);
    list->AddLine(ImVec2(lens.x + r * 0.75f, lens.y + r * 0.75f), ImVec2(center.x + radius * 0.85f, center.y + radius * 0.85f), color, 2.f);
    list->AddLine(ImVec2(lens.x - r * 0.45f, lens.y), ImVec2(lens.x + r * 0.45f, lens.y), color, 1.2f);
    list->AddLine(ImVec2(lens.x, lens.y - r * 0.45f), ImVec2(lens.x, lens.y + r * 0.45f), color, 1.2f);
}

static void DrawSpinner(ImDrawList* list, const ImVec2& center, float radius, ImU32 color)
{
    const float a = float(ImGui::GetTime()) * 5.f;
    list->PathArcTo(center, radius, a, a + 4.2f, 24);
    list->PathStroke(color, 0, 2.f);
}

void UIContentBrowser::ReleaseObjects()
{
    m_HoverObject.Clear();
    m_HoverKey.clear();
    m_HoverTime = 0.f;
    m_SideObject.Clear();
    m_SideVisual.Clear();
    m_SideGroup.Clear();
}

xr_string UIContentBrowser::IconKey(const char* key) const
{
    if (!key)
        return xr_string();
    if (m_Mode == CBM_OBJECTS)
        return key;
    xr_map<xr_string, xr_string>::const_iterator it = m_IconKeys.find(key);
    return it == m_IconKeys.end() ? xr_string() : it->second;
}

bool UIContentBrowser::HasSidePreview() const
{
    switch (m_Mode)
    {
    case CBM_OBJECTS: return !!m_SideObject.Get();
    case CBM_GROUP: return m_SideGroup.Count() > 0;
    case CBM_SPAWN:
    case CBM_PARTICLES: return !!m_SideVisual.Get();
    default: return false;
    }
}

void UIContentBrowser::UpdateGridItems(const char* filter)
{
    const char* folder = filter ? filter : "";
    if (!m_GridDirty && m_GridFilter == folder && m_GridSearch == m_SearchBuf)
        return;
    m_GridDirty = false;
    m_GridFilter = folder;
    m_GridSearch = m_SearchBuf;
    m_GridItems.clear();

    const size_t plen = strlen(folder);
    // m_SearchBuf is UTF-8, item names are CP1251
    const xr_string query = UTF8ToLower(m_SearchBuf);
    for (ListItem* item : m_ObjectList->GetItems())
    {
        if (!item->Visible()) continue;

        const char* key = item->Key();
        const char* name = key ? key : "";
        if (plen)
        {
            if (strncmp(name, folder, plen) != 0)          continue;
            if (name[plen] != '\\')                        continue;
            if (strchr(name + plen + 1, '\\') != nullptr) continue;
        }
        if (!query.empty())
        {
            const char* lbl = strrchr(name, '\\');
            lbl = lbl ? lbl + 1 : name;
            const xr_string nameUtf8 = XrUIManager::ConvertCP1251ToUTF8(lbl);
            if (UTF8ToLower(nameUtf8.c_str()).find(query) == xr_string::npos)
                continue;
        }
        m_GridItems.push_back(item);
    }
}

// The icon of an item without a picture: its class, for spawn elements the kind told by their folder
const char* UIContentBrowser::PlaceholderIcon(const char* name) const
{
    switch (m_Mode)
    {
    case CBM_GROUP: return "cls_group";
    case CBM_PARTICLES: return "cls_ps";
    case CBM_GLOW: return "cls_glow";
    case CBM_OBJECTS: return "cls_object";
    default: break;
    }
    struct Kind { const char* folder; const char* icon; };
    static const Kind kinds[] = {
        {"zone", "cls_shape"}, {"anomal", "cls_shape"}, {"weapon", "Target"}, {"ammo", "Target"}, {"grenade", "Target"},
        {"artefact", "Star"}, {"af_", "Star"}, {"monster", "cls_spawn"}, {"stalker", "cls_spawn"}, {"outfit", "cls_spawn"},
        {"sound", "Sound"}, {"respawn", "Refresh"}, {"script", "Script"}, {"physic", "Bounds"}, {"vehicle", "Action"},
        {"network", "Link"}, {"device", "Settings"}, {"food", "Plus"}, {"medkit", "Plus"}, {"camera", "Camera"},
        {"light", "cls_light"}, {"smart", "cls_way"}, {"level_changer", "Exit"}, {"space", "cls_shape"}, {"restrictor", "cls_shape"}};
    char lower[256];
    xr_strcpy(lower, name ? name : "");
    _strlwr(lower);
    for (const Kind& kind : kinds)
        if (strstr(lower, kind.folder))
            return kind.icon;
    return "cls_spawn";
}

void UIContentBrowser::DrawTileGridCustom()
{
    const float tileSize = kBaseTile * m_TileScale;
    const float tilePad = kBasePad;
    const float labelH = kBaseLabel;
    const float cellW = tileSize + tilePad * 2.f;
    const float cellH = tileSize + labelH + tilePad * 2.f;

    const float avail = ImGui::GetContentRegionAvail().x;
    const int   cols = std::max(1, (int)(avail / cellW));
    const char* filter = m_FolderHelper.CurrentFilter();
    UpdateGridItems(filter);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2, 2));

    const int count = int(m_GridItems.size());
    ImGuiListClipper clipper;
    clipper.Begin((count + cols - 1) / cols, cellH + ImGui::GetStyle().ItemSpacing.y);
    bool rebuilt = false;
    bool anyHovered = false;
    const float dt = ImGui::GetIO().DeltaTime;
    while (!rebuilt && clipper.Step())
    for (int index = clipper.DisplayStart * cols; index < _min(clipper.DisplayEnd * cols, count); ++index)
    {
        ListItem* item = m_GridItems[index];
        const char* key = item->Key();
        const char* name = key ? key : "";

        const ListItemsVec& sel = m_ObjectList->m_SelectedItems;
        bool selected = (!sel.empty() && sel.back() == item) || item->selected;

        ImVec2 cursor = ImGui::GetCursorScreenPos();
        ImGui::PushID(item);
        bool clicked = ImGui::InvisibleButton("##cb_tile", ImVec2(cellW, cellH));
        bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();

        ImVec2 winMin = ImGui::GetWindowPos();
        ImVec2 winMax = ImVec2(winMin.x + ImGui::GetWindowWidth(),
            winMin.y + ImGui::GetWindowHeight());
        bool isVisible = (cursor.y + cellH > winMin.y) && (cursor.y < winMax.y);

        if (isVisible)
        {
            ImU32 bgCol = selected ? IM_COL32(44, 93, 135, 255)
                : hovered ? IM_COL32(65, 65, 65, 255)
                : IM_COL32(45, 45, 45, 200);
            ImU32 bdCol = selected ? IM_COL32(100, 160, 220, 255)
                : hovered ? IM_COL32(100, 100, 100, 255)
                : IM_COL32(70, 70, 70, 120);

            ImVec2 r0 = cursor;
            ImVec2 r1 = ImVec2(cursor.x + cellW, cursor.y + cellH);
            dl->AddRectFilled(r0, r1, bgCol, 3.f);
            dl->AddRect(r0, r1, bdCol, 3.f, 0, 1.f);

            ImVec2 iMin = ImVec2(cursor.x + tilePad, cursor.y + tilePad);
            ImVec2 iMax = ImVec2(iMin.x + tileSize, iMin.y + tileSize);

            ImTextureID thumb = nullptr;
            // Objects, groups, models of spawn elements and particles have 3D icons
            const xr_string iconKey = IconKey(key);
            if (!iconKey.empty())
            {
                // The picture has no background of its own, the tile is visible through it.
                float alpha = 0.f;
                thumb = m_Icons.Get(iconKey.c_str(), alpha);
                float live = 0.f;
                if (hovered && key && m_Mode == CBM_OBJECTS)
                {
                    anyHovered = true;
                    if (m_HoverKey != key)
                    {
                        m_HoverKey = key;
                        m_HoverTime = 0.f;
                        m_HoverObject.Clear();
                    }
                    m_HoverTime += dt;
                    const float delay = 0.3f;
                    if (thumb && m_HoverTime > delay && m_HoverObject.Set(key))
                    {
                        CObjectPreview::SCamera camera;
                        const float t = m_HoverTime - delay;
                        camera.yaw += t * t / (t + 0.4f) * 0.9f;
                        CObjectPreview::SOptions options;
                        options.background = selected ? 0x002C5D87 : 0x00414141;
                        const u32 size = u32(tileSize * 2.f + 7.f) / 8 * 8;
                        if (m_HoverPreview.Render(m_HoverObject.Get(), size, size, camera, options))
                            live = 1.f;
                    }
                }
                // Both start from the same angle, so there is nothing to blend
                if (live > 0.f)
                    dl->AddImage(m_HoverPreview.Texture(), iMin, iMax);
                else if (thumb)
                    dl->AddImage(thumb, iMin, iMax, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * alpha)));
                else if (!m_Icons.IsFailed(iconKey.c_str()))
                    DrawSpinner(dl, ImVec2((iMin.x + iMax.x) * 0.5f, (iMin.y + iMax.y) * 0.5f), tileSize * 0.14f, IM_COL32(150, 150, 150, 160));
            }
            // Without a 3D icon: the saved picture of a group, the picture of a texture
            if ((iconKey.empty() || m_Icons.IsFailed(iconKey.c_str())) && (m_Mode == CBM_GROUP || m_Mode == CBM_GLOW))
            {
                thumb = m_FolderHelper.GetThumb(key);
                if (!thumb)
                {
                    // Groups store their screenshots in group thumbnails; object items
                    // use the regular object thumbnail format.
                    const ECustomThumbnail::THMType thumbType =
                        m_Mode == CBM_GROUP ? ECustomThumbnail::ETGroup : ECustomThumbnail::ETTexture;
                    EImageThumbnail* thm = m_Mode == CBM_GROUP
						? static_cast<EImageThumbnail*>(xr_new<EGroupThumbnail>(key, true))
						: ImageLib.CreateThumbnail(key, thumbType, true);
                    if (thm)
                    {
                        ImTextureID tex = nullptr;
                        thm->Update(tex);
                        xr_delete(thm);
                        if (tex)
                            m_FolderHelper.StoreThumb(key, tex);
                        thumb = m_FolderHelper.GetThumb(key);
                    }
                }
            }
            if (!iconKey.empty() && !m_Icons.IsFailed(iconKey.c_str()))
            {
            }
            else if (thumb)
            {
                dl->AddImage(thumb, iMin, iMax, ImVec2(0, 0), ImVec2(1, 1));
            }
            else
            {
                // No picture: the icon of the kind of the item on a quiet plate
                const float round = tileSize * 0.12f;
                dl->AddRectFilled(iMin, iMax, ImGui::GetColorU32(ImGuiCol_FrameBg, 0.85f), round);
                dl->AddRect(iMin, iMax, ImGui::GetColorU32(ImGuiCol_Border, 0.6f), round);
                const float icon = tileSize * 0.42f;
                const ImVec2 at(floorf((iMin.x + iMax.x - icon) * 0.5f), floorf((iMin.y + iMax.y - icon) * 0.5f));
                ModernUI::DrawPath(ModernUI::IconPath(PlaceholderIcon(name)), at, icon,
                    ImGui::GetColorU32(hovered || selected ? ImGuiCol_CheckMark : ImGuiCol_TextDisabled), dl);
            }

            {
                const char* disp = strrchr(name, '\\');
                disp = disp ? disp + 1 : name;
                ImU32 tc = selected ? IM_COL32(255, 255, 255, 255) : IM_COL32(200, 200, 200, 255);
                float ty = iMax.y + 3.f;
                dl->PushClipRect(ImVec2(cursor.x + tilePad, ty),
                    ImVec2(cursor.x + cellW - tilePad, ty + labelH), true);
                const xr_string utf8Display = XrUIManager::ConvertCP1251ToUTF8(disp);
                dl->AddText(ImGui::GetFont(), 11.f,
                    ImVec2(cursor.x + tilePad, ty), tc, utf8Display.c_str());
                dl->PopClipRect();
            }
        }

        bool buttonClicked = false;
        if (key)
        {
            // Both buttons live in the top right corner of the tile and react on release like the tile itself.
            const float button = 20.f;
            const ImVec2 starMin(cursor.x + cellW - button, cursor.y), starMax(cursor.x + cellW, cursor.y + button);
            const ImVec2 bigMin(starMin.x - button, starMin.y), bigMax(starMin.x, starMax.y);
            const bool starHovered = hovered && ImGui::IsMouseHoveringRect(starMin, starMax);
            const bool bigHovered = hovered && ImGui::IsMouseHoveringRect(bigMin, bigMax);
            if (isVisible)
            {
                const bool favorite = IsFavorite(key);
                if (favorite || hovered)
                    DrawStar(dl, ImVec2((starMin.x + starMax.x) * 0.5f, (starMin.y + starMax.y) * 0.5f), starHovered ? 7.5f : 6.5f,
                        favorite ? IM_COL32(255, 205, 65, 255) : starHovered ? IM_COL32(255, 255, 255, 255) : IM_COL32(190, 190, 190, 190), favorite);
                if (hovered)
                    DrawMagnifier(dl, ImVec2((bigMin.x + bigMax.x) * 0.5f, (bigMin.y + bigMax.y) * 0.5f), bigHovered ? 8.5f : 7.5f,
                        bigHovered ? IM_COL32(255, 255, 255, 255) : IM_COL32(190, 190, 190, 190));
            }
            if (starHovered) ImGui::SetTooltip(IsFavorite(key) ? "Remove from Favorite" : "Add to Favorite");
            else if (bigHovered) ImGui::SetTooltip("Big Preview");
            else if (hovered) { const xr_string utf8Key = XrUIManager::ConvertCP1251ToUTF8(key); ImGui::SetTooltip("%s", utf8Key.c_str()); }

            buttonClicked = clicked && (starHovered || bigHovered);
            if (clicked && starHovered) ToggleFavorite(key);
            if (clicked && bigHovered)
            {
                const xr_string big = m_Mode == CBM_GLOW ? xr_string("tex:") + key : IconKey(key).empty() ? xr_string(key) : IconKey(key);
                m_BigPreview.Open(big.c_str(), cursor, ImVec2(cursor.x + cellW, cursor.y + cellH));
            }
        }

        if (clicked && !buttonClicked)
        {
            m_ObjectList->SelectItem(key);
            RememberItem(key);
        }

        // A click may rebuild the list.
        if (m_GridDirty) { rebuilt = true; break; }
        if ((index + 1) % cols && index + 1 < count) ImGui::SameLine();
    }
    if (!anyHovered)
    {
        m_HoverObject.Clear();
        m_HoverKey.clear();
        m_HoverTime = 0.f;
    }
    if (m_ViewDirty) ApplyView();
    ImGui::PopStyleVar();
}

void UIContentBrowser::DrawSidePreview(float size)
{
    const ImVec2 min = ImGui::GetCursorScreenPos(), max(min.x + size, min.y + size);
    ImGui::InvisibleButton("##side_preview", ImVec2(size, size));
    if (!HasSidePreview())
        return;
    const ImGuiIO& io = ImGui::GetIO();
    m_SideTime += io.DeltaTime;
    // Particles live in the panel
    if (m_Mode == CBM_PARTICLES)
        m_SideVisual.Update(io.DeltaTime);
    if (ImGui::IsItemActive())
        m_SideOrbit.Rotate(io.MouseDelta.x, io.MouseDelta.y);
    else
        m_SideOrbit.wanted.yaw += io.DeltaTime * 0.35f;
    if (ImGui::IsItemHovered())
    {
        if (io.MouseWheel != 0.f) m_SideOrbit.Zoom(io.MouseWheel);
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        {
            const xr_string big = m_Mode == CBM_OBJECTS ? xr_string(m_SideObject.Name()) : IconKey(*m_CurrentItem);
            if (!big.empty())
                m_BigPreview.Open(big.c_str(), min, max);
        }
        else if (!ImGui::IsItemActive()) ImGui::SetTooltip("Drag to rotate, wheel to zoom, double click for Big Preview");
    }
    m_SideOrbit.Update(io.DeltaTime);
    const u32 pixels = u32(size * 2.f + 7.f) / 8 * 8;
    const float alpha = m_SideTime < 0.25f ? m_SideTime / 0.25f : 1.f;
    CObjectPreview::SOptions options;
    const ImVec4 back = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
    options.background = D3DCOLOR_ARGB(0, int(back.x * 255.f), int(back.y * 255.f), int(back.z * 255.f));
    CPreviewDrawable* drawable = m_Mode == CBM_GROUP ? static_cast<CPreviewDrawable*>(&m_SideGroup) : &m_SideVisual;
    const bool rendered = m_Mode == CBM_OBJECTS ? m_SidePreview.Render(m_SideObject.Get(), pixels, pixels, m_SideOrbit.current, options)
        : m_SidePreview.Render(drawable, pixels, pixels, m_SideOrbit.current, options);
    if (rendered)
        ImGui::GetWindowDrawList()->AddImage(m_SidePreview.Texture(), min, max, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * alpha)));
}

void UIContentBrowser::RememberItem(const char* key)
{
    if (!key || !key[0]) return;
    m_RecentItems.erase(std::remove(m_RecentItems.begin(), m_RecentItems.end(), xr_string(key)), m_RecentItems.end());
    m_RecentItems.insert(m_RecentItems.begin(), key);
    if (m_RecentItems.size() > 25) m_RecentItems.resize(25);
    SaveUserState();
}

bool UIContentBrowser::IsFavorite(const char* key) const
{
    return key && std::find(m_FavoriteItems.begin(), m_FavoriteItems.end(), xr_string(key)) != m_FavoriteItems.end();
}

void UIContentBrowser::ToggleFavorite(const char* key)
{
    if (!key || !key[0]) return;
    if (IsFavorite(key)) m_FavoriteItems.erase(std::remove(m_FavoriteItems.begin(), m_FavoriteItems.end(), xr_string(key)), m_FavoriteItems.end());
    else m_FavoriteItems.push_back(key);
    SaveUserState();
    m_ViewDirty = true;
}


void UIContentBrowser::LoadUserState()
{
    string_path fn;
    if (!FS.exist(fn, "$local_root$", UserCfgPath()) &&
        !FS.exist(fn, "$sdk_root$", UserCfgPath()))
        return;

    CInifile ini(fn, true);
    if (ini.section_exist("recent"))
        for (int i = 0; i < 25; ++i) { char k[32]; sprintf_s(k, "item%d", i); if (ini.line_exist("recent", k)) m_RecentItems.push_back(ini.r_string("recent", k)); }
    if (ini.section_exist("favorites"))
        for (int i = 0; i < 500; ++i) { char k[32]; sprintf_s(k, "item%d", i); if (ini.line_exist("favorites", k)) m_FavoriteItems.push_back(ini.r_string("favorites", k)); }
    if (!ini.section_exist("state"))
        return;

    if (ini.line_exist("state", "visible"))
        m_bVisible = ini.r_bool("state", "visible");
    if (ini.line_exist("state", "show_preview"))
        m_bShowPreview = ini.r_bool("state", "show_preview");
}

void UIContentBrowser::SaveUserState()
{
    string_path fn;
    FS.update_path(fn, "$local_root$", UserCfgPath());

    CInifile ini(fn, false, false, true);
    ini.w_bool("state", "visible", m_bVisible);
    ini.w_bool("state", "show_preview", m_bShowPreview);
    for (int i = 0; i < (int)m_RecentItems.size(); ++i) { char k[32]; sprintf_s(k, "item%d", i); ini.w_string("recent", k, m_RecentItems[i].c_str()); }
    for (int i = 0; i < (int)m_FavoriteItems.size(); ++i) { char k[32]; sprintf_s(k, "item%d", i); ini.w_string("favorites", k, m_FavoriteItems[i].c_str()); }
    ini.save_as(fn);
}

// ‚"Ä‚"Ä main Draw ‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä‚"Ä
void UIContentBrowser::Draw()
{
    // Other tools may modify or delete library objects
    if (UI->GetEState() != esEditScene)
    {
        ReleaseObjects();
        m_BigPreview.CloseImmediately();
    }
    DrawBrowser();
    m_BigPreview.Draw();
}

void UIContentBrowser::DrawBrowser()
{
    if (m_RemoveTexture) { m_RemoveTexture->Release(); m_RemoveTexture = nullptr; }
    if (!m_bVisible) return;

    {
        ObjClassID target = LTools->GetTarget();
        EContentBrowserMode wantedMode = CBM_OBJECTS;
        if (target == OBJCLASS_SPAWNPOINT) wantedMode = CBM_SPAWN;
        else if (target == OBJCLASS_GROUP) wantedMode = CBM_GROUP;
        else if (target == OBJCLASS_PS) wantedMode = CBM_PARTICLES;
        else if (target == OBJCLASS_GLOW) wantedMode = CBM_GLOW;
        if (wantedMode != m_Mode)
            SetMode(wantedMode);
    }

    ImGui::SetNextWindowSize(ImVec2(900, 500), ImGuiCond_FirstUseEver);
    // It lives in the bottom drawer of the Level Editor and is always there: no close button
    if (!ImGui::Begin("Content Browser", nullptr,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
    {
        ImGui::End(); return;
    }

    const char* modeLabel = m_Mode == CBM_SPAWN ? "Spawn Elements" : m_Mode == CBM_GROUP ? "Groups" :
        m_Mode == CBM_PARTICLES ? "Particles" : m_Mode == CBM_GLOW ? "Glows" : "Objects";
    const char* modeIcon = m_Mode == CBM_SPAWN ? "cls_spawn" : m_Mode == CBM_GROUP ? "cls_group" :
        m_Mode == CBM_PARTICLES ? "cls_ps" : m_Mode == CBM_GLOW ? "cls_glow" : "cls_object";
    const float dpi = XrUIManager::GetUIScale(), font = ImGui::GetFontSize(), button = ImGui::GetFrameHeight() + 4.f * dpi;
    {
        // What is shown, where it is and how to find it in one row
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float labelWidth = ImGui::CalcTextSize(modeLabel).x + font + 24.f * dpi;
        draw->AddRectFilled(p, ImVec2(p.x + labelWidth, p.y + button), ImGui::GetColorU32(ImGuiCol_CheckMark, .16f), ImGui::GetStyle().FrameRounding);
        ModernUI::DrawPath(ModernUI::IconPath(modeIcon), ImVec2(p.x + 8.f * dpi, p.y + (button - font) * .5f), font, ImGui::GetColorU32(ImGuiCol_CheckMark));
        draw->AddText(ImVec2(p.x + 14.f * dpi + font, floorf(p.y + (button - font) * .5f)), ImGui::GetColorU32(ImGuiCol_Text), modeLabel);
        ImGui::Dummy(ImVec2(labelWidth, button));
        ImGui::SameLine(0, 10.f * dpi);
        const float right = ImGui::GetContentRegionMax().x;
        const float searchWidth = ImClamp(right * .25f, 120.f * dpi, 260.f * dpi), sliderWidth = 90.f * dpi;
        const float controls = searchWidth + sliderWidth + button * 3.f + 26.f * dpi;
        const float breadcrumbWidth = right - ImGui::GetCursorPosX() - controls - 8.f * dpi;
        if (breadcrumbWidth > 60.f * dpi)
        {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
            ImGui::BeginChild("##cb_path", ImVec2(breadcrumbWidth, button), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground);
            ImGui::SetCursorPosY(floorf((button - ImGui::GetTextLineHeight()) * .5f));
            DrawBreadcrumb();
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::SameLine(0, 0);
        }
        ImGui::SetCursorPosX(ImMax(ImGui::GetCursorPosX(), right - controls));
        ModernUI::SearchField("##search", "Search", m_SearchBuf, sizeof(m_SearchBuf), searchWidth);
        ImGui::SameLine(0, 8.f * dpi);
        ImGui::SetNextItemWidth(sliderWidth);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, ImGui::GetStyle().FramePadding.y + 2.f * dpi));
        ImGui::SliderFloat("##scale", &m_TileScale, 0.5f, 2.f, "%.1fx");
        ImGui::PopStyleVar();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Tile size");
        ImGui::SameLine(0, 8.f * dpi);
        if (ModernUI::IconButton("refresh", "Refresh", button, "Refresh")) Refresh();
        ImGui::SameLine(0, 2.f * dpi);
        if (ModernUI::IconButton("sync", "Download", button, "Sync objects")) RefreshObjects();
        ImGui::SameLine(0, 2.f * dpi);
        if (ModernUI::IconButton("preview", "Eye", button, "Preview panel", m_bShowPreview)) { m_bShowPreview = !m_bShowPreview; SaveUserState(); }
    }
    ImGui::Dummy(ImVec2(0, 1.f * dpi));

    const float previewW = m_bShowPreview ? 200.f : 0.f;
    const float bodyH = ImGui::GetContentRegionAvail().y;

    ImGui::BeginChild("##cb_tree", ImVec2(160, bodyH), true);
    if (ImGui::Selectable("Recent", m_View == CBV_RECENT)) { m_View = CBV_RECENT; m_FolderHelper.m_CurrentPath = ""; ApplyView(); }
    if (ImGui::Selectable("Favorite", m_View == CBV_FAVORITES)) { m_View = CBV_FAVORITES; m_FolderHelper.m_CurrentPath = ""; ApplyView(); }
    ImGui::Separator();
    bool rootClicked = false;
    m_FolderHelper.DrawFolderTreePanel(m_ObjectList, &rootClicked, m_View == CBV_ALL);
    if (rootClicked && m_View != CBV_ALL) { m_View = CBV_ALL; ApplyView(); }
    ImGui::EndChild();

    ImGui::SameLine(0, 3);

    float gridW = previewW > 0 ? -(previewW + 3) : 0;
    ImGui::BeginChild("##cb_grid", ImVec2(gridW, bodyH), false,
        ImGuiWindowFlags_HorizontalScrollbar);
    DrawTileGridCustom();
    ImGui::EndChild();

    if (previewW > 0)
    {
        ImGui::SameLine(0, 3);
        ImGui::BeginChild("##cb_preview", ImVec2(previewW, bodyH), true);
        if (m_Mode != CBM_GLOW)
        {
            if (m_Mode == CBM_OBJECTS && !m_SideObject.Get() && m_CurrentItem.size() && UI->GetEState() == esEditScene && !m_SideObject.Is(*m_CurrentItem))
                m_SideObject.Set(*m_CurrentItem);
            DrawSidePreview(previewW - 16);
        }
        else if (m_RealTexture)
        {
            ImGui::Image(m_RealTexture, ImVec2(previewW - 16, previewW - 16));
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("Double click for Big Preview");
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && m_CurrentItem.size())
                    m_BigPreview.Open((xr_string("tex:") + *m_CurrentItem).c_str(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            }
        }
        else
            ImGui::Dummy(ImVec2(previewW - 16, previewW - 16));

        if (*m_CurrentItem)
        {
            ImGui::Separator();
            const char* k = *m_CurrentItem;
            const char* disp = strrchr(k, '\\');
            const xr_string utf8Display = XrUIManager::ConvertCP1251ToUTF8(disp ? disp + 1 : k);
            ImGui::TextWrapped("%s", utf8Display.c_str());
            ImGui::Separator();
            m_Props->Draw();
        }
        ImGui::EndChild();
    }

    ImGui::End();
}
