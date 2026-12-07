#include "stdafx.h"
#include "../../XrEUI/ModernUI.h"

UIObjectList *UIObjectList::Form = nullptr;

UIObjectList::UIObjectList()
{
    m_Mode = M_Visible;
    m_SortMode = S_CreationOrder;
    m_Filter[0] = 0;
    m_SelectedObject = nullptr;
    m_AnchorObject = nullptr;
    m_SpawnCategoryIdx = 0;
}

UIObjectList::~UIObjectList()
{
}

void UIObjectList::Draw()
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(340, 300));

    if (!ImGui::Begin("Object List", &bOpen))
    {
        ImGui::PopStyleVar(1);
        ImGui::End();
        return;
    }

    m_VisibleRefs.clear();

    static float rightPanelWidth = 190.0f;
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const float splitterWidth = 6.0f;
    const float maxRightPanelWidth = (std::max)(140.0f, available.x - 186.0f - splitterWidth);
    rightPanelWidth = (std::max)(140.0f, (std::min)(rightPanelWidth, maxRightPanelWidth));
    const float leftPanelWidth = available.x - rightPanelWidth - splitterWidth;
    const float leftListHeight = (std::max)(1.0f, available.y - ImGui::GetFrameHeight() - 10.0f);

    {
        ImGui::BeginGroup();
        if (ImGui::BeginChild("Left", ImVec2(leftPanelWidth, leftListHeight), true))
        {
            DrawObjects();
        }
        ImGui::EndChild();

        ModernUI::SearchField("##value", "Find an object", m_Filter, sizeof(m_Filter), leftPanelWidth);
        ImGui::EndGroup();
    }
    ImGui::SameLine(0.0f, 0.0f);
    ImGui::InvisibleButton("##ObjectListSplitter", ImVec2(splitterWidth, available.y));
    const bool splitterHovered = ImGui::IsItemHovered();
    const bool splitterActive = ImGui::IsItemActive();
    if (splitterHovered || splitterActive)
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    const ImVec2 splitterMin = ImGui::GetItemRectMin();
    const ImVec2 splitterMax = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddRectFilled(splitterMin, splitterMax,
        ImGui::GetColorU32(splitterActive ? ImGuiCol_ButtonActive :
            splitterHovered ? ImGuiCol_ButtonHovered : ImGuiCol_Separator));
    if (splitterActive)
    {
        ImGuiIO& io = ImGui::GetIO();
        rightPanelWidth = (std::max)(140.0f,
            (std::min)(maxRightPanelWidth, rightPanelWidth - io.MouseDelta.x));
    }
    ImGui::SameLine(0.0f, 0.0f);
    if (ImGui::BeginChild("Right", ImVec2(rightPanelWidth, 0)))
    {
        if (ImGui::RadioButton("All", m_Mode == M_All)) m_Mode = M_All;
        if (ImGui::RadioButton("Visible Only", m_Mode == M_Visible)) m_Mode = M_Visible;
        if (ImGui::RadioButton("Invisible Only", m_Mode == M_Inbvisible)) m_Mode = M_Inbvisible;

        ImGui::Separator();
        ImGui::TextUnformatted("Sorting:");
        if (ImGui::RadioButton("By Time", m_SortMode == S_CreationOrder)) m_SortMode = S_CreationOrder;
        if (ImGui::RadioButton("Alphabetical", m_SortMode == S_Alphabetical)) m_SortMode = S_Alphabetical;

        // Spawn category filter — visible only when Spawn class is selected
        ObjClassID cur_cls = LTools ? LTools->CurrentClassID() : OBJCLASS_DUMMY;
        if (cur_cls == OBJCLASS_SPAWNPOINT)
        {
            ImGui::Separator();
            ImGui::TextUnformatted("Spawn filter:");

            RebuildSpawnCategories();

            // Build c-string list for Combo
            // We use a local vector of pointers valid for this frame
            std::vector<const char*> items_cstr;
            items_cstr.reserve(m_SpawnCategories.size());
            for (const auto& s : m_SpawnCategories)
                items_cstr.push_back(s.c_str());

            // Clamp index in case categories changed
            if (m_SpawnCategoryIdx >= (int)items_cstr.size())
                m_SpawnCategoryIdx = 0;

            ImGui::SetNextItemWidth(-1);
            ImGui::Combo("##spawn_cat", &m_SpawnCategoryIdx,
                items_cstr.data(), (int)items_cstr.size());

            // Auto-shape controls
            ESceneCustomOTool* spawn_tool = dynamic_cast<ESceneCustomOTool*>(Scene->GetOTool(OBJCLASS_SPAWNPOINT));
            UISpawnTool* ui_spawn = spawn_tool ? dynamic_cast<UISpawnTool*>(spawn_tool->pForm) : nullptr;
            if (ui_spawn)
            {
                ImGui::Separator();
                bool autoShape = ui_spawn->IsAutoShape();
                if (ImGui::Checkbox("Auto Shape", &autoShape))
                {
                    ui_spawn->SetAutoShape(autoShape);
                }

                if (autoShape)
                {
                    ImGui::Indent();
                    bool isSphere = ui_spawn->IsAutoShapeSphere();
                    if (ImGui::RadioButton("Sphere##objlist_ashape", isSphere))
                        ui_spawn->SetAutoShapeSphere(true);
                    ImGui::SameLine();
                    if (ImGui::RadioButton("Box##objlist_ashape", !isSphere))
                        ui_spawn->SetAutoShapeSphere(false);

                    float shapeSize = ui_spawn->GetAutoShapeSize();
                    ImGui::SetNextItemWidth(-1);
                    if (ui_spawn->IsAutoShapeSphere())
                    {
                        if (ImGui::DragFloat("##objlist_ashape_size", &shapeSize, 0.1f, 0.1f, 100.f, "Radius: %.2f"))
                            ui_spawn->SetAutoShapeSize(shapeSize);
                    }
                    else
                    {
                        if (ImGui::DragFloat("##objlist_ashape_size", &shapeSize, 0.1f, 0.1f, 100.f, "Half-size: %.2f"))
                            ui_spawn->SetAutoShapeSize(shapeSize);
                    }
                    ImGui::Unindent();
                }
            }
        }

        ImGui::Separator();
        if (ImGui::Button("Show Selected", ImVec2(-1, 0)))
        {
            if (m_SelectedObject)
            {
                m_SelectedObject->Show(true);
                m_SelectedObject->Select(true);
            }
        }
        if (ImGui::Button("Hide Selected", ImVec2(-1, 0)))
        {
            if (m_SelectedObject) m_SelectedObject->Show(false);
        }
    }
    ImGui::EndChild();

    ImGui::PopStyleVar(1);
    ImGui::End();
}

