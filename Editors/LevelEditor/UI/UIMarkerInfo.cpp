#include "stdafx.h"
#include "UIMarkerInfo.h"
#include "UIStatusBar.h"
#include "UIGizmo.h"
#include "../../XrECore/Editor/EditorMarkers.h"
#include "../../XrEUI/ModernUI.h"
#include "../../XrEUI/imgui_internal.h"
#include "../Entry/Spawn/SpawnPoint.h"
#include "../Entry/Light/ELight.h"
#include "../Entry/Sound/ESound_Source.h"
#include "../Entry/Glow/Glow.h"
#include "../Entry/Particles/EParticlesObject.h"
#include "../Entry/WayPoint/WayPoint.h"
#include "../Entry/Shape/EShape.h"

// The pointer was stored a frame ago, the object may be deleted already
static CCustomObject *LiveObject(const void *pointer)
{
	if (!pointer)
		return nullptr;
	for (SceneToolsMapPairIt it = Scene->FirstTool(); it != Scene->LastTool(); ++it)
	{
		ESceneCustomOTool *tool = dynamic_cast<ESceneCustomOTool *>(it->second);
		if (!tool)
			continue;
		for (CCustomObject *object : tool->GetObjects())
			if (object == pointer)
				return object;
	}
	return nullptr;
}

static bool Project(const Fvector &p, const ImVec2 &min, const ImVec2 &max, ImVec2 &out)
{
	const Fmatrix &m = EDevice.mFullTransform;
	const float w = p.x * m._14 + p.y * m._24 + p.z * m._34 + m._44;
	if (w < 0.05f)
		return false;
	out.x = min.x + ((p.x * m._11 + p.y * m._21 + p.z * m._31 + m._41) / w * 0.5f + 0.5f) * (max.x - min.x);
	out.y = min.y + (0.5f - (p.x * m._12 + p.y * m._22 + p.z * m._32 + m._42) / w * 0.5f) * (max.y - min.y);
	return true;
}

void UIMarkerInfo::Fly(CCustomObject *object)
{
	Fbox box;
	Fvector center = object->GetPosition();
	float radius = 0.6f;
	if (object->GetBox(box) && box.is_valid())
	{
		// Zones are big: the camera goes to the element itself, not to its whole volume
		const float size = box.getradius();
		if (size < 12.f)
		{
			box.getcenter(center);
			radius = _max(radius, size);
		}
	}
	Fvector direction;
	direction.sub(center, EDevice.m_Camera.GetPosition());
	if (direction.magnitude() < 0.1f)
		direction.set(EDevice.m_Camera.GetDirection());
	direction.normalize_safe();
	// Looking along the ground or straight down shows nothing
	direction.y = clampr(direction.y, -0.75f, 0.1f);
	direction.normalize_safe();
	EDevice.m_Camera.FlyAround(center, direction, clampr(radius * 2.8f, 4.f, 30.f));
}

void UIMarkerInfo::Choose(CCustomObject *object)
{
	if (LTools->GetTarget() != object->FClassID)
		ExecCommand(COMMAND_CHANGE_TARGET, object->FClassID);
	Scene->SelectObjects(false, OBJCLASS_DUMMY);
	object->Select(true);
	ExecCommand(COMMAND_UPDATE_PROPERTIES);
	UI->RedrawScene();
}

void UIMarkerInfo::Open(CCustomObject *object)
{
	Choose(object);
	m_Name = object->GetName();
	m_Class = object->FClassID;
	m_Icon = ObjectClassIcon(m_Class);
	m_Open = true;
	m_Placed = false;
	m_Content = 0.f;
	m_NextUpdate = 0;
	Fly(object);
	UI->RedrawScene();
}

