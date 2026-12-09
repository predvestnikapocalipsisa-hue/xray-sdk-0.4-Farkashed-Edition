#include "stdafx.h"
#include "../../../XrEUI/ModernPanel.h"
namespace MP = ModernUI::Panel;

UISpawnTool::UISpawnTool()
{
    m_selPercent = 100;
    m_Current = nullptr;
    m_SpawnList = xr_new<UIItemListForm>();
    m_SpawnList->SetOnItemFocusedEvent(TOnILItemFocused(this, &UISpawnTool::OnItemFocused));
    RefreshList();
    m_AttachObject = false;
    m_AutoShape = false;
    m_AutoShapeIsSphere = true;
    m_AutoShapeSize = 3.0f;
    m_GraphPointSpacing = 15.0f;
    m_GraphPointClearExisting = false;
}

UISpawnTool::~UISpawnTool()
{
    xr_delete(m_SpawnList);
}

void UISpawnTool::Draw()
{
	if (MP::BeginSection("Reference Select", "Select"))
	{
		MP::Caption("By the current object");
		MP::BeginRow(2, 70.f);
		if (MP::Action("Select", "Plus", "Select every object with the reference of the current one"))
			SelByRefObject(true);
		if (MP::Action("Deselect", "Minus", "Deselect every object with the reference of the current one"))
			SelByRefObject(false);
		MP::EndRow();
		MP::Caption("By the references of the selection");
		MP::Field("Percent");
		ImGui::SliderFloat("##ref percent", &m_selPercent, 0.f, 100.f, "%.0f %%");
		MP::BeginRow(2, 70.f);
		if (MP::Action("Select only", "Percent", "Select this percent of the objects with the references of the selection, the rest is deselected (=%)"))
			MultiSelByRefObject(true);
		if (MP::Action("Add", "Plus", "Add this percent of the objects with the references of the selection to it (+%)"))
			MultiSelByRefObject(false);
		MP::EndRow();
		MP::EndSection();
	}
    if (MP::BeginSection("Commands", "cls_spawn"))
    {
        if (MP::Toggle("Attach Object...", &m_AttachObject, "A picked object is attached to the selected spawn"))
        {
            if (m_AttachObject)
                ExecCommand(COMMAND_CHANGE_ACTION, etaAdd);
        }
        if (MP::Action("Detach Object", "Unlink", "Detach the objects of the selected spawns"))
        {
            ObjectList lst;
            if (Scene->GetQueryObjects(lst, OBJCLASS_SPAWNPOINT, 1, 1, 0))
            {
                for (ObjectIt it = lst.begin(); it != lst.end(); it++)
                {
                    CSpawnPoint *O = dynamic_cast<CSpawnPoint *>(*it);
                    R_ASSERT(O);
                    O->DetachObject();
                }
            }
        }
        MP::Divider();
        MP::Toggle("Auto Shape", &m_AutoShape, "New spawns get a shape at once");
        if (m_AutoShape)
        {
            MP::Segmented("auto shape kind", "Sphere", "Box", &m_AutoShapeIsSphere);
            MP::Field(m_AutoShapeIsSphere ? "Radius" : "Half-size");
            ImGui::DragFloat("##ashape_size", &m_AutoShapeSize, 0.1f, 0.1f, 100.f, "%.2f m");
        }
        MP::EndSection();
    }
    if (MP::BeginSection("Graph Points", "cls_way", nullptr, false))
    {
        MP::Field("Spacing");
        ImGui::DragFloat("##gp_spacing", &m_GraphPointSpacing, 0.5f, 3.0f, 100.0f, "%.1f m");
        MP::Toggle("Clear existing", &m_GraphPointClearExisting, "Remove the graph points of the level first");
        if (MP::Action("Generate Graph Points", "Wand", nullptr, MP::Primary))
        {
            ESceneSpawnTool* spawn_tool = dynamic_cast<ESceneSpawnTool*>(Scene->GetOTool(OBJCLASS_SPAWNPOINT));
            if (spawn_tool)
            {
                int count = spawn_tool->GenerateGraphPoints(m_GraphPointSpacing, m_GraphPointClearExisting);
                ELog.Msg(mtInformation, "Generated %d graph point(s).", count);
            }
        }
        MP::Hint("Points are made from the AI map nodes. Spacing is the least distance between them.");
        MP::EndSection();
    }
    if (MP::BeginSection("Object List", "List"))
    {
        m_SpawnList->Draw();
        MP::EndSection();
    }
}

