#include "stdafx.h"
#include "../../../XrEUI/ModernPanel.h"
namespace MP = ModernUI::Panel;

UIShapeTool::UIShapeTool()
{
    Tool = nullptr;
    m_AttachShape = false;
}

UIShapeTool::~UIShapeTool()
{
}

void UIShapeTool::Draw()
{
    if (MP::BeginSection("Shape", "cls_shape"))
    {
        MP::Segmented("shape kind", "Sphere", "Box", &m_SphereMode, "New shapes are spheres", "New shapes are boxes");
        if (MP::Toggle("Attach Shape...", &m_AttachShape, "Picked shapes are attached to the selected one"))
        {
            if (m_AttachShape)
                ExecCommand(COMMAND_CHANGE_ACTION, etaAdd);
        }
        if (MP::Action("Detach All", "Unlink", "Split the selected shapes into single ones"))
        {
            ObjectList lst;
            if (Scene->GetQueryObjects(lst, OBJCLASS_SHAPE, 1, 1, 0))
            {
                Scene->SelectObjects(false, OBJCLASS_SHAPE);
                for (ObjectIt it = lst.begin(); it != lst.end(); it++)
                    ((CEditShape *)*it)->Detach();
            }
        }
        MP::EndSection();
    }
    if (MP::BeginSection("Level Bound", "Bounds"))
    {
        if (MP::Toggle("Edit Level Bound", &EditLevelBound, "Show and edit the bound of the level"))
        {
            if (EditLevelBound)
                Tool->OnEditLevelBounds(false);
        }
        if (EditLevelBound && MP::Action("Recalc", "Refresh", "Compute the bound from the level again"))
            Tool->OnEditLevelBounds(true);
        MP::EndSection();
    }
}
