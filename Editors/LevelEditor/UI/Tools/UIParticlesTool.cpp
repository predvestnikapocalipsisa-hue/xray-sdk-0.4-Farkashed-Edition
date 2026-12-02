#include "stdafx.h"
#include "../../../XrEUI/ModernPanel.h"
namespace MP = ModernUI::Panel;

UIParticlesTool::UIParticlesTool()
{
    m_Current = nullptr;
    m_ParticlesList = xr_new<UIItemListForm>();
    m_ParticlesList->SetOnItemFocusedEvent(TOnILItemFocused(this, &UIParticlesTool::OnItemFocused));
    ListItemsVec items;
    for (PS::PEDIt E = ::Render->PSLibrary.FirstPED(); E != ::Render->PSLibrary.LastPED(); E++)
    {
        ListItem *I = LHelper().CreateItem(items, *(*E)->m_Name, 0, 0, *E);
        I->SetIcon(1);
    }
    for (PS::PGDIt G = ::Render->PSLibrary.FirstPGD(); G != ::Render->PSLibrary.LastPGD(); G++)
    {
        ListItem *I = LHelper().CreateItem(items, *(*G)->m_Name, 0, 0, *G);
        I->SetIcon(2);
    }

    m_ParticlesList->AssignItems(items);
}

UIParticlesTool::~UIParticlesTool()
{
    xr_delete(m_ParticlesList);
}

void UIParticlesTool::Draw()
{
	if (MP::BeginSection("Commands", "cls_ps"))
	{
		MP::Caption("By the reference");
		MP::BeginRow(2, 70.f);
		if (MP::Action("Select", "Plus", "Select every system with the current reference"))
			SelByRef(true);
		if (MP::Action("Deselect", "Minus", "Deselect every system with the current reference"))
			SelByRef(false);
		MP::EndRow();
		MP::Caption("Selected systems");
		MP::BeginRow(2, 70.f);
		if (MP::Action("Play", "RunInGame", "Play the selected visible systems"))
		{
			ObjectIt _F = Scene->FirstObj(OBJCLASS_PS);
			ObjectIt _E = Scene->LastObj(OBJCLASS_PS);
			for (; _F != _E; _F++)
				if ((*_F)->Visible() && (*_F)->Selected())
					((EParticlesObject *)(*_F))->Play();
		}
		if (MP::Action("Stop", "Stop", "Stop the selected visible systems"))
		{
			ObjectIt _F = Scene->FirstObj(OBJCLASS_PS);
			ObjectIt _E = Scene->LastObj(OBJCLASS_PS);
			for (; _F != _E; _F++)
				if ((*_F)->Visible() && (*_F)->Selected())
					((EParticlesObject *)(*_F))->Stop();
		}
		MP::EndRow();
		MP::EndSection();
	}
	if (MP::BeginSection("Particles", "List"))
	{
		m_ParticlesList->Draw();
		MP::EndSection();
	}
}

void UIParticlesTool::SelByRef(bool flag)
{
    if (m_Current)
    {
        ObjectIt _F = Scene->FirstObj(OBJCLASS_PS);
        ObjectIt _E = Scene->LastObj(OBJCLASS_PS);
        for (; _F != _E; _F++)
        {
            if ((*_F)->Visible())
            {
                EParticlesObject *_O = (EParticlesObject *)(*_F);
                if (_O->RefCompare(m_Current))
                    _O->Select(flag);
            }
        }
    }
}

void UIParticlesTool::OnItemFocused(ListItem *item)
{
    m_Current = nullptr;
    if (item)
    {
        m_Current = item->Key();
    }
}