void UIObjectList::ResetScene()
{
    if (!Form) return;
    Form->m_PrevSelected = nullptr;
    Form->m_SelectedObject = nullptr;
    Form->m_AnchorObject = nullptr;
    Form->m_VisibleRefs.clear();
    Form->m_ScrollToSelected = false;
    Form->m_SpawnCategoryIdx = 0;
    Form->m_SpawnCategories.clear();
}

void UIObjectList::Update()
{
    if (!Form || !Scene) return;

    CCustomObject* current = nullptr;

    for (SceneToolsMapPairIt it = Scene->FirstTool(); it != Scene->LastTool(); ++it)
    {
        ESceneCustomOTool* ot = dynamic_cast<ESceneCustomOTool*>(it->second);

        if (ot) {
            ObjectList& lst = ot->GetObjects();
            for (CCustomObject* obj : lst) {
                if (obj->Selected()) {
                    current = obj;
                    break;
                }
            }
        }
        if (current) break;
    }

    if (current && Form->m_PrevSelected != current)
    {
        Form->m_SelectedObject = current;
        Form->m_PrevSelected = current;
        Form->m_ScrollToSelected = true;
    }

        if (!Form->IsClosed()) Form->Draw();
        else xr_delete(Form);
    }

void UIObjectList::Show()
{
    if (Form == nullptr) Form = xr_new<UIObjectList>();
}

void UIObjectList::Close()
{
    xr_delete(Form);
}

void UIObjectList::DrawObjects()
{
    m_cur_cls = LTools->CurrentClassID();
    
    for (SceneToolsMapPairIt it = Scene->FirstTool(); it != Scene->LastTool(); ++it)
    {
        ESceneCustomOTool *ot = dynamic_cast<ESceneCustomOTool *>(it->second);
        if (ot && ((m_cur_cls == OBJCLASS_DUMMY) || (it->first == m_cur_cls)))
        {
            if (it->first == OBJCLASS_DUMMY) continue;

            ObjectList lst = ot->GetObjects();
            if (m_SortMode == S_Alphabetical)
            {
                lst.sort([](CCustomObject* a, CCustomObject* b) {
                    return _stricmp(a->GetName(), b->GetName()) < 0;
                });
            }

            ImGui::SetNextItemOpen(true, ImGuiCond_FirstUseEver);
            
            if (ImGui::TreeNode(it->second->ClassDesc()))
            {
                for (ObjectIt _F = lst.begin(); _F != lst.end(); ++_F)
                {
                    CCustomObject* obj = *_F;

                    if (m_Mode == M_Visible && !obj->Visible()) continue;
                    if (m_Mode == M_Inbvisible && obj->Visible()) continue;

                    // Spawn category filter
                    if (it->first == OBJCLASS_SPAWNPOINT && !PassesSpawnCategoryFilter(obj))
                        continue;

                    if (OBJCLASS_GROUP == it->first)
                    {
                        CGroupObject* grp = (CGroupObject*)obj;
                        DrawObject(obj, grp->GetName());

                        ImGui::PushID(grp->GetName());
                        const xr_string utf8GroupName = XrUIManager::ConvertCP1251ToUTF8(grp->GetName());
                        if (ImGui::TreeNode(utf8GroupName.c_str()))
                        {
                            ObjectList grp_lst;
                            grp->GetObjects(grp_lst);
                            if (m_SortMode == S_Alphabetical)
                            {
                                grp_lst.sort([](CCustomObject* a, CCustomObject* b) {
                                    return _stricmp(a->GetName(), b->GetName()) < 0;
                                });
                            }
                            for (ObjectIt _G = grp_lst.begin(); _G != grp_lst.end(); _G++)
                                DrawObject(*_G, nullptr);
                            ImGui::TreePop();
                        }
                        ImGui::PopID();
                    }
                    else
                    {
                        DrawObject(obj, nullptr);
                    }
                }
                ImGui::TreePop();
            }
        }
    }
}