void UISpawnTool::SelByRefObject(bool flag)
{
    ObjectList objlist;
    LPCSTR N = Current();
    if (N)
    {
        ObjectIt _F = Scene->FirstObj(OBJCLASS_SPAWNPOINT);
        ObjectIt _E = Scene->LastObj(OBJCLASS_SPAWNPOINT);
        for (; _F != _E; _F++)
        {
            if ((*_F)->Visible())
            {
                CSpawnPoint *_O = (CSpawnPoint *)(*_F);
                if (_O->RefCompare(N))
                    _O->Select(flag);
            }
        }
    }
}

void UISpawnTool::MultiSelByRefObject(bool clear_prev)
{
    ObjectList objlist;
    LPU32Vec sellist;
    if (Scene->GetQueryObjects(objlist, OBJCLASS_SPAWNPOINT, 1, 1, -1))
    {
        for (ObjectIt it = objlist.begin(); it != objlist.end(); it++)
        {
            LPCSTR N = ((CSpawnPoint *)*it)->RefName();
            ObjectIt _F = Scene->FirstObj(OBJCLASS_SPAWNPOINT);
            ObjectIt _E = Scene->LastObj(OBJCLASS_SPAWNPOINT);
            for (; _F != _E; _F++)
            {
                CSpawnPoint *_O = (CSpawnPoint *)(*_F);
                if ((*_F)->Visible() && _O->RefCompare(N))
                {
                    if (clear_prev)
                    {
                        _O->Select(false);
                        sellist.push_back((u32 *)_O);
                    }
                    else
                    {
                        if (!_O->Selected())
                            sellist.push_back((u32 *)_O);
                    }
                }
            }
        }
        std::sort(sellist.begin(), sellist.end());
        sellist.erase(std::unique(sellist.begin(), sellist.end()), sellist.end());
        std::random_shuffle(sellist.begin(), sellist.end());
        int max_k = iFloor(float(sellist.size()) / 100.f * float(m_selPercent) + 0.5f);
        int k = 0;
        for (LPU32It o_it = sellist.begin(); k < max_k; o_it++, k++)
        {
            CSpawnPoint *_O = (CSpawnPoint *)(*o_it);
            _O->Select(true);
        }
    }
}

void UISpawnTool::RefreshList()
{
    m_Current = nullptr;
    ListItemsVec items;
    LHelper().CreateItem(items, RPOINT_CHOOSE_NAME, 0, 0, RPOINT_CHOOSE_NAME);
    LHelper().CreateItem(items, ENVMOD_CHOOSE_NAME, 0, 0, ENVMOD_CHOOSE_NAME);
    CInifile::Root &data = ((CInifile *)pSettings)->sections();
    for (CInifile::RootIt it = data.begin(); it != data.end(); it++)
    {
        LPCSTR val;
        if ((*it)->line_exist("$spawn", &val))
        {
            shared_str caption = pSettings->r_string_wb((*it)->Name, "$spawn");
            shared_str sect = (*it)->Name;
            if (caption.size())
            {
                ListItem *I = LHelper().CreateItem(items, caption.c_str(), 0, ListItem::flDrawThumbnail, (LPVOID) * (*it)->Name);
            }
        }
    }
    m_SpawnList->AssignItems(items);
}

void UISpawnTool::OnItemFocused(ListItem *item)
{
    m_Current = 0;
    if (item)
    {
        m_Current = (LPCSTR)item->m_Object;
    }
    ExecCommand(COMMAND_RENDER_FOCUS);
}
