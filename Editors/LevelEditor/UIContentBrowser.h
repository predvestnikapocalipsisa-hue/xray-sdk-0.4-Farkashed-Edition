#pragma once
#include "UITileToolHelper.h"
#include "UI/ObjectIcons.h"
#include "UI/UIBigPreview.h"

// Forward declarations
class UIObjectTool;
class UISpawnTool;

enum EContentBrowserMode
{
    CBM_OBJECTS,
    CBM_SPAWN,
    CBM_GROUP,
    CBM_PARTICLES,
    CBM_GLOW,
};

enum EContentBrowserView { CBV_ALL, CBV_RECENT, CBV_FAVORITES };

class UIContentBrowser
{
public:
    UIContentBrowser();
    ~UIContentBrowser();

    void Draw();
    void Refresh();
    void RefreshObjects();
    void SetMode(EContentBrowserMode mode);

    // Call once after creating tool forms so the browser can notify them on selection
    void SetObjectTool(UIObjectTool* t) { m_ObjectToolRef = t; }
    void SetSpawnTool(UISpawnTool* t) { m_SpawnToolRef = t; }

    void Show() { m_bVisible = true; }
    void Hide() { m_bVisible = false; }
    bool IsVisible() { return m_bVisible; }

private:
    void OnItemFocused(ListItem* item);
    void DrawBrowser();
    void DrawSidePreview(float size);
    void ReleaseObjects();
    void DrawBreadcrumb();
    void DrawTileGridCustom();
    void LoadUserState();
    void SaveUserState();
    void RememberItem(const char* key);
    bool IsFavorite(const char* key) const;
    void ToggleFavorite(const char* key);
    void ApplyView();
    void AddCachedItem(const char* key, int flags, LPVOID data);
    // Key of the 3D icon of an item (see CObjectIcons), empty when the item has no model
    xr_string IconKey(const char* key) const;
    bool HasSidePreview() const;
    const char* PlaceholderIcon(const char* name) const;
    static const char* UserCfgPath() { return "content_browser.ltx"; }


    UIItemListForm* m_ObjectList;
    UITileToolHelper  m_FolderHelper;
    UIPropertiesForm* m_Props;

    ImTextureID  m_RealTexture;
    ImTextureID  m_RemoveTexture;
    shared_str   m_CurrentItem;

    EContentBrowserMode m_Mode;

    // weak refs to tool forms — set externally, not owned
    UIObjectTool* m_ObjectToolRef;
    UISpawnTool* m_SpawnToolRef;

    char  m_SearchBuf[256];
    float m_TileScale;
    bool  m_bVisible;
    bool  m_bShowPreview;
    struct CachedItem { xr_string key; int flags; LPVOID data; };
    EContentBrowserView m_View;
    xr_vector<CachedItem> m_CachedItems;
    bool m_ViewDirty;
    bool m_CacheNeedsAssign;

    // Items passing the folder/search/view filters, rebuilt only when one of them changes.
    void UpdateGridItems(const char* filter);
    xr_vector<ListItem*> m_GridItems;
    xr_string m_GridFilter;
    xr_string m_GridSearch;
    bool m_GridDirty;

    CObjectIcons m_Icons;
    UIBigPreview m_BigPreview;
    // The icon under the cursor is alive
    CPreviewObject m_HoverObject;
    CObjectPreview m_HoverPreview;
    xr_string m_HoverKey;
    float m_HoverTime;
    // The panel of the selected object
    CPreviewObject m_SideObject;
    CPreviewVisual m_SideVisual; // spawn elements and particles
    CPreviewGroup m_SideGroup;
    xr_map<xr_string, xr_string> m_IconKeys;
    CObjectPreview m_SidePreview;
    SOrbit m_SideOrbit;
    float m_SideTime;
    xr_vector<xr_string> m_RecentItems;
    xr_vector<xr_string> m_FavoriteItems;
};