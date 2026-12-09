#include "stdafx.h"
#include "UISceneTabBar.h"
#include "../Kernel/UI_LevelMain.h"
#include "UISceneFileDialog.h"
#include "../../XrEUI/ModernUI.h"
#include "../../XrEUI/imgui_internal.h"

xr_vector<SceneTab> UISceneTabBar::s_tabs;
int UISceneTabBar::s_activeIdx = -1;
unsigned UISceneTabBar::s_nextTabId = 1;
unsigned UISceneTabBar::s_selectTabId = 0;
unsigned UISceneTabBar::s_activateTabId = 0;
unsigned UISceneTabBar::s_closeTabId = 0;
extern bool IsTransformInProgress();

namespace
{
    bool exitReview = false;
    int exitCursor = 0, exitPrevious = -1;

    // Tab actions waiting for the next frame
    xr_vector<unsigned> closeQueue;
    bool newRequested = false;

    // Look of the strip: animations live outside any ImGui window, the strip changes its size
    ImGuiStorage motion;
    unsigned dragId = 0, menuTabId = 0, shownActiveId = 0;
    float dragGrab = 0.f, dragStartX = 0.f;
    bool dragMoved = false;
    float scroll = 0.f, scrollTarget = 0.f, stripWidth = -1.f;
    float indicatorX = -1.f, indicatorW = 0.f;

    xr_string NormalizeScenePath(const char* path)
    {
        xr_string result = path ? path : "";
        for (char& ch : result)
        {
            if (ch == '/') ch = '\\';
            ch = (char)tolower((unsigned char)ch);
        }
        return result;
    }
}

xr_string UISceneTabBar::NameFromPath(const char* path)
{
    xr_string name = path ? path : "";
    const size_t slash = name.find_last_of("/\\");
    if (slash != xr_string::npos) name.erase(0, slash + 1);
    const size_t dot = name.rfind('.');
    if (dot != xr_string::npos) name.erase(dot);
    return name.empty() ? xr_string("Untitled") : name;
}

bool UISceneTabBar::CanSwitch()
{
    return Scene && !UISceneFileDialog::IsOpen() && !Scene->locked() && !LUI->IsInGame() &&
        LUI->GetEState() == esEditScene && !UI->IsMouseCaptured() &&
        !UI->IsMouseInUse() && !LTools->GizmoDragging() && !IsTransformInProgress();
}

void UISceneTabBar::RememberActive()
{
    LTools->CommitSceneProperties();
    if (s_activeIdx < 0) OnSceneLoaded(LTools->m_LastFileName.c_str(), nullptr);
    SceneTab& tab = s_tabs[s_activeIdx];
    tab.camera = EDevice.m_Camera;
    tab.filePath = LTools->m_LastFileName;
    tab.selectionName = LTools->m_LastSelectionName;
    tab.target = LTools->GetTarget();
    tab.subTarget = LTools->GetSubTarget();
    // The first target change may still be queued during initialization.
    if (tab.target >= OBJCLASS_COUNT)
    {
        tab.target = OBJCLASS_SCENEOBJECT;
        tab.subTarget = estDefault;
    }
    tab.isModified = Scene->IsUnsaved();
}

void UISceneTabBar::OnSceneLoaded(const char* path, const char* name)
{
    if (s_activeIdx < 0)
    {
        SceneTab tab;
        tab.id = s_nextTabId++;
        tab.scene = Scene;
        s_tabs.push_back(tab);
        s_activeIdx = (int)s_tabs.size() - 1;
    }
    ReplaceActiveScene(path, name);
    s_selectTabId = s_tabs[s_activeIdx].id;
}

void UISceneTabBar::ReplaceActiveScene(const char* path, const char* name)
{
    if (s_activeIdx < 0) { OnSceneLoaded(path, name); return; }
    SceneTab& tab = s_tabs[s_activeIdx];
    tab.filePath = path ? path : "";
    tab.displayName = name && name[0] ? xr_string(name) : NameFromPath(path);
    tab.isModified = Scene->IsUnsaved();
}

void UISceneTabBar::OnSceneSaved(const char* path)
{
    OnSceneLoaded(path, nullptr);
}

void UISceneTabBar::OnSceneModified(bool modified)
{
    if (s_activeIdx >= 0) s_tabs[s_activeIdx].isModified = modified;
}

void UISceneTabBar::SwitchToTab(int idx)
{
    if (idx < 0 || idx >= (int)s_tabs.size() || idx == s_activeIdx || !CanSwitch()) return;
    RememberActive();
    // Physics and inspector callbacks refer to the active scene globally.
    g_scene_physics.DestroyAll();
    g_scene_physics.UpdateLevelCollision();
    LTools->DetachScene();
    s_activeIdx = idx;
    SceneTab& tab = s_tabs[idx];
    s_selectTabId = tab.id;
    Scene = tab.scene;
    LTools->m_LastFileName = tab.filePath;
    LTools->m_LastSelectionName = tab.selectionName;
    EDevice.m_Camera = tab.camera;
    LTools->AttachScene(tab.target, tab.subTarget);
    Tools->ClearDebugDraw();
    LSndLib->RefreshEnvGeometry();
    ExecCommand(COMMAND_UPDATE_CAPTION);
    UI->RedrawScene();
}

bool UISceneTabBar::ActivateTab(int idx)
{
    if (!CanSwitch() || idx < 0 || idx >= (int)s_tabs.size()) return false;
    SwitchToTab(idx);
    return s_activeIdx == idx;
}

bool UISceneTabBar::ActivatePath(const char* path)
{
    const xr_string key = NormalizeScenePath(path);
    if (key.empty()) return false;
    for (int i = 0; i < (int)s_tabs.size(); ++i)
        if (NormalizeScenePath(s_tabs[i].filePath.c_str()) == key)
        {
            SwitchToTab(i);
            return true;
        }
    return false;
}

bool UISceneTabBar::NewScene()
{
    if (!CanSwitch()) return false;
    const bool initialScene = s_tabs.empty();
    if (!initialScene) RememberActive();
    g_scene_physics.DestroyAll();
    g_scene_physics.UpdateLevelCollision();
    LTools->DetachScene();
    // COMMAND_CLEAR also initializes the editor. Register that first scene
    // directly instead of retaining an extra scene with the Dummy target.
    if (!initialScene)
    {
        Scene = xr_new<EScene>();
        Scene->OnCreate();
    }
    Scene->Reset();
    LTools->m_LastFileName = "";
    LTools->m_LastSelectionName = "";
    EDevice.m_Camera.Reset();
    SceneTab tab;
    tab.id = s_nextTabId++;
    tab.scene = Scene;
    tab.displayName = "Untitled";
    s_tabs.push_back(tab);
    s_activeIdx = (int)s_tabs.size() - 1;
    s_selectTabId = tab.id;
    LTools->AttachScene(OBJCLASS_SCENEOBJECT, estDefault);
    Scene->UndoSave();
    Scene->m_RTFlags.zero();
    LSndLib->RefreshEnvGeometry();
    ExecCommand(COMMAND_UPDATE_CAPTION);
    return true;
}

bool UISceneTabBar::CloseTab(int idx)
{
    if (idx < 0 || idx >= (int)s_tabs.size() || !CanSwitch()) return false;
    const unsigned previous = s_activeIdx >= 0 ? s_tabs[s_activeIdx].id : 0;
    SwitchToTab(idx);
    LTools->CommitSceneProperties();
    if (!Scene->IfModified())
    {
        if (UISceneFileDialog::IsOpen())
        {
            const unsigned closing = s_tabs[idx].id;
            UISceneFileDialog::OnComplete([closing, previous](bool saved) {
                const unsigned target = saved ? closing : previous;
                for (int i = 0; i < (int)s_tabs.size(); ++i)
                    if (s_tabs[i].id == target)
                    {
                        if (saved) RequestClose(i);
                        else ActivateTab(i);
                        break;
                    }
            });
            return false;
        }
        for (int i = 0; i < (int)s_tabs.size(); ++i)
            if (s_tabs[i].id == previous) { SwitchToTab(i); break; }
        s_selectTabId = s_tabs[s_activeIdx].id;
        return false;
    }
    LTools->DetachScene();
    Scene->OnDestroy();
    xr_delete(Scene);
    s_tabs.erase(s_tabs.begin() + idx);
    s_activeIdx = -1;
    if (s_tabs.empty())
    {
        Scene = xr_new<EScene>();
        Scene->OnCreate();
        Scene->Reset();
        LTools->m_LastFileName = "";
        LTools->m_LastSelectionName = "";
        EDevice.m_Camera.Reset();
        LTools->AttachScene(OBJCLASS_SCENEOBJECT, estDefault);
        Scene->UndoSave();
        Scene->m_RTFlags.zero();
        OnSceneLoaded("", nullptr);
    }
    else
    {
        int next = _min(idx, (int)s_tabs.size() - 1);
        for (int i = 0; i < (int)s_tabs.size(); ++i)
            if (s_tabs[i].id == previous) next = i;
        // There is no outgoing scene after destruction.
        SceneTab& tab = s_tabs[next];
        s_activeIdx = next;
        Scene = tab.scene;
        LTools->m_LastFileName = tab.filePath;
        LTools->m_LastSelectionName = tab.selectionName;
        EDevice.m_Camera = tab.camera;
        LTools->AttachScene(tab.target, tab.subTarget);
    }
    s_selectTabId = s_tabs[s_activeIdx].id;
    g_scene_physics.UpdateLevelCollision();
    LSndLib->RefreshEnvGeometry();
    ExecCommand(COMMAND_UPDATE_CAPTION);
    UI->RedrawScene();
    return true;
}

bool UISceneTabBar::IfModified()
{
    if (s_tabs.empty()) return Scene->IfModified();
    if (!CanSwitch()) return false;
    if (!exitReview)
    {
        exitReview = true;
        exitCursor = 0;
        exitPrevious = s_activeIdx;
    }
    for (; exitCursor < (int)s_tabs.size(); ++exitCursor)
    {
        const int i = exitCursor;
        SwitchToTab(i);
        LTools->CommitSceneProperties();
        const bool unsaved = Scene->IsUnsaved();
        s_tabs[i].isModified = unsaved;
        if (!Scene->IfModified())
        {
            if (UISceneFileDialog::IsOpen())
            {
                UISceneFileDialog::OnComplete([](bool saved) {
                    if (saved)
                    {
                        ++exitCursor;
                        ExecCommand(COMMAND_QUIT);
                    }
                    else
                    {
                        exitReview = false;
                        ActivateTab(exitPrevious);
                    }
                });
            }
            else
            {
                exitReview = false;
                SwitchToTab(exitPrevious);
            }
            return false;
        }
        // Discard is provisional until the entire exit check succeeds. Saving
        // clears the tab marker through OnSceneSaved; discard leaves it set.
        if (unsaved && s_tabs[i].isModified)
            Scene->m_RTFlags.set(EScene::flRT_Unsaved, TRUE);
    }
    SwitchToTab(exitPrevious);
    exitReview = false;
    return true;
}

void UISceneTabBar::Shutdown()
{
    exitReview = false;
    // The tool's normal shutdown destroys the active scene afterwards.
    EScene* active = Scene;
    g_scene_physics.DestroyAll();
    for (SceneTab& tab : s_tabs)
        if (tab.scene != active)
        {
            Scene = tab.scene;
            Scene->OnDestroy();
            xr_delete(tab.scene);
        }
    Scene = active;
    s_tabs.clear();
    s_activeIdx = -1;
    s_selectTabId = s_activateTabId = s_closeTabId = 0;
    closeQueue.clear();
    newRequested = false;
    dragId = menuTabId = shownActiveId = 0;
}


// The last open level stays: there is always a scene to edit
static bool CanCloseAny() { return UISceneTabBar::s_tabs.size() > 1; }

void UISceneTabBar::RequestClose(int idx)
{
    if (CanCloseAny() && idx >= 0 && idx < (int)s_tabs.size()) s_closeTabId = s_tabs[idx].id;
}

void UISceneTabBar::RequestCloseMany(const xr_vector<unsigned>& ids)
{
    closeQueue = ids;
}

void UISceneTabBar::RequestNew()
{
    newRequested = true;
}

void UISceneTabBar::MoveTab(int from, int to)
{
    const int count = (int)s_tabs.size();
    if (from == to || from < 0 || to < 0 || from >= count || to >= count) return;
    const unsigned active = s_activeIdx >= 0 ? s_tabs[s_activeIdx].id : 0;
    SceneTab moved = s_tabs[from];
    s_tabs.erase(s_tabs.begin() + from);
    s_tabs.insert(s_tabs.begin() + to, moved);
    for (int i = 0; i < count; ++i)
        if (s_tabs[i].id == active) s_activeIdx = i;
}

void UISceneTabBar::Update()
{
    if (!CanSwitch()) return;
    if (newRequested)
    {
        newRequested = false;
        closeQueue.clear();
        ExecCommand(COMMAND_CLEAR);
        return;
    }
    unsigned close = s_closeTabId;
    const unsigned activate = s_activateTabId;
    s_closeTabId = s_activateTabId = 0;
    if (!close && !closeQueue.empty())
    {
        close = closeQueue.front();
        closeQueue.erase(closeQueue.begin());
    }
    for (int i = 0; i < (int)s_tabs.size(); ++i)
        if (close && s_tabs[i].id == close)
        {
            if (!CanCloseAny()) { closeQueue.clear(); return; }
            // Cancelled or still waiting for the save dialog: the rest of a batch stays open
            if (!CloseTab(i)) closeQueue.clear();
            return;
        }
    for (int i = 0; i < (int)s_tabs.size(); ++i)
        if (activate && s_tabs[i].id == activate) { SwitchToTab(i); return; }
}

namespace
{
    // A value sliding to its target, kept in the strip's own storage
    float Slide(ImGuiID key, float target, float speed)
    {
        const float value = ModernUI::Step(motion.GetFloat(key, target), target, speed);
        motion.SetFloat(key, value);
        return value;
    }

    // A square icon button at the end of the strip
    bool StripButton(const char* id, const char* icon, float size, bool active, bool enabled)
    {
        const bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size)) && enabled;
        const bool hovered = enabled && ImGui::IsItemHovered();
        const ImGuiID key = ImGui::GetID(id);
        const float over = ModernUI::AnimateState(&motion, key ^ 0x51AD9C33u, hovered);
        const float on = ModernUI::AnimateState(&motion, key ^ 0x19C7E2D5u, active, 14.f);
        const float held = ModernUI::AnimateState(&motion, key ^ 0x7E11D00Du, enabled && ImGui::IsItemActive(), 26.f);
        const ImGuiStyle& style = ImGui::GetStyle();
        const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
        const ImVec2 p = ImGui::GetItemRectMin(), end = ImGui::GetItemRectMax();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float dpi = XrUIManager::GetUIScale(), rounding = 7.f * dpi;
        if (over > 0.f)
            draw->AddRectFilled(p, end, ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_ButtonHovered], over)), rounding);
        if (on > 0.f)
            draw->AddRectFilled(p, end, ImGui::GetColorU32(ModernUI::Alpha(accent, .2f * on)), rounding);
        const ImVec4 ink = ModernUI::Mix(ModernUI::Mix(ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled],
            style.Colors[ImGuiCol_Text], .6f), style.Colors[ImGuiCol_Text], over), accent, on);
        const float iconSize = 15.f * dpi * (1.f + .06f * over - .12f * held);
        ModernUI::DrawPath(ModernUI::IconPath(icon), ImVec2((p.x + end.x - iconSize) * .5f, (p.y + end.y - iconSize) * .5f),
            iconSize, ImGui::GetColorU32(ink), draw);
        return pressed;
    }

    xr_string TabName(const SceneTab& tab)
    {
        if (tab.displayName == "Untitled") return ModernUI::DisplayText("Untitled");
        return XrUIManager::ConvertCP1251ToUTF8(tab.displayName.c_str());
    }
}