void UIMarkerInfo::Collect(CCustomObject *object)
{
	m_Rows.clear();
	string256 text;
	const auto add = [this](LPCSTR name, LPCSTR value) {
		if (value && value[0])
			m_Rows.push_back({name, XrUIManager::ConvertCP1251ToUTF8(value)});
	};
	const auto vector = [&](LPCSTR name, const Fvector &v, float scale) {
		xr_sprintf(text, "%.2f   %.2f   %.2f", v.x * scale, v.y * scale, v.z * scale);
		add(name, text);
	};
	const auto meters = [&](LPCSTR name, float value) {
		xr_sprintf(text, "%.2f m", value);
		add(name, text);
	};
	if (CSpawnPoint *spawn = dynamic_cast<CSpawnPoint *>(object))
	{
		add("Section", spawn->RefName());
		if (spawn->m_SpawnData.Valid() && spawn->m_SpawnData.m_Data->visual())
			add("Model", spawn->m_SpawnData.m_Data->visual()->get_visual());
		if (spawn->m_AttachedObject)
			add("Shape", "attached");
	}
	else if (CLight *light = dynamic_cast<CLight *>(object))
	{
		add("Type", light->m_Type == ELight::ltSpot ? "Spot" : "Point");
		meters("Range", light->m_Range);
		xr_sprintf(text, "%.2f", light->m_Brightness);
		add("Brightness", text);
		xr_sprintf(text, "%d   %d   %d", int(light->m_Color.r * 255.f), int(light->m_Color.g * 255.f), int(light->m_Color.b * 255.f));
		add("Color", text);
	}
	else if (ESoundSource *sound = dynamic_cast<ESoundSource *>(object))
	{
		add("Sound", sound->WaveName());
		meters("Min distance", sound->Params().min_distance);
		meters("Max distance", sound->Params().max_distance);
	}
	else if (CGlow *glow = dynamic_cast<CGlow *>(object))
	{
		add("Texture", *glow->m_TexName);
		meters("Radius", glow->m_fRadius);
	}
	else if (EParticlesObject *particles = dynamic_cast<EParticlesObject *>(object))
		add("Effect", particles->GetReferenceName());
	else if (CWayObject *way = dynamic_cast<CWayObject *>(object))
	{
		xr_sprintf(text, "%d", int(way->GetWayPoints().size()));
		add("Points", text);
	}
	else if (CEditShape *shape = dynamic_cast<CEditShape *>(object))
	{
		xr_sprintf(text, "%d", int(shape->GetShapes().size()));
		add("Primitives", text);
	}
	else
		add("Reference", object->RefName());
	vector("Position", object->GetPosition(), 1.f);
	vector("Rotation", object->GetRotation(), 180.f / PI);
	Fbox box;
	if (object->GetBox(box) && box.is_valid())
	{
		Fvector size;
		box.getsize(size);
		vector("Size", size, 1.f);
	}
	meters("Distance", EDevice.vCameraPosition.distance_to(object->GetPosition()));
}