void UIObjectList::RebuildSpawnCategories()
{
    // Collect unique $spawn category strings from all spawn objects in scene.
    // We rebuild every frame — the list is usually tiny so the cost is negligible.
    std::vector<std::string> cats;
    cats.push_back("All");

    ESceneCustomOTool* spawn_tool = dynamic_cast<ESceneCustomOTool*>(Scene->GetOTool(OBJCLASS_SPAWNPOINT));
    if (spawn_tool)
    {
        ObjectList& lst = spawn_tool->GetObjects();
        for (CCustomObject* obj : lst)
        {
            CSpawnPoint* sp = dynamic_cast<CSpawnPoint*>(obj);
            if (!sp) continue;
            LPCSTR ref = sp->RefName();
            if (!ref || !ref[0]) continue;
            if (!pSettings->line_exist(ref, "$spawn")) continue;

            LPCSTR spawn_cat = pSettings->r_string(ref, "$spawn");
            if (!spawn_cat || !spawn_cat[0]) continue;

            std::string cat_str(spawn_cat);
            if (std::find(cats.begin(), cats.end(), cat_str) == cats.end())
                cats.push_back(cat_str);
        }
    }

    // If categories changed — reset index to 0 (All)
    if (cats != m_SpawnCategories)
    {
        m_SpawnCategories = std::move(cats);
        m_SpawnCategoryIdx = 0;
    }
}

bool UIObjectList::PassesSpawnCategoryFilter(CCustomObject* obj) const
{
    // Index 0 means "All" — no filtering
    if (m_SpawnCategoryIdx == 0) return true;
    if (m_SpawnCategories.empty() || m_SpawnCategoryIdx >= (int)m_SpawnCategories.size()) return true;

    CSpawnPoint* sp = dynamic_cast<CSpawnPoint*>(obj);
    if (!sp) return true;
    LPCSTR ref = sp->RefName();
    if (!ref || !ref[0]) return false;
    if (!pSettings->line_exist(ref, "$spawn")) return false;

    LPCSTR spawn_cat = pSettings->r_string(ref, "$spawn");
    if (!spawn_cat) return false;

    return (m_SpawnCategories[m_SpawnCategoryIdx] == spawn_cat);
}

void UIObjectList::DrawObject(CCustomObject *obj, const char *name)
{
    const char* display_name = name ? name : obj->GetName();
    const xr_string filter = XrUIManager::ConvertUTF8ToCP1251(m_Filter);

    if (!filter.empty())
    {
        xr_string filter_lower = filter;
        CharLowerBuffA(&filter_lower[0], (DWORD)filter_lower.size());

        xr_string name_lower = display_name;
        CharLowerBuffA(&name_lower[0], (DWORD)name_lower.size());

        if (strstr(name_lower.c_str(), filter_lower.c_str()) == nullptr)
            return;
    }

    m_VisibleRefs.push_back(obj);

    ImGuiTreeNodeFlags Flags = ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    if (obj->Selected()) Flags |= ImGuiTreeNodeFlags_Bullet;
    if (m_SelectedObject == obj) Flags |= ImGuiTreeNodeFlags_Selected;

    const xr_string utf8DisplayName = XrUIManager::ConvertCP1251ToUTF8(display_name);
    ImGui::TreeNodeEx(utf8DisplayName.c_str(), Flags);

    if (m_ScrollToSelected && m_SelectedObject == obj)
    {
        ImGui::SetScrollHereY(0.5f); 
        m_ScrollToSelected = false;  
    }

    if (ImGui::IsItemClicked())
    {
        ImGuiIO& io = ImGui::GetIO();

        if (io.KeyShift && m_AnchorObject != nullptr)
        {

            int start_idx = -1;
            int end_idx = -1;

            for (int i = 0; i < (int)m_VisibleRefs.size(); ++i)
            {
                if (m_VisibleRefs[i] == m_AnchorObject) start_idx = i;
                if (m_VisibleRefs[i] == obj) end_idx = i;
            }

            if (start_idx != -1 && end_idx != -1)
            {
                int from = _min(start_idx, end_idx);
                int to = _max(start_idx, end_idx);

                if (!io.KeyCtrl) Scene->SelectObjects(false, OBJCLASS_DUMMY);

                for (int i = from; i <= to; ++i)
                {
                    m_VisibleRefs[i]->Select(true);
                }
            }
        }
        else if (io.KeyCtrl)
        {
            obj->Select(!obj->Selected());
            m_AnchorObject = obj;
        }
        else
        {
            Scene->SelectObjects(false, OBJCLASS_DUMMY);
            obj->Select(true);
            m_AnchorObject = obj;
        }

        m_PrevSelected = obj;

        m_SelectedObject = obj;
    }
}
