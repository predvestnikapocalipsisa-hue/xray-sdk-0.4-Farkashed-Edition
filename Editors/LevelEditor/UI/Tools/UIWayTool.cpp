#include "stdafx.h"
#include "../../../XrEUI/ModernPanel.h"
namespace MP = ModernUI::Panel;

UIWayTool::UIWayTool()
{
    m_WayMode = true;
    m_AutoLink = true;
    m_AutoFlag = false;
}

UIWayTool::~UIWayTool()
{}

void UIWayTool::Draw()
{
    if (MP::BeginSection("Mode", "cls_way"))
    {
        if (MP::Segmented("way mode", "Way", "Points", &m_WayMode, "Edit whole ways", "Edit the points of ways"))
            LTools->SetTarget(OBJCLASS_WAY, m_WayMode ? 0 : 1);
        MP::EndSection();
    }
    if (MP::BeginSection("Links", "Link"))
    {
        MP::Toggle("Auto Link", &m_AutoLink, "New points are linked to the selected ones");
        MP::Toggle("Auto Flag", &m_AutoFlag, "New points get the flags of the selected ones");
        // Links are edited point by point
        auto pointMode = [this]() -> bool
        {
            if (!m_WayMode)
                return true;
            ELog.DlgMsg(mtInformation, "Before editing enter Point Mode.");
            return false;
        };
        auto finish = [](bool changed)
        {
            if (changed)
                Scene->UndoSave();
            ExecCommand(COMMAND_UPDATE_PROPERTIES);
        };
        MP::BeginRow(2);
        if (MP::Action("Create 1-Link", "Link", "One-way links between the selected points") && pointMode())
        {
            bool bRes = false;
            ObjectList lst;
            Scene->GetQueryObjects(lst, OBJCLASS_WAY, 1, 1, 0);
            for (ObjectIt it = lst.begin(); it != lst.end(); it++)
            {
                ((CWayObject *)(*it))->RemoveLink();
                bRes |= ((CWayObject *)(*it))->Add1Link();
            }
            finish(bRes);
        }
        if (MP::Action("Convert to 1-Link", "Swap", "Make the links of the selected points one-way"))
        {
            ObjectList lst;
            int cnt = Scene->GetQueryObjects(lst, OBJCLASS_WAY, 1, 1, 0);
            for (ObjectIt it = lst.begin(); it != lst.end(); it++)
                ((CWayObject *)(*it))->Convert1Link();
            finish(cnt != 0);
        }
        if (MP::Action("Create 2-Link", "Link", "Two-way links between the selected points") && pointMode())
        {
            bool bRes = false;
            ObjectList lst;
            Scene->GetQueryObjects(lst, OBJCLASS_WAY, 1, 1, 0);
            for (ObjectIt it = lst.begin(); it != lst.end(); it++)
                bRes |= ((CWayObject *)(*it))->Add2Link();
            finish(bRes);
        }
        if (MP::Action("Convert to 2-Link", "Swap", "Make the links of the selected points two-way"))
        {
            ObjectList lst;
            int cnt = Scene->GetQueryObjects(lst, OBJCLASS_WAY, 1, 1, 0);
            for (ObjectIt it = lst.begin(); it != lst.end(); it++)
                ((CWayObject *)(*it))->Convert2Link();
            finish(cnt != 0);
        }
        if (MP::Action("Invert Link", "Swap", "Turn the links of the selected points the other way") && pointMode())
        {
            ObjectList lst;
            int cnt = Scene->GetQueryObjects(lst, OBJCLASS_WAY, 1, 1, 0);
            for (ObjectIt it = lst.begin(); it != lst.end(); it++)
                ((CWayObject *)(*it))->InvertLink();
            finish(cnt != 0);
        }
        if (MP::Action("Remove Link", "Unlink", "Remove the links of the selected points", MP::Danger) && pointMode())
        {
            ObjectList lst;
            int cnt = Scene->GetQueryObjects(lst, OBJCLASS_WAY, 1, 1, 0);
            for (ObjectIt it = lst.begin(); it != lst.end(); it++)
                ((CWayObject *)(*it))->RemoveLink();
            finish(cnt != 0);
        }
        MP::EndRow();
        MP::EndSection();
    }
}