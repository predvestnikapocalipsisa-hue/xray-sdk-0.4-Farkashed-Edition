#include "stdafx.h"
#include "../../../XrEUI/ModernPanel.h"

UIPropertiesItem::UIPropertiesItem(shared_str Name, UIPropertiesForm* propertiesFrom) : UITreeItem(Name), PropertiesFrom(propertiesFrom)
{
	PItem = nullptr;
}

bool UIPropertiesItem::PassFilter() const
{
	if (PropertiesFrom->PassFilter(DX2U(Name.c_str())))
		return true;
	for (UITreeItem* Item : Items)
		if (static_cast<UIPropertiesItem*>(Item)->PassFilter())
			return true;
	return false;
}

namespace
{
// Icon of a section by the words of its name
const char* SectionIcon(const char* name)
{
	struct Entry { const char* word; const char* icon; };
	static const Entry entries[] = {
		{"transform", "Transform"}, {"position", "Move"}, {"rotation", "Rotate"}, {"scale", "Scale"},
		{"surface", "Layers"}, {"material", "Palette"}, {"texture", "Image"}, {"shader", "Solid"},
		{"build", "Build"}, {"light", "Sun"}, {"sun", "Sun"}, {"color", "Palette"}, {"optimiz", "Settings"},
		{"usage", "Globe"}, {"game", "Globe"}, {"version", "Clock"}, {"time", "Clock"},
		{"reference", "Link"}, {"link", "Link"}, {"sound", "Sound"}, {"particle", "cls_ps"}, {"motion", "Motion"},
		{"anim", "Motion"}, {"shape", "cls_shape"}, {"spawn", "cls_spawn"}, {"way", "cls_way"}, {"fog", "cls_fog"},
		{"detail", "cls_details"}, {"glow", "cls_glow"}, {"sector", "cls_sector"}, {"portal", "cls_portal"},
		{"group", "cls_group"}, {"map", "cls_aimap"}, {"physic", "Motion"}, {"bone", "Motion"}, {"lod", "Image"},
		{"camera", "Camera"}, {"view", "Eye"}, {"render", "Render"}, {"flag", "Pin"}, {"script", "Script"},
		{"custom", "Script"}, {"option", "Settings"}, {"param", "Settings"}, {"target", "Target"},
	};
	for (const Entry& entry : entries)
		if (ModernUI::HasWord(name, entry.word))
			return entry.icon;
	return "Panel";
}
}

UIPropertiesItem* UIPropertiesItem::FindTransformButtons() const
{
	const bool transform = PItem &&
		(xr_strcmp(*Name, "Position") == 0 || xr_strcmp(*Name, "Rotation") == 0 || xr_strcmp(*Name, "Scale") == 0);
	if (!transform || !Owner)
		return nullptr;
	string_path buttonName;
	xr_sprintf(buttonName, "%s Copy/Paste", Name.c_str());
	for (UITreeItem* sibling : Owner->Items)
	{
		UIPropertiesItem* item = static_cast<UIPropertiesItem*>(sibling);
		if (item->PItem && item->PItem->Type() == PROP_BUTTON && xr_strcmp(*item->Name, buttonName) == 0)
			return item;
	}
	return nullptr;
}

bool UIPropertiesItem::IsPairedButton() const
{
	if (!PItem || PItem->Type() != PROP_BUTTON || !Owner)
		return false;
	const xr_string name = Name.c_str();
	const xr_string suffix = " Copy/Paste";
	if (name.size() <= suffix.size() || name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0)
		return false;
	const xr_string pairedName = name.substr(0, name.size() - suffix.size());
	for (UITreeItem* sibling : Owner->Items)
	{
		UIPropertiesItem* item = static_cast<UIPropertiesItem*>(sibling);
		if (item != this && item->PItem && xr_strcmp(*item->Name, pairedName.c_str()) == 0 && item->PItem->Type() == PROP_VECTOR)
			return true;
	}
	return false;
}

void UIPropertiesItem::DrawValue(UIPropertiesItem* transformButtons)
{
	if (transformButtons)
	{
		// Copy and paste are two small icons right of the vector
		const float buttons = ImGui::GetFrameHeight() * 2.f + 2.f;
		const float spacing = ImGui::GetStyle().ItemSpacing.x;
		DrawItem(ImGui::GetContentRegionAvail().x - buttons - spacing);
		ImGui::SameLine(0, spacing);
		ImGui::PushID(transformButtons->Name.c_str());
		transformButtons->DrawItem(buttons);
		ImGui::PopID();
	}
	else
		DrawItem();
}

void UIPropertiesItem::DrawRow(UIPropertiesItem* transformButtons)
{
	const float dpi = ImGui::GetIO().FontGlobalScale;
	const ImGuiStyle& style = ImGui::GetStyle();
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const ImVec2 p = ImGui::GetCursorScreenPos();
	const float row = ImGui::GetFrameHeight();
	const float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
	const float valueX = ImMax(PropertiesFrom->m_ValueX, p.x + 40.f * dpi);
	// The row under the mouse is lit softly
	const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
		ImGui::IsMouseHoveringRect(ImVec2(p.x - 4.f * dpi, p.y - 1.f), ImVec2(right, p.y + row + 1.f), false);
	const float over = ModernUI::AnimateState(ImGui::GetStateStorage(), ImGui::GetID(this) ^ 0x51AD9C33u, hovered, 20.f);
	if (over > 0.f)
		draw->AddRectFilled(ImVec2(p.x - 4.f * dpi, p.y - 1.f), ImVec2(right, p.y + row + 1.f),
			ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_FrameBgHovered], .5f * over)), style.FrameRounding);

	float x = p.x;
	if (PItem && PItem->m_Flags.test(PropItem::flShowCB))
	{
		ImGui::PushID(Name.c_str());
		if (ImGui::CheckboxFlags("##cb", &PItem->m_Flags.flags, PropItem::flCBChecked))
		{
			PItem->OnChange();
			PropertiesFrom->Modified();
		}
		ImGui::PopID();
		x = ImGui::GetItemRectMax().x + 5.f * dpi;
	}
	const xr_string label = DX2U(Name.c_str());
	const float limit = valueX - 8.f * dpi;
	const ImVec2 size = ImGui::CalcTextSize(label.c_str());
	ImGui::PushStyleColor(ImGuiCol_Text, ModernUI::Mix(ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], .45f), style.Colors[ImGuiCol_Text], over));
	ImGui::RenderTextEllipsis(draw, ImVec2(x, p.y + style.FramePadding.y), ImVec2(limit, p.y + row), limit, limit, label.c_str(), nullptr, &size);
	ImGui::PopStyleColor();
	if (x + size.x > limit && ImGui::IsMouseHoveringRect(ImVec2(x, p.y), ImVec2(limit, p.y + row)))
		ImGui::SetTooltip("%s", label.c_str());

	ImGui::SetCursorScreenPos(ImVec2(valueX, p.y));
	DrawValue(transformButtons);
}

void UIPropertiesItem::Draw(int depth)
{
	if (PropertiesFrom->HasFilter() && !PassFilter())
		return;
	if (IsPairedButton())
		return; // drawn by its vector

	UIPropertiesItem* transformButtons = FindTransformButtons();
	if (Items.empty())
	{
		DrawRow(transformButtons);
		return;
	}

	const xr_string label = DX2U(Name.c_str());
	if (depth == 0)
	{
		// Groups of the first level are sections
		if (ModernUI::Panel::BeginSection(label.c_str(), SectionIcon(label.c_str()), nullptr, true, PropertiesFrom->HasFilter()))
		{
			if (PItem)
				DrawRow(transformButtons);
			for (UITreeItem* Item : Items)
				static_cast<UIPropertiesItem*>(Item)->Draw(depth + 1);
			ModernUI::Panel::EndSection();
		}
		return;
	}

	// Deeper groups: a small header which folds, the rows inside are shifted under it
	const float dpi = ImGui::GetIO().FontGlobalScale;
	const ImGuiStyle& style = ImGui::GetStyle();
	ImGui::PushID(Name.c_str());
	ImGuiStorage* storage = ImGui::GetStateStorage();
	const ImGuiID openKey = ImGui::GetID("##open");
	bool open = PropertiesFrom->HasFilter() || storage->GetBool(openKey, true);
	const ImVec2 p = ImGui::GetCursorScreenPos();
	const float row = ImGui::GetFrameHeight();
	const float valueX = ImMax(PropertiesFrom->m_ValueX, p.x + 40.f * dpi);
	if (ImGui::InvisibleButton("##group", ImVec2(ImMax(1.f, valueX - p.x - 4.f * dpi), row)) && !PropertiesFrom->HasFilter())
		storage->SetBool(openKey, open = !open);
	const float over = ModernUI::AnimateState(storage, ImGui::GetID("##over"), ImGui::IsItemHovered());
	const float phase = ModernUI::Animate(storage, ImGui::GetID("##phase"), open ? 1.f : 0.f, 18.f);
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const ImU32 ink = ImGui::GetColorU32(ModernUI::Mix(ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], .7f), style.Colors[ImGuiCol_Text], over));
	ModernUI::Disclosure(draw, ImVec2(p.x - 2.f * dpi, p.y + (row - ImGui::GetFontSize() * .8f) * .5f), ImGui::GetColorU32(ImGuiCol_TextDisabled), phase, .8f);
	const float x = p.x + ImGui::GetFontSize() * .8f + 2.f * dpi, limit = valueX - 8.f * dpi;
	ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(ink));
	ImGui::RenderTextEllipsis(draw, ImVec2(x, p.y + style.FramePadding.y), ImVec2(limit, p.y + row), limit, limit, label.c_str(), nullptr, nullptr);
	ImGui::PopStyleColor();
	if (PItem)
	{
		// A group can carry a value too
		ImGui::SetCursorScreenPos(ImVec2(valueX, p.y));
		DrawValue(transformButtons);
	}
	if (open)
	{
		const float indent = 12.f * dpi;
		const float top = ImGui::GetCursorScreenPos().y;
		ImGui::Indent(indent);
		for (UITreeItem* Item : Items)
			static_cast<UIPropertiesItem*>(Item)->Draw(depth + 1);
		ImGui::Unindent(indent);
		// A guide line keeps the rows of the group together
		const float bottom = ImGui::GetCursorScreenPos().y - 3.f * dpi;
		if (bottom > top)
			draw->AddLine(ImVec2(p.x + 3.f * dpi, top), ImVec2(p.x + 3.f * dpi, bottom), ImGui::GetColorU32(ImGuiCol_Border, .8f));
	}
	ImGui::PopID();
}

void UIPropertiesItem::DrawRoot()
{
	VERIFY(!PItem);
	// A chain of single groups ("Scene Object\Items\...") only repeats the header of the panel
	const UIPropertiesItem* root = this;
	while (root->Items.size() == 1)
	{
		const UIPropertiesItem* only = static_cast<const UIPropertiesItem*>(root->Items[0]);
		if (only->PItem || only->Items.empty())
			break;
		root = only;
	}
	// Values without a group first, then the groups as sections
	for (UITreeItem* Item : root->Items)
		if (Item->Items.empty())
			static_cast<UIPropertiesItem*>(Item)->Draw(0);
	for (UITreeItem* Item : root->Items)
		if (!Item->Items.empty())
			static_cast<UIPropertiesItem*>(Item)->Draw(0);
}