float UISceneTabBar::Draw(const ImVec2& min, const ImVec2& max)
{
    const float dpi = XrUIManager::GetUIScale();
    if (max.x - min.x < 160.f * dpi) return 0.f;
    if (s_activeIdx < 0) OnSceneLoaded(LTools->m_LastFileName.c_str(), nullptr);
    s_tabs[s_activeIdx].isModified = Scene->IsUnsaved();

    const ImGuiStyle& style = ImGui::GetStyle();
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
    // Clicks are taken only while a switch is possible; the strip dims only while the scene is held
    const bool interactive = CanSwitch();
    const float dim = ModernUI::AnimateState(&motion, 0xD1A7u, UISceneFileDialog::IsOpen() || Scene->locked());

    const float margin = 6.f * dpi, barH = 34.f * dpi, pad = 5.f * dpi, tabH = barH - pad * 2.f, gap = 2.f * dpi;
    const float iconSize = 14.f * dpi, slot = 16.f * dpi, maxText = 180.f * dpi, button = tabH;
    const float rounding = 10.f * dpi, tabRounding = 7.f * dpi;
    const float fontSize = ImGui::GetFontSize();
    ImFont* bold = ModernUI::BoldFont();
    const int count = (int)s_tabs.size();

    // ---- layout: a new tab grows in, its neighbours slide aside
    struct Cell { xr_string name; float full, width; };
    xr_vector<Cell> cells(count);
    xr_vector<float> offset(count), drawnX(count);
    float content = 0.f;
    for (int i = 0; i < count; ++i)
    {
        Cell& cell = cells[i];
        cell.name = TabName(s_tabs[i]);
        const float textW = ImMin(bold->CalcTextSizeA(fontSize, FLT_MAX, 0.f, cell.name.c_str()).x, maxText);
        cell.full = floorf(10.f * dpi + iconSize + 7.f * dpi + textW + 8.f * dpi + slot + 6.f * dpi);
        const float appear = ModernUI::AnimateState(&motion, s_tabs[i].id * 2654435761u ^ 0xA99E4Du, true, 14.f);
        cell.width = floorf(cell.full * ModernUI::EaseOut(appear));
        offset[i] = content;
        content += cell.width + gap;
    }
    content = ImMax(content - gap, 0.f);

    const float controls = 9.f * dpi + button * 2.f + gap;
    const float available = max.x - min.x - margin * 2.f;
    const float want = ImMin(available, pad + content + controls + pad);
    stripWidth = stripWidth < 0.f ? want : ModernUI::Step(stripWidth, want, 16.f);
    const float width = floorf(ImMin(stripWidth, available));
    const float view = ImMax(width - pad * 2.f - controls, 40.f * dpi);
    const float maxScroll = ImMax(content - view, 0.f);

    const ImVec2 pos(floorf(min.x + margin), floorf(min.y + margin)), end(pos.x + width, pos.y + barH);
    ImGui::SetNextWindowPos(pos);
    ImGui::SetNextWindowSize(ImVec2(width, barH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav;
    ImGui::Begin("###LevelDocuments", nullptr, flags);
    ImGui::PopStyleVar(3);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, style.Alpha * (1.f - .45f * dim));
    ImDrawList* draw = ImGui::GetWindowDrawList();

    // ---- the strip: the same floating glass as the panel of the viewport
    ImVec4 back = style.Colors[ImGuiCol_WindowBg];
    back.w = .86f;
    draw->PushClipRectFullScreen();
    ModernUI::Shadow(draw, pos, end, rounding, 10.f * dpi, .8f);
    ModernUI::GlassPanel(draw, pos, end, ImGui::GetColorU32(back), rounding);
    draw->AddRect(pos, end, ImGui::GetColorU32(ImGuiCol_Border, .8f), rounding);
    draw->PopClipRect();

    // ---- scrolling: the wheel over the strip, the active tab stays in view
    const bool stripHovered = ImGui::IsWindowHovered();
    if (stripHovered && interactive && (io.MouseWheel != 0.f || io.MouseWheelH != 0.f))
        scrollTarget -= (io.MouseWheel + io.MouseWheelH) * 80.f * dpi;
    const ImVec2 tabsMin(pos.x + pad, pos.y + pad), tabsMax(tabsMin.x + view, pos.y + pad + tabH);
    const unsigned activeId = s_tabs[s_activeIdx].id;
    if (activeId != shownActiveId || s_selectTabId)
    {
        const float a = offset[s_activeIdx], b = a + cells[s_activeIdx].full;
        if (a < scrollTarget) scrollTarget = a - 16.f * dpi;
        if (b > scrollTarget + view) scrollTarget = b - view + 16.f * dpi;
        shownActiveId = activeId;
    }
    // A carried tab pushes the strip at its ends
    if (dragId && dragMoved)
    {
        const float edge = 28.f * dpi, speed = 700.f * dpi * io.DeltaTime;
        if (io.MousePos.x < tabsMin.x + edge) scrollTarget -= speed;
        if (io.MousePos.x > tabsMax.x - edge) scrollTarget += speed;
    }
    scrollTarget = ImClamp(scrollTarget, 0.f, maxScroll);
    scroll = ImClamp(ModernUI::Step(scroll, scrollTarget, 18.f), 0.f, maxScroll);
    const float origin = tabsMin.x - scroll;

    int dragged = -1;
    for (int i = 0; i < count; ++i)
    {
        const ImGuiID key = s_tabs[i].id * 2654435761u ^ 0x0FF5E7u;
        if (s_tabs[i].id == dragId && dragMoved)
        {
            dragged = i;
            const float x = ImClamp(io.MousePos.x - dragGrab, origin, origin + ImMax(content - cells[i].width, 0.f));
            // The tab lands smoothly from where it was dropped
            motion.SetFloat(key, x - origin);
            drawnX[i] = x;
        }
        else drawnX[i] = origin + Slide(key, offset[i], 20.f);
    }

    ImGui::PushClipRect(ImVec2(tabsMin.x, pos.y), ImVec2(tabsMax.x, end.y), true);
    const int fadeFrom = draw->VtxBuffer.Size;

    // ---- the mark of the active tab slides between the tabs
    {
        const float x = drawnX[s_activeIdx] - origin, w = cells[s_activeIdx].width;
        if (indicatorX < 0.f || dragged == s_activeIdx) { indicatorX = x; indicatorW = w; }
        else { indicatorX = ModernUI::Step(indicatorX, x, 22.f); indicatorW = ModernUI::Step(indicatorW, w, 22.f); }
        const ImVec2 a(floorf(origin + indicatorX), tabsMin.y), b(a.x + indicatorW, tabsMax.y);
        if (b.x - a.x > 2.f)
        {
            draw->AddRectFilled(a, b, ImGui::GetColorU32(ModernUI::Mix(ModernUI::Alpha(style.Colors[ImGuiCol_Text], .05f),
                ModernUI::Alpha(accent, .16f), .7f)), tabRounding);
            const float cx = (a.x + b.x) * .5f;
            ModernUI::Glow(draw, a, b, ImVec2(cx, b.y), indicatorW * .45f, ModernUI::Alpha(accent, .32f), tabRounding);
            draw->AddRect(ImVec2(a.x + .5f, a.y + .5f), ImVec2(b.x - .5f, b.y - .5f), ImGui::GetColorU32(ModernUI::Alpha(accent, .45f)), tabRounding);
            const float line = ImMax(indicatorW * .5f - 8.f * dpi, 6.f * dpi) * .5f;
            draw->AddRectFilled(ImVec2(cx - line, b.y - 2.5f * dpi), ImVec2(cx + line, b.y - .5f * dpi), ImGui::GetColorU32(accent), 2.f * dpi);
        }
    }

    bool openMenu = false;
    const auto drawTab = [&](int i)
    {
        const SceneTab& tab = s_tabs[i];
        const Cell& cell = cells[i];
        const ImVec2 a(floorf(drawnX[i]), tabsMin.y), b(a.x + cell.width, tabsMax.y);
        const bool active = i == s_activeIdx;
        ImGui::PushID((int)tab.id);
        ImGui::SetCursorScreenPos(a);
        ImGui::InvisibleButton("##tab", ImVec2(ImMax(cell.width, 1.f), tabH),
            ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonRight);
        const bool hovered = interactive && ImGui::IsItemHovered() && (!dragId || dragId == tab.id);
        const ImVec2 slotMin(b.x - 6.f * dpi - slot, floorf((a.y + b.y - slot) * .5f)), slotMax(slotMin.x + slot, slotMin.y + slot);
        const bool closable = CanCloseAny();
        const bool overClose = closable && hovered && ImGui::IsMouseHoveringRect(slotMin, slotMax);
        if (interactive)
        {
            if (ImGui::IsItemActivated() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            {
                if (!overClose && !active) s_activateTabId = tab.id;
                dragId = tab.id;
                dragGrab = io.MousePos.x - a.x;
                dragStartX = io.MousePos.x;
                dragMoved = false;
            }
            if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) RequestClose(i);
            if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
            {
                menuTabId = tab.id;
                openMenu = true;
            }
        }
        if (dragId == tab.id)
        {
            if (ImGui::IsItemActive() && fabsf(io.MousePos.x - dragStartX) > 5.f * dpi) dragMoved = true;
            if (!ImGui::IsItemActive())
            {
                if (ImGui::IsItemDeactivated() && !dragMoved && overClose) RequestClose(i);
                dragId = 0;
                dragMoved = false;
            }
        }

        const float over = ModernUI::AnimateState(&motion, tab.id ^ 0x51AD9C33u, hovered);
        const float on = ModernUI::AnimateState(&motion, tab.id ^ 0x19C7E2D5u, active, 14.f);
        const float lift = ModernUI::AnimateState(&motion, tab.id ^ 0x11F70E5u, dragId == tab.id && dragMoved, 16.f);
        if (lift > 0.f)
        {
            draw->PushClipRectFullScreen();
            ModernUI::Shadow(draw, a, b, tabRounding, 8.f * dpi * lift, .7f * lift);
            draw->PopClipRect();
            ImVec4 surface = ModernUI::Mix(style.Colors[ImGuiCol_WindowBg], style.Colors[ImGuiCol_Text], .08f);
            surface.w = .96f * lift;
            draw->AddRectFilled(a, b, ImGui::GetColorU32(surface), tabRounding);
            draw->AddRect(a, b, ImGui::GetColorU32(ModernUI::Alpha(accent, .6f * lift)), tabRounding);
        }
        const float hoverFill = over * (1.f - on) * (1.f - lift);
        if (hoverFill > 0.f)
            draw->AddRectFilled(a, b, ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_ButtonHovered], .8f * hoverFill)), tabRounding);

        // Icon and name
        const ImVec4 iconInk = ModernUI::Mix(ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], .35f * over), accent, on);
        const float iconY = floorf((a.y + b.y - iconSize) * .5f);
        ModernUI::DrawPath(ModernUI::IconPath("Globe"), ImVec2(a.x + 10.f * dpi, iconY), iconSize, ImGui::GetColorU32(iconInk), draw);
        const float textX = a.x + 10.f * dpi + iconSize + 7.f * dpi, textMax = slotMin.x - 4.f * dpi;
        if (textMax > textX)
        {
            const ImVec4 textInk = ModernUI::Mix(ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], .55f),
                style.Colors[ImGuiCol_Text], ImMax(over, on));
            const bool strong = on > .5f;
            if (strong) ImGui::PushFont(bold);
            ImGui::PushStyleColor(ImGuiCol_Text, textInk);
            ImGui::RenderTextEllipsis(draw, ImVec2(textX, floorf((a.y + b.y - ImGui::GetFontSize()) * .5f)), ImVec2(textMax, b.y),
                textMax, textMax, cell.name.c_str(), nullptr, nullptr);
            ImGui::PopStyleColor();
            if (strong) ImGui::PopFont();
        }

        // The slot at the end: a dot for unsaved changes, the close cross under the cursor
        const ImVec2 sc((slotMin.x + slotMax.x) * .5f, (slotMin.y + slotMax.y) * .5f);
        const float cross = ModernUI::AnimateState(&motion, tab.id ^ 0xC105E00u, closable && (hovered || (active && !tab.isModified)), 18.f);
        const float hot = ModernUI::AnimateState(&motion, tab.id ^ 0xC10E500u, overClose, 20.f);
        if (tab.isModified && cross < 1.f)
        {
            const float k = 1.f - cross;
            draw->AddCircleFilled(sc, 5.5f * dpi * k, ImGui::GetColorU32(ModernUI::Alpha(accent, .22f * k)), 16);
            draw->AddCircleFilled(sc, 3.5f * dpi * k, ImGui::GetColorU32(ModernUI::Alpha(accent, k)), 16);
        }
        if (cross > 0.f)
        {
            if (hot > 0.f)
                draw->AddRectFilled(slotMin, slotMax, ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_ButtonHovered], hot)), 5.f * dpi);
            const float strength = (hovered ? 1.f : .55f) * cross;
            const ImVec4 crossInk = ModernUI::Alpha(ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], hot), strength);
            const float size = 13.f * dpi;
            ModernUI::DrawPath(ModernUI::IconPath("Close"), ImVec2(sc.x - size * .5f, sc.y - size * .5f), size, ImGui::GetColorU32(crossInk), draw);
        }

        if (hovered && !dragMoved && !overClose && ImGui::GetCurrentContext()->HoveredIdTimer > .5f)
        {
            ImGui::BeginTooltip();
            ImGui::PushFont(bold);
            ImGui::TextUnformatted(cell.name.c_str());
            ImGui::PopFont();
            if (tab.filePath.empty()) ImGui::TextDisabled("Not saved yet");
            else ImGui::TextDisabled("%s", XrUIManager::ConvertCP1251ToUTF8(tab.filePath.c_str()).c_str());
            if (tab.isModified) ImGui::TextColored(accent, "Unsaved changes");
            ImGui::EndTooltip();
        }
        else if (overClose && !dragMoved)
            ImGui::SetTooltip("Close");
        ImGui::PopID();
    };
    for (int i = 0; i < count; ++i)
        if (i != dragged) drawTab(i);
    // Tabs fade out at a scrolled edge
    const bool fadeLeft = scroll > .5f, fadeRight = scroll < maxScroll - .5f;
    if (fadeLeft || fadeRight)
    {
        const float fadeW = 28.f * dpi;
        for (int v = fadeFrom; v < draw->VtxBuffer.Size; ++v)
        {
            ImDrawVert& vert = draw->VtxBuffer[v];
            float k = 1.f;
            if (fadeLeft) k *= ImClamp((vert.pos.x - tabsMin.x) / fadeW, 0.f, 1.f);
            if (fadeRight) k *= ImClamp((tabsMax.x - vert.pos.x) / fadeW, 0.f, 1.f);
            const ImU32 alpha = ImU32(float((vert.col >> IM_COL32_A_SHIFT) & 0xFF) * k);
            vert.col = (vert.col & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
        }
    }
    // The carried tab is above the rest
    if (dragged >= 0) drawTab(dragged);
    ImGui::PopClipRect();

    // ---- the buttons at the end
    const float split = tabsMax.x + 4.f * dpi;
    draw->AddLine(ImVec2(split, pos.y + 9.f * dpi), ImVec2(split, end.y - 9.f * dpi), ImGui::GetColorU32(ImGuiCol_Border));
    ImGui::SetCursorScreenPos(ImVec2(split + 5.f * dpi, tabsMin.y));
    if (StripButton("##new_level", "Plus", button, false, interactive)) RequestNew();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("New level");
    ImGui::SetCursorScreenPos(ImVec2(split + 5.f * dpi + button + gap, tabsMin.y));
    const bool listOpen = ImGui::IsPopupOpen("##levels_list");
    if (StripButton("##all_levels", "List", button, listOpen, true)) ImGui::OpenPopup("##levels_list");
    // The list opens under its button, to the right: the strip sits at the left edge
    const ImVec2 listPos(ImGui::GetItemRectMin().x, end.y + 6.f * dpi);
    if (ImGui::IsItemHovered() && !listOpen) ImGui::SetTooltip("All open levels");
    // Some tabs are out of view: the button says so
    if (maxScroll > .5f)
    {
        const ImVec2 at(ImGui::GetItemRectMax().x - 4.f * dpi, ImGui::GetItemRectMin().y + 4.f * dpi);
        draw->AddCircleFilled(at, 3.f * dpi, ImGui::GetColorU32(accent), 12);
    }
    // A double click on the free part of the strip opens a new level
    if (interactive && stripHovered && !ImGui::IsAnyItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        RequestNew();

    // A carried tab takes the place of the neighbour it passes the middle of
    if (dragged >= 0)
    {
        const float center = drawnX[dragged] - origin + cells[dragged].width * .5f;
        if (dragged > 0 && center < offset[dragged - 1] + cells[dragged - 1].width * .5f)
            MoveTab(dragged, dragged - 1);
        else if (dragged < count - 1 && center > offset[dragged + 1] + cells[dragged + 1].width * .5f)
            MoveTab(dragged, dragged + 1);
    }
    ImGui::PopStyleVar();

    // ---- menus
    if (openMenu) ImGui::OpenPopup("##tab_menu");
    if (ImGui::BeginPopup("##tab_menu"))
    {
        int idx = -1;
        for (int i = 0; i < (int)s_tabs.size(); ++i)
            if (s_tabs[i].id == menuTabId) idx = i;
        if (idx < 0) ImGui::CloseCurrentPopup();
        else
        {
            const SceneTab& tab = s_tabs[idx];
            const int total = (int)s_tabs.size();
            const auto closeWhere = [&](bool (*keep)(int, int))
            {
                xr_vector<unsigned> ids;
                for (int i = 0; i < total; ++i)
                    if (!keep(i, idx)) ids.push_back(s_tabs[i].id);
                RequestCloseMany(ids);
            };
            if (ImGui::MenuItem("Close", "Middle click", false, total > 1)) RequestClose(idx);
            if (ImGui::MenuItem("Close Others", nullptr, false, total > 1))
                closeWhere([](int i, int at) { return i == at; });
            if (ImGui::MenuItem("Close to the Right", nullptr, false, idx < total - 1))
                closeWhere([](int i, int at) { return i <= at; });
            if (ImGui::MenuItem("Close All", nullptr, false, total > 1))
                closeWhere([](int, int) { return false; });
            ImGui::Separator();
            const bool saved = !tab.filePath.empty();
            if (ImGui::MenuItem("Copy Path", nullptr, false, saved))
                ImGui::SetClipboardText(XrUIManager::ConvertCP1251ToUTF8(tab.filePath.c_str()).c_str());
            if (ImGui::MenuItem("Show in Explorer", nullptr, false, saved))
            {
                xr_string args = "/select,\"";
                args += tab.filePath;
                args += "\"";
                ShellExecuteA(nullptr, "open", "explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
            }
            ImGui::Separator();
            if (ImGui::MenuItem("New Level")) RequestNew();
        }
        ImGui::EndPopup();
    }

    ImGui::SetNextWindowPos(listPos, ImGuiCond_Appearing);
    if (ImGui::BeginPopup("##levels_list"))
    {
        ImGui::TextDisabled("Open levels");
        ImGui::SameLine();
        ImGui::TextDisabled("%d", (int)s_tabs.size());
        ImGui::Separator();
        for (int i = 0; i < (int)s_tabs.size(); ++i)
        {
            const SceneTab& tab = s_tabs[i];
            xr_string label;
            label.sprintf("%s###level_item%u", TabName(tab).c_str(), tab.id);
            if (ImGui::Selectable(label.c_str(), i == s_activeIdx, 0, ImVec2(260.f * dpi, 0.f)) && i != s_activeIdx)
                s_activateTabId = tab.id;
            if (ImGui::IsItemHovered())
            {
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) RequestClose(i);
                ImGui::SetTooltip("%s", tab.filePath.empty() ? ModernUI::DisplayText("Not saved yet") :
                    XrUIManager::ConvertCP1251ToUTF8(tab.filePath.c_str()).c_str());
            }
            if (tab.isModified)
            {
                const ImVec2 rmin = ImGui::GetItemRectMin(), rmax = ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(rmax.x - 8.f * dpi, (rmin.y + rmax.y) * .5f), 3.5f * dpi,
                    ImGui::GetColorU32(accent), 16);
            }
        }
        ImGui::EndPopup();
    }

    s_selectTabId = 0;
    ImGui::End();
    return margin + barH + 4.f * dpi;
}