bool UIMarkerInfo::DrawCard(CCustomObject *object, const ImVec2 &min, const ImVec2 &max)
{
	const float dpi = XrUIManager::GetUIScale(), font = ImGui::GetFontSize(), row = font + 6.f * dpi;
	const ImGuiStyle &style = ImGui::GetStyle();
	const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
	const float header = 58.f * dpi, footer = 50.f * dpi;
	const ImVec2 size(304.f * dpi, header + m_Rows.size() * row + 12.f * dpi + footer);
	m_Size = size;

	// Next to the marker, never over the edge of the viewport
	ImVec2 anchor((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
	const bool seen = object && Project(object->GetPosition(), min, max, anchor);
	ImVec2 wanted(anchor.x + 46.f * dpi, anchor.y - size.y * 0.42f);
	if (wanted.x + size.x > max.x - 12.f * dpi)
		wanted.x = anchor.x - 46.f * dpi - size.x;
	wanted.x = ImClamp(wanted.x, min.x + 12.f * dpi, ImMax(min.x + 12.f * dpi, max.x - size.x - 12.f * dpi));
	wanted.y = ImClamp(wanted.y, min.y + 56.f * dpi, ImMax(min.y + 56.f * dpi, max.y - size.y - 12.f * dpi));
	if (!m_Placed)
	{
		m_Pos = wanted;
		m_Placed = true;
	}
	m_Pos = ImVec2(ModernUI::Step(m_Pos.x, wanted.x, 10.f), ModernUI::Step(m_Pos.y, wanted.y, 10.f));

	const float ease = ModernUI::EaseOut(m_Phase);
	const ImVec2 pos(floorf(m_Pos.x), floorf(m_Pos.y + (1.f - ease) * 14.f * dpi)), end(pos.x + size.x, pos.y + size.y);
	ImGui::SetNextWindowPos(pos);
	ImGui::SetNextWindowSize(size);
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, style.Alpha * ease);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::Begin("##marker card", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
		ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | (m_Open ? 0 : ImGuiWindowFlags_NoInputs));
	ImDrawList *draw = ImGui::GetWindowDrawList();
	const float rounding = 12.f * dpi;
	draw->PushClipRectFullScreen();
	if (seen)
	{
		// A thread to the marker
		const ImVec2 edge(anchor.x < pos.x ? pos.x : anchor.x > end.x ? end.x : anchor.x, ImClamp(anchor.y, pos.y + rounding, end.y - rounding));
		draw->AddLine(anchor, edge, ImGui::GetColorU32(ModernUI::Alpha(accent, 0.55f)), 1.4f * dpi);
		draw->AddCircleFilled(anchor, 3.f * dpi, ImGui::GetColorU32(accent), 12);
	}
	ImVec4 back = style.Colors[ImGuiCol_WindowBg];
	back.w = 0.96f;
	ModernUI::Shadow(draw, pos, end, rounding, 20.f * dpi);
	draw->AddRectFilled(pos, end, ImGui::GetColorU32(back), rounding);
	draw->AddRect(pos, end, ImGui::GetColorU32(ModernUI::Alpha(accent, 0.45f)), rounding);
	draw->PopClipRect();

	// ---- header
	const float plate = 36.f * dpi;
	const ImVec2 p(pos.x + 14.f * dpi, pos.y + 12.f * dpi);
	draw->AddRectFilled(p, ImVec2(p.x + plate, p.y + plate), ImGui::GetColorU32(ModernUI::Alpha(accent, 0.18f)), 10.f * dpi);
	if (m_Icon)
		ModernUI::DrawPath(ModernUI::IconPath(m_Icon), ImVec2(p.x + 8.f * dpi, p.y + 8.f * dpi), plate - 16.f * dpi, ImGui::GetColorU32(accent), draw);
	ESceneToolBase *tool = Scene->GetTool(m_Class);
	const float textX = p.x + plate + 12.f * dpi;
	draw->PushClipRect(ImVec2(textX, pos.y), ImVec2(end.x - 42.f * dpi, end.y), true);
	const xr_string name = XrUIManager::ConvertCP1251ToUTF8(m_Name.c_str());
	draw->AddText(ImGui::GetFont(), font * 1.06f, ImVec2(textX, p.y + 1.f * dpi), ImGui::GetColorU32(ImGuiCol_Text), name.c_str());
	draw->AddText(ImGui::GetFont(), font * 0.85f, ImVec2(textX, p.y + 4.f * dpi + font), ImGui::GetColorU32(ImGuiCol_TextDisabled), tool ? tool->ClassDesc() : "");
	draw->PopClipRect();
	ImGui::SetCursorScreenPos(ImVec2(end.x - 38.f * dpi, pos.y + 12.f * dpi));
	bool close = ModernUI::IconButton("close", "Close", 26.f * dpi);

	// ---- values, rows come one after another
	const float valueX = pos.x + 108.f * dpi;
	for (u32 i = 0; i < m_Rows.size(); ++i)
	{
		const float shown = ModernUI::EaseOut(clampr(m_Content * 1.8f - i * 0.12f, 0.f, 1.f));
		const float y = pos.y + header + 4.f * dpi + i * row, shift = (1.f - shown) * 12.f * dpi;
		draw->AddText(ImGui::GetFont(), font * 0.9f, ImVec2(pos.x + 16.f * dpi + shift, y), ImGui::GetColorU32(ImGuiCol_TextDisabled, shown), m_Rows[i].name);
		draw->PushClipRect(ImVec2(valueX, y - 2.f), ImVec2(end.x - 12.f * dpi, y + row), true);
		draw->AddText(ImGui::GetFont(), font * 0.9f, ImVec2(valueX + shift, y), ImGui::GetColorU32(ImGuiCol_Text, shown), m_Rows[i].value.c_str());
		draw->PopClipRect();
		ImGui::SetCursorScreenPos(ImVec2(pos.x + 8.f * dpi, y - 3.f * dpi));
		ImGui::PushID(int(i));
		if (ImGui::InvisibleButton("row", ImVec2(size.x - 16.f * dpi, row)))
		{
			ImGui::SetClipboardText(m_Rows[i].value.c_str());
			XrUIManager::Toast(EUIToast::Info, "Copied", m_Rows[i].value.c_str(), "marker");
		}
		const bool hovered = ImGui::IsItemHovered();
		const float over = ModernUI::AnimateState(ImGui::GetStateStorage(), ImGui::GetID("over"), hovered);
		if (over > 0.f)
			draw->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), ImGui::GetColorU32(ImGuiCol_Text, 0.06f * over), 6.f * dpi);
		if (hovered)
			ImGui::SetTooltip("%s\nClick to copy", m_Rows[i].value.c_str());
		ImGui::PopID();
	}

	// ---- actions
	const float y = end.y - footer + 8.f * dpi, gap = 6.f * dpi, width = (size.x - 28.f * dpi - gap * 2.f) / 3.f;
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.f * dpi, 6.f * dpi));
	ImGui::SetCursorScreenPos(ImVec2(pos.x + 14.f * dpi, y));
	const bool fly = ImGui::Button("Fly to", ImVec2(width, 0));
	ImGui::SameLine(0, gap);
	const bool properties = ImGui::Button("Properties", ImVec2(width, 0));
	ImGui::SameLine(0, gap);
	const bool hide = ImGui::Button("Hide object", ImVec2(width, 0));
	ImGui::PopStyleVar();
	ImGui::End();
	ImGui::PopStyleVar(3);
	if (object && fly)
		Fly(object);
	if (object && properties)
		MainForm->GetPropertiesFrom()->Open();
	if (object && hide)
	{
		object->Select(false);
		object->Show(FALSE);
		UI->RedrawScene();
		close = true;
	}
	return !close;
}