void UIPropertiesItem::DrawItem(float width)
{
	if (!PItem)
		return;

	EPropType type = PItem->Type();

	switch (type)
	{
	case PROP_CANVAS:
	{
		if (PItem->m_Flags.test(PropItem::flMixed))
		{
			ImGui::TextDisabled(DX2U(PItem->GetDrawText().c_str()));

		}
		else
		{
			ImGui::PushItemWidth(-1);
			CanvasValue* val = dynamic_cast<CanvasValue*>(PItem->GetFrontValue()); R_ASSERT(val);
			if (!val->OnDrawCanvasEvent.empty())
				val->OnDrawCanvasEvent(val);
			ImGui::PopItemWidth();
		}
	}
	break;

	case PROP_BUTTON:
		if (PItem->m_Flags.test(PropItem::flMixed))		
			ImGui::TextDisabled(DX2U(PItem->GetDrawText().c_str()));		
		else
		{
			ImGui::PushID(Name.c_str());
			bool bRes = false;
			bool bSafe = false;
			ButtonValue* V = dynamic_cast<ButtonValue*>(PItem->GetFrontValue()); 
			R_ASSERT(V);

			if (V->value.size() == 2 && !xr_strcmp(V->value[0].c_str(), "C") && !xr_strcmp(V->value[1].c_str(), "P"))
			{
				// Copy and paste of a transform vector: two small icons
				const float size = ImGui::GetFrameHeight();
				if (ModernUI::IconButton("copy", "Copy", size, "Copy"))
				{
					V->btn_num = 0;
					bRes |= V->OnBtnClick(bSafe);
				}
				ImGui::SameLine(0, 2);
				if (ModernUI::IconButton("paste", "Paste", size, "Paste"))
				{
					V->btn_num = 1;
					bRes |= V->OnBtnClick(bSafe);
				}
			}
			else if (!V->value.empty())
			{
				const float available = width > 0.f ? width : ImGui::GetContentRegionAvail().x;
				float minimum = ImGui::GetFrameHeight();
				for (const shared_str& label : V->value)
				{
					const float width = ImGui::CalcTextSize(DX2U(label.c_str())).x + ImGui::GetStyle().FramePadding.x * 2.f;
					if (width > minimum) minimum = width;
				}
				int columns = int((available + 2.f) / (minimum + 2.f));
				if (columns < 1) columns = 1;
				if (columns > int(V->value.size())) columns = int(V->value.size());
				float dx = (available - 2.f * (columns - 1)) / columns;
				if (dx < 1.f) dx = 1.f;
				V->btn_num = V->value.size();

				for (RStringVecIt it = V->value.begin(); it != V->value.end(); it++)
				{
					int k = it - V->value.begin();

					if (ImGui::Button(DX2U(it->c_str()), ImVec2(dx, 0)))
					{
						V->btn_num = k;
						bRes |= V->OnBtnClick(bSafe);
					}

					if ((k + 1) % columns != 0 && k + 1 < int(V->value.size()))
						ImGui::SameLine(0, 2);
				}
			}
			else			
				ImGui::Text("");
			
			ImGui::PopID();
            if (bRes) PropertiesFrom->Modified();
		}
		break;

	case PROP_WAVE:
	case PROP_UNDEF:
		break;

	case PROP_CAPTION:	
		ImGui::TextDisabled(DX2U(PItem->GetDrawText().c_str()));
		break;

	default:
		ImGui::PushID(Name.c_str());

		if (PropertiesFrom->IsReadOnly())
		{
			if (type == PROP_BOOLEAN)
			{
				FlagValueCustom* V = dynamic_cast<FlagValueCustom*>(PItem->GetFrontValue()); VERIFY(V);
				ImGui::TextDisabled(V->GetValueEx() ? "true" : "false");
			}
			else			
				ImGui::TextDisabled(DX2U(PItem->GetDrawText().c_str()));			
		}
		else if (PItem->m_Flags.test(PropItem::flMixed) && !PItem->m_Flags.test(PropItem::flIgnoreMixed))
		{
			if (ImGui::Button("(Mixed)", ImVec2(-1, 0)))			
				RemoveMixed();			
		}
		else
		{
			if (PItem->m_Flags.test(PropItem::flDisabled))
			{
				if (type == PROP_FLAG)
				{
					FlagValueCustom* V = dynamic_cast<FlagValueCustom*>(PItem->GetFrontValue()); VERIFY(V);
					ImGui::TextDisabled(V->GetValueEx() ? "true" : "false");
				}
				else				
					ImGui::TextDisabled(DX2U(PItem->GetDrawText().c_str()));				
			}
			else
			{
				ImGui::PushItemWidth(width);
				DrawProp();
				ImGui::PopItemWidth();
			}
		}
		ImGui::PopID();
		break;
	}
}

UITreeItem* UIPropertiesItem::CreateItem(shared_str Name)
{
	return xr_new<UIPropertiesItem>(Name, PropertiesFrom);
}