void UIMarkerInfo::Draw()
{
	const ImVec2 min(Markers.ViewMin().x, Markers.ViewMin().y), max(Markers.ViewMax().x, Markers.ViewMax().y);
	const float dpi = XrUIManager::GetUIScale();
	const ImGuiStyle &style = ImGui::GetStyle();

	// ---- name under the cursor
	const CEditorMarkers::SPick *hovered = Markers.Hovered();
	CCustomObject *object = hovered ? LiveObject(hovered->owner) : nullptr;
	if (object)
	{
		// Ghosts behind walls are shown only near the camera, the others must not react
		static const void *tested = nullptr;
		static u32 testTime = 0;
		static bool blocked = false;
		const u32 now = ::GetTickCount();
		Fvector direction;
		direction.sub(hovered->position, EDevice.vCameraPosition);
		const float distance = direction.magnitude();
		if (tested != hovered->owner || now - testTime > 400)
		{
			tested = hovered->owner;
			testTime = now;
			direction.normalize_safe();
			blocked = distance > 45.f && Scene->RayPickObject(distance - 1.5f, EDevice.vCameraPosition, direction, OBJCLASS_SCENEOBJECT, 0, 0);
		}
		if (blocked)
		{
			Markers.Block(hovered->owner);
			object = nullptr;
		}
	}
	if (object)
	{
		m_HoverName = object->GetName() ? object->GetName() : "";
		ESceneToolBase *tool = Scene->GetTool(object->FClassID);
		m_HoverClass = tool ? tool->ClassDesc() : "";
		ImVec2 at;
		if (Project(hovered->position, min, max, at))
			m_HoverPos = ImVec2(at.x, at.y - hovered->pixels);
	}
	m_HoverPhase = ModernUI::Step(m_HoverPhase, object && !(m_Open && m_Name == m_HoverName) ? 1.f : 0.f, 18.f);
	if (m_HoverPhase > 0.f && !m_HoverName.empty())
	{
		ImDrawList *draw = ImGui::GetForegroundDrawList(ImGui::GetMainViewport());
		const xr_string name = XrUIManager::ConvertCP1251ToUTF8(m_HoverName.c_str());
		const ImVec2 extent = ImGui::CalcTextSize(name.c_str());
		const float lift = (1.f - m_HoverPhase) * 6.f * dpi;
		const ImVec2 a(floorf(m_HoverPos.x - extent.x * 0.5f - 10.f * dpi), floorf(m_HoverPos.y - extent.y - 18.f * dpi + lift)), b(a.x + extent.x + 20.f * dpi, a.y + extent.y + 8.f * dpi);
		ImVec4 back = style.Colors[ImGuiCol_WindowBg];
		back.w = 0.95f;
		ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
		const auto faded = [&](ImVec4 color, float alpha) { color.w *= alpha * m_HoverPhase; return ImGui::ColorConvertFloat4ToU32(color); };
		draw->AddRectFilled(a, b, faded(back, 1.f), 7.f * dpi);
		draw->AddRect(a, b, faded(accent, 0.6f), 7.f * dpi);
		const float middle = (a.x + b.x) * 0.5f;
		draw->AddTriangleFilled(ImVec2(middle - 5.f * dpi, b.y - 0.5f), ImVec2(middle + 5.f * dpi, b.y - 0.5f), ImVec2(middle, b.y + 5.f * dpi), faded(back, 1.f));
		draw->AddText(ImVec2(a.x + 10.f * dpi, a.y + 4.f * dpi), faded(style.Colors[ImGuiCol_Text], 1.f), name.c_str());
	}

	// ---- click
	bool emptyClick = false;
	if (Markers.TakeClick(emptyClick))
	{
		// Objects are taken one after another to be moved: the camera stays where it is
		if (object && Gizmo.Active() && Gizmo.Mode() != CGizmo::gmSelect)
		{
			Choose(object);
			m_Open = false;
		}
		else if (object)
			Open(object);
	}
	else if (emptyClick)
		m_Open = false;

	// ---- card
	if (m_Open && ImGui::IsKeyPressed(ImGuiKey_Escape) && !ImGui::GetIO().WantTextInput)
		m_Open = false;
	CCustomObject *shown = m_Open && !m_Name.empty() ? Scene->FindObjectByName(m_Name.c_str(), m_Class) : nullptr;
	if (m_Open && (!shown || !shown->Visible() || UI->GetEState() != esEditScene))
		m_Open = false;
	m_Phase = ModernUI::Step(m_Phase, m_Open ? 1.f : 0.f, m_Open ? 11.f : 18.f);
	m_Content = ModernUI::Step(m_Content, m_Open ? 1.f : 0.f, 6.f);
	if (m_Phase <= 0.f)
		return;
	if (shown && int(::GetTickCount() - m_NextUpdate) >= 0)
	{
		m_NextUpdate = ::GetTickCount() + 120;
		Collect(shown);
	}
	if (max.x - min.x < 360.f * dpi || max.y - min.y < 260.f * dpi)
		return;
	if (!DrawCard(shown, min, max))
		m_Open = false;
}
