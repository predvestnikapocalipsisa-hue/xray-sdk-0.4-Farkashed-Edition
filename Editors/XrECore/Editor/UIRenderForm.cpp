#include "stdafx.h"
#include "UIRenderForm.h"
#include "ui_main.h"
#include "UI_ToolsCustom.h"
#include "ViewportEffects.h"
#include "EditorMarkers.h"
#include "../XrEUI/ModernUI.h"
#include "../XrEUI/imgui_internal.h"

static void DrawViewportSettings()
{
    CViewportEffects::SSettings &s = ViewportEffects.Settings;
    bool changed = false;
    const float width = 190.f * XrUIManager::GetUIScale();
    auto slider = [&changed, width](const char *label, float &value, float lo, float hi, const char *format = "%.2f") {
        ImGui::SetNextItemWidth(width);
        changed |= ImGui::SliderFloat(label, &value, lo, hi, format, ImGuiSliderFlags_AlwaysClamp);
    };

    const char *limits[] = {"Unlimited", "30", "60", "75", "120", "144", "165", "240"};
    const u32 values[] = {0, 30, 60, 75, 120, 144, 165, 240};
    int current = 0;
    for (int i = 0; i < IM_ARRAYSIZE(values); ++i)
        if (values[i] == UI->GetFrameLimit())
            current = i;
    ImGui::SetNextItemWidth(width);
    if (ImGui::Combo("FPS limit", &current, limits, IM_ARRAYSIZE(limits)))
        UI->SetFrameLimit(values[current]);

    if (Tools->SupportsViewportEffects())
    {
        ImGui::Separator();
        changed |= ImGui::Checkbox("Visual effects", &s.enabled);
        if (!s.enabled)
            ImGui::BeginDisabled();

        changed |= ImGui::Checkbox("Lighting", &s.lighting);
        if (s.lighting)
        {
            slider("Sun direction", s.sunAzimuth, 0.f, 360.f, "%.0f deg");
            slider("Sun height", s.sunElevation, 5.f, 90.f, "%.0f deg");
            slider("Sun", s.sunIntensity, 0.f, 3.f);
            slider("Ambient", s.ambientIntensity, 0.f, 3.f);
            changed |= ImGui::Checkbox("Sky", &s.sky);
            slider("Haze", s.haze, 0.f, 1.f);
            changed |= ImGui::Checkbox("Shadows", &s.shadows);
            if (s.shadows)
                slider("Shadow distance", s.shadowDistance, 30.f, 300.f, "%.0f m");
        }
        ImGui::Separator();
        changed |= ImGui::Checkbox("Ambient occlusion", &s.ambientOcclusion);
        if (s.ambientOcclusion)
        {
            slider("AO radius", s.aoRadius, 0.2f, 4.f, "%.1f m");
            slider("AO intensity", s.aoIntensity, 0.f, 2.f);
        }
        ImGui::Separator();
        slider("Sharpness", s.sharpness, 0.f, 1.f);
        if (s.lighting)
        {
            slider("Exposure", s.exposure, 0.3f, 3.f);
            slider("Contrast", s.contrast, 0.6f, 1.5f);
            slider("Saturation", s.saturation, 0.f, 2.f);
        }
        if (ImGui::Button("Reset to defaults"))
        {
            s.Reset();
            changed = true;
        }
        if (!s.enabled)
            ImGui::EndDisabled();
    }
    if (changed)
    {
        ViewportEffects.InvalidateHistory();
        UI->RedrawScene();
    }
}

// A button of the floating panel: icon and optional text
static bool HudButton(const char *id, const char *icon, const char *text, bool active, const char *tip)
{
	const float dpi = XrUIManager::GetUIScale(), height = 28.f * dpi, iconSize = 17.f * dpi;
	const ImGuiStyle &style = ImGui::GetStyle();
	const float textWidth = text ? ImGui::CalcTextSize(text).x + 6.f * dpi : 0.f;
	const bool pressed = ImGui::InvisibleButton(id, ImVec2(height + textWidth, height));
	const bool hovered = ImGui::IsItemHovered();
	const float over = ModernUI::AnimateState(ImGui::GetStateStorage(), ImGui::GetID(id) ^ 0x51AD9C33u, hovered);
	const float on = ModernUI::AnimateState(ImGui::GetStateStorage(), ImGui::GetID(id) ^ 0x19C7E2D5u, active, 14.f);
	const ImVec2 p = ImGui::GetItemRectMin(), end = ImGui::GetItemRectMax();
	ImDrawList *draw = ImGui::GetWindowDrawList();
	if (over > 0.f)
		draw->AddRectFilled(p, end, ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_ButtonHovered], over)), 7.f * dpi);
	if (on > 0.f)
		draw->AddRectFilled(p, end, ImGui::GetColorU32(ModernUI::Alpha(style.Colors[ImGuiCol_CheckMark], 0.2f * on)), 7.f * dpi);
	const ImVec4 ink = ModernUI::Mix(ModernUI::Mix(ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], 0.6f), style.Colors[ImGuiCol_Text], over), style.Colors[ImGuiCol_CheckMark], on);
	ModernUI::DrawPath(ModernUI::IconPath(icon), ImVec2(p.x + (height - iconSize) * 0.5f, p.y + (height - iconSize) * 0.5f), iconSize, ImGui::GetColorU32(ink), draw);
	if (text)
		draw->AddText(ImVec2(p.x + height - 2.f * dpi, floorf(p.y + (height - ImGui::GetFontSize()) * 0.5f)), ImGui::GetColorU32(ink), text);
	if (hovered && tip)
		ImGui::SetTooltip("%s", tip);
	ImGui::SameLine(0, 2.f * dpi);
	return pressed;
}

bool SViewportHud::Contains(const ImVec2 &p) const
{
	for (int i = 0; i < count; ++i)
		if (p.x >= min[i].x && p.y >= min[i].y && p.x < max[i].x && p.y < max[i].y)
			return true;
	return false;
}

void SViewportHud::Draw(const ImVec2 &origin, const ImVec2 &size, bool busy)
{
	const float dpi = XrUIManager::GetUIScale();
	const ImGuiStyle &style = ImGui::GetStyle();
	count = 0;
	if (size.x < 320.f * dpi || size.y < 200.f * dpi)
		return;
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	ImGui::PushID("viewport hud");
	// Controls step back while the scene is edited
	const bool near_top = mouse.y < origin.y + 90.f * dpi && mouse.y >= origin.y && mouse.x >= origin.x && mouse.x < origin.x + size.x;
	fade = ModernUI::Step(fade, busy ? 0.18f : near_top || ImGui::IsPopupOpen("##viewport_settings") || ImGui::IsPopupOpen("##viewport_quality") ? 1.f : 0.72f, 9.f);
	const float opaque = style.Alpha;
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, style.Alpha * fade);
	ImDrawList *draw = ImGui::GetWindowDrawList();
	draw->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);

	// ---- panel
	const float quality = UI->GetViewportScale();
	const int aaMode = ViewportEffects.Settings.antialiasing;
	const char *qualityName = quality > 1.75f ? "2x" : quality > 1.1f ? "1.5x" :
        aaMode == CViewportEffects::aaTAA ? "TAA" : aaMode == CViewportEffects::aaFXAA ? "FXAA" : "Off";
	const float panelWidth = width > 0.f ? width : 300.f * dpi, panelHeight = 36.f * dpi;
	const ImVec2 p(floorf(origin.x + (size.x - panelWidth) * 0.5f), origin.y + 10.f * dpi), end(p.x + panelWidth, p.y + panelHeight);
	ImVec4 back = style.Colors[ImGuiCol_WindowBg];
	back.w = 0.86f;
	ModernUI::Shadow(draw, p, end, 10.f * dpi, 10.f * dpi, 0.8f);
	draw->AddRectFilled(p, end, ImGui::GetColorU32(back), 10.f * dpi);
	draw->AddRect(p, end, ImGui::GetColorU32(ImGuiCol_Border, 0.8f), 10.f * dpi);
	min[count] = p;
	max[count++] = end;
	ImGui::SetCursorScreenPos(ImVec2(p.x + 4.f * dpi, p.y + 4.f * dpi));
	const auto divider = [&]() {
		const ImVec2 c = ImGui::GetCursorScreenPos();
		draw->AddLine(ImVec2(c.x + 3.f * dpi, c.y + 6.f * dpi), ImVec2(c.x + 3.f * dpi, c.y + 22.f * dpi), ImGui::GetColorU32(ImGuiCol_Border));
		ImGui::SetCursorScreenPos(ImVec2(c.x + 8.f * dpi, c.y));
	};
	const auto fill = [](D3DFILLMODE mode) { EDevice.dwFillMode = mode; UI->RedrawScene(); };
	if (HudButton("solid", "Solid", nullptr, EDevice.dwFillMode == D3DFILL_SOLID && !psDeviceFlags.test(rsEdgedFaces), "Solid"))
	{
		fill(D3DFILL_SOLID);
		psDeviceFlags.set(rsEdgedFaces, FALSE);
	}
	if (HudButton("edges", "cls_object", nullptr, EDevice.dwFillMode == D3DFILL_SOLID && psDeviceFlags.test(rsEdgedFaces), "Solid with edges"))
	{
		fill(D3DFILL_SOLID);
		psDeviceFlags.set(rsEdgedFaces, TRUE);
	}
	if (HudButton("wire", "Wire", nullptr, EDevice.dwFillMode == D3DFILL_WIREFRAME, "Wireframe"))
		fill(D3DFILL_WIREFRAME);
	divider();
	const auto flag = [](const char *id, const char *icon, u32 bit, const char *tip) {
		if (HudButton(id, icon, nullptr, !!psDeviceFlags.test(bit), tip))
		{
			psDeviceFlags.set(bit, !psDeviceFlags.test(bit));
			UI->RedrawScene();
		}
	};
	flag("grid", "Grid", rsDrawGrid, "Grid");
	flag("textures", "Image", rsRenderTextures, "Textures");
	if (Tools->SupportsViewportEffects())
	{
		bool &lighting = ViewportEffects.Settings.enabled;
		if (HudButton("lighting", "Sun", nullptr, lighting, "Lighting and effects"))
		{
			lighting = !lighting;
			UI->RedrawScene();
		}
	}
	flag("realtime", "Motion", rsRenderRealTime, "Real time");
	if (Tools->GizmoSupported() && HudButton("gizmo", "Transform", nullptr, Tools->GizmoEnabled(), "Gizmo"))
		Tools->GizmoEnable(!Tools->GizmoEnabled());
	divider();
	// Lists open under their buttons and do not fade with the panel
	const ImVec2 qualityPos(ImGui::GetCursorScreenPos().x, end.y + 6.f * dpi);
	if (HudButton("quality", "Render", qualityName, quality > 1.1f || aaMode != CViewportEffects::aaOff, "Anti-aliasing"))
		ImGui::OpenPopup("##viewport_quality");
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, opaque);
	ImGui::SetNextWindowPos(qualityPos, ImGuiCond_Appearing);
	if (ImGui::BeginPopup("##viewport_quality"))
	{
        const auto selectAA = [](int mode, float scale) {
            ViewportEffects.Settings.antialiasing = mode;
            ViewportEffects.InvalidateHistory();
            UI->SetViewportScale(scale);
        };
        if (ImGui::MenuItem("Off", nullptr, quality <= 1.1f && aaMode == CViewportEffects::aaOff))
            selectAA(CViewportEffects::aaOff, 1.f);
        if (ImGui::MenuItem("FXAA", nullptr, quality <= 1.1f && aaMode == CViewportEffects::aaFXAA))
            selectAA(CViewportEffects::aaFXAA, 1.f);
        if (ImGui::MenuItem("TAA", nullptr, quality <= 1.1f && aaMode == CViewportEffects::aaTAA, Tools->SupportsTemporalAA()))
            selectAA(CViewportEffects::aaTAA, 1.f);
        if (ImGui::MenuItem("SSAA 1.5x", nullptr, quality > 1.1f && quality <= 1.75f))
            selectAA(CViewportEffects::aaOff, 1.5f);
        if (ImGui::MenuItem("SSAA 2x", nullptr, quality > 1.75f))
            selectAA(CViewportEffects::aaOff, 2.f);
		ImGui::EndPopup();
	}
	ImGui::PopStyleVar();
	ImGui::SameLine(0, 2.f * dpi);
	const ImVec2 settingsPos(ImGui::GetCursorScreenPos().x, end.y + 6.f * dpi);
	if (HudButton("settings", "Settings", nullptr, ImGui::IsPopupOpen("##viewport_settings"), "Visual settings and FPS limit"))
		ImGui::OpenPopup("##viewport_settings");
	width = ImGui::GetCursorScreenPos().x - p.x + 2.f * dpi;
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, opaque);
	ImGui::SetNextWindowPos(settingsPos, ImGuiCond_Appearing);
	if (ImGui::BeginPopup("##viewport_settings"))
	{
		DrawViewportSettings();
		ImGui::EndPopup();
	}
	ImGui::PopStyleVar();

	// ---- orientation
	const float radius = 36.f * dpi;
	// Clear of the tab of the right drawer at the edge
	const ImVec2 center(origin.x + size.x - radius - 44.f * dpi, origin.y + radius + 16.f * dpi);
	min[count] = ImVec2(center.x - radius - 8.f * dpi, center.y - radius - 8.f * dpi);
	max[count] = ImVec2(center.x + radius + 8.f * dpi, center.y + radius + 8.f * dpi);
	const bool over = Contains(mouse) && mouse.x > min[count].x && mouse.y > min[count].y && mouse.x < max[count].x && mouse.y < max[count].y;
	const ImVec2 area = min[count];
	++count;
	gizmo = ModernUI::Step(gizmo, !busy && mouse.x > area.x && mouse.y > area.y && mouse.x < center.x + radius + 8.f * dpi && mouse.y < center.y + radius + 8.f * dpi ? 1.f : 0.f, 12.f);
	(void)over;
	if (gizmo > 0.f)
		draw->AddCircleFilled(center, radius + 6.f * dpi, ImGui::GetColorU32(ImVec4(back.x, back.y, back.z, 0.55f * gizmo)), 48);
	struct SAxis
	{
		Fvector direction;
		const char *name;
		ImVec4 color;
		bool positive;
		void (CUI_Camera::*view)();
		ImVec2 at;
		float depth;
	};
	const ImVec4 red(0.93f, 0.33f, 0.36f, 1.f), green(0.47f, 0.80f, 0.31f, 1.f), blue(0.30f, 0.58f, 0.96f, 1.f);
	SAxis axes[] = {
		{Fvector().set(1, 0, 0), "X", red, true, &CUI_Camera::ViewRight},
		{Fvector().set(-1, 0, 0), "", red, false, &CUI_Camera::ViewLeft},
		{Fvector().set(0, 1, 0), "Y", green, true, &CUI_Camera::ViewTop},
		{Fvector().set(0, -1, 0), "", green, false, &CUI_Camera::ViewBottom},
		{Fvector().set(0, 0, 1), "Z", blue, true, &CUI_Camera::ViewBack},
		{Fvector().set(0, 0, -1), "", blue, false, &CUI_Camera::ViewFront},
	};
	const CUI_Camera &camera = EDevice.m_Camera;
	for (SAxis &axis : axes)
	{
		axis.at = ImVec2(center.x + axis.direction.dotproduct(camera.GetRight()) * radius * 0.82f, center.y - axis.direction.dotproduct(camera.GetNormal()) * radius * 0.82f);
		axis.depth = axis.direction.dotproduct(camera.GetDirection());
	}
	std::sort(std::begin(axes), std::end(axes), [](const SAxis &a, const SAxis &b) { return a.depth > b.depth; });
	for (SAxis &axis : axes)
	{
		const float shade = 0.55f + 0.45f * (0.5f - axis.depth * 0.5f);
		const ImVec4 color = ModernUI::Alpha(axis.color, shade);
		const float r = (axis.positive ? 8.f : 5.5f) * dpi;
		const bool hot = gizmo > 0.f && !busy && ImGui::IsWindowHovered() && (mouse.x - axis.at.x) * (mouse.x - axis.at.x) + (mouse.y - axis.at.y) * (mouse.y - axis.at.y) < (r + 3.f * dpi) * (r + 3.f * dpi);
		ImGui::PushID(int(&axis - axes));
		const float grow = ModernUI::AnimateState(ImGui::GetStateStorage(), ImGui::GetID(axis.positive ? axis.name : axis.view == &CUI_Camera::ViewLeft ? "-x" : axis.view == &CUI_Camera::ViewBottom ? "-y" : "-z"), hot);
		ImGui::PopID();
		if (axis.positive)
			draw->AddLine(center, axis.at, ImGui::GetColorU32(color), 2.f * dpi);
		draw->AddCircleFilled(axis.at, r + grow * 2.f * dpi, ImGui::GetColorU32(axis.positive ? color : ModernUI::Alpha(ModernUI::Mix(back, axis.color, 0.35f + 0.4f * grow), 0.9f)), 24);
		if (!axis.positive)
			draw->AddCircle(axis.at, r + grow * 2.f * dpi, ImGui::GetColorU32(color), 24, 1.4f * dpi);
		else
		{
			const ImVec2 text = ImGui::CalcTextSize(axis.name);
			draw->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.85f, ImVec2(axis.at.x - text.x * 0.425f, axis.at.y - text.y * 0.425f), ImGui::GetColorU32(ImVec4(0.05f, 0.05f, 0.06f, 1.f)), axis.name);
		}
		if (hot)
		{
			ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
				(EDevice.m_Camera.*axis.view)();
		}
	}
	if (Core.DebugMode)
		draw->AddText(ImVec2(origin.x + 10.f * dpi, origin.y + size.y - 10.f * dpi - ImGui::GetFontSize()), ImGui::GetColorU32(ImGuiCol_TextDisabled), "SDK DEBUG");
	ImGui::PopID();
	ImGui::PopStyleVar();
	Tools->DrawViewportControls(*this, origin, ImVec2(origin.x + size.x, origin.y + size.y), busy);
	draw->PopClipRect();
}

// Names of objects: small plates, far ones are smaller and fainter
static void DrawMarkerTexts(ImDrawList *draw, const ImVec2 &origin, const ImVec2 &size)
{
	const xr_vector<CEditorMarkers::SText> &texts = Markers.Texts();
	if (texts.empty())
		return;
	const float dpi = XrUIManager::GetUIScale();
	const ImGuiStyle &style = ImGui::GetStyle();
	const Fmatrix &m = EDevice.mFullTransform;
	xr_vector<const CEditorMarkers::SText *> order;
	for (const CEditorMarkers::SText &text : texts)
		order.push_back(&text);
	std::sort(order.begin(), order.end(), [](const CEditorMarkers::SText *a, const CEditorMarkers::SText *b) { return a->distance > b->distance; });
	draw->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
	for (const CEditorMarkers::SText *text : order)
	{
		const Fvector &p = text->position;
		const float w = p.x * m._14 + p.y * m._24 + p.z * m._34 + m._44;
		if (w < 0.1f)
			continue;
		const float x = (p.x * m._11 + p.y * m._21 + p.z * m._31 + m._41) / w, y = (p.x * m._12 + p.y * m._22 + p.z * m._32 + m._42) / w;
		if (_abs(x) > 1.2f || _abs(y) > 1.2f)
			continue;
		const float near_ = clampr(1.f - (text->distance - 12.f) / 110.f, 0.f, 1.f);
		const float alpha = 0.30f + 0.70f * near_, font = ImGui::GetFontSize() * (0.72f + 0.18f * near_);
		const xr_string utf8 = XrUIManager::ConvertCP1251ToUTF8(text->text.c_str());
		const ImVec2 extent = ImGui::GetFont()->CalcTextSizeA(font, FLT_MAX, 0.f, utf8.c_str());
		const ImVec2 at(floorf(origin.x + (x * 0.5f + 0.5f) * size.x - extent.x * 0.5f), floorf(origin.y + (0.5f - y * 0.5f) * size.y + 5.f * dpi));
		const ImVec2 a(at.x - 6.f * dpi, at.y - 2.f * dpi), b(at.x + extent.x + 6.f * dpi, at.y + extent.y + 2.f * dpi);
		ImVec4 back = style.Colors[ImGuiCol_WindowBg];
		back.w = 0.78f * alpha;
		draw->AddRectFilled(a, b, ImGui::GetColorU32(back), 5.f * dpi);
		draw->AddText(ImGui::GetFont(), font, at, ImGui::GetColorU32(ImVec4(color_get_R(text->color) / 255.f, color_get_G(text->color) / 255.f, color_get_B(text->color) / 255.f, alpha * color_get_A(text->color) / 255.f)), utf8.c_str());
	}
	draw->PopClipRect();
}

UIRenderForm::UIRenderForm()
{
	m_mouse_position.set(0, 0);
	m_mouse_down = false;
	m_mouse_move = false;
	m_shiftstate_down = false;
}

UIRenderForm::~UIRenderForm()
{
}

void UIRenderForm::Draw()
{

	// The scene takes the whole panel, controls float over it
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
	if (m_FillWorkspace)
	{
		// The workspace is the place between the toolbars and the status bar
		if (ImGuiWindow *workspace = ImGui::FindWindowByName("Master DockSpace"))
		{
			ImGui::SetNextWindowPos(workspace->Pos);
			ImGui::SetNextWindowSize(workspace->Size);
		}
		ImGui::SetNextWindowDockID(0);
		flags |= ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
			ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoSavedSettings;
	}
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, m_FillWorkspace ? ImVec2(0.f, 0.f) : ImVec2(1.f, 1.f));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, m_FillWorkspace ? 0.f : ImGui::GetStyle().WindowRounding);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, m_FillWorkspace ? 0.f : ImGui::GetStyle().WindowBorderSize);
	const bool visible = ImGui::Begin("Render", nullptr, flags);
	ImGui::PopStyleVar(3);
	// Filling the workspace, the scene is always behind every panel and drawer
	if (m_FillWorkspace)
		ImGui::BringWindowToDisplayBack(ImGui::GetCurrentWindow());
	if (!visible || !UI || !UI->RT->pSurface)
	{
		if (UI && m_mouse_down)
			UI->MouseRelease(ssNone, m_mouse_position.x, m_mouse_position.y);
		m_mouse_down = false;
		m_mouse_move = false;
		m_shiftstate_down = false;
		ImGui::End();
		return;
	}
	if (UI && UI->RT->pSurface)
	{
		int ShiftState = ssNone;

		if (ImGui::GetIO().KeyShift)
			ShiftState |= ssShift;
		if (ImGui::GetIO().KeyCtrl)
			ShiftState |= ssCtrl;
		if (ImGui::GetIO().KeyAlt)
			ShiftState |= ssAlt;

		if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
			ShiftState |= ssLeft;
		if (ImGui::IsMouseDown(ImGuiMouseButton_Right))
			ShiftState |= ssRight;
		if (ImGui::IsMouseDown(ImGuiMouseButton_Middle))
			ShiftState |= ssMiddle;
		// VERIFY(!(ShiftState & ssLeft && ShiftState & ssRight));
		ImDrawList *draw_list = ImGui::GetWindowDrawList();
		ImVec2 canvas_pos = ImGui::GetCursorScreenPos();
		ImVec2 canvas_size = ImGui::GetContentRegionAvail();
		ImVec2 mouse_pos = ImGui::GetIO().MousePos;
		if (mouse_pos.x < canvas_pos.x)
		{
			mouse_pos.x = canvas_pos.x;
		}
		if (mouse_pos.y < canvas_pos.y)
		{
			mouse_pos.y = canvas_pos.y;
		}

		if (mouse_pos.x > canvas_pos.x + canvas_size.x)
		{
			mouse_pos.x = canvas_pos.x + canvas_size.x;
		}
		if (mouse_pos.y > canvas_pos.y + canvas_size.y)
		{
			mouse_pos.y = canvas_pos.y + canvas_size.y;
		}

		if (canvas_size.x < 32.0f)
			canvas_size.x = 32.0f;
		if (canvas_size.y < 32.0f)
			canvas_size.y = 32.0f;
		UI->RTSize.set(canvas_size.x, canvas_size.y);
		// Floating controls are under the cursor: the scene must not take the mouse from them
		const bool over_hud = !m_mouse_down && m_Hud.Contains(ImGui::GetIO().MousePos);
		if (over_hud)
			ImGui::Dummy(canvas_size);
		else
			ImGui::InvisibleButton("canvas", canvas_size,
				ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
		const bool cursor_in_zone = !over_hud && ImGui::IsItemHovered() && !ImGui::GetIO().AppFocusLost;

		// Handles of the gizmo are the first to get the mouse
		const bool gizmo = Tools->GizmoUpdate(canvas_pos, ImVec2(canvas_pos.x + canvas_size.x, canvas_pos.y + canvas_size.y), cursor_in_zone && !m_mouse_down);
		const bool gizmo_dragged = Tools->GizmoDragging();
		if (gizmo && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			ImGui::SetWindowFocus();
		// The right button cancels the drag, its menu must not open after that
		m_block_menu = gizmo_dragged || (m_block_menu && (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseReleased(ImGuiMouseButton_Right)));

		// Markers of objects are buttons while objects are selected
		const bool markers_enabled = cursor_in_zone && !gizmo && !m_mouse_down && !(ShiftState & (ssShift | ssCtrl | ssAlt | ssRight | ssMiddle)) &&
			Tools->GetAction() == etaSelect && UI->GetEState() == esEditScene;
		const bool marker_hovered = Markers.UpdateHover(Fvector2().set(canvas_pos.x, canvas_pos.y), Fvector2().set(canvas_pos.x + canvas_size.x, canvas_pos.y + canvas_size.y),
			Fvector2().set(ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y), markers_enabled, ImGui::IsMouseClicked(ImGuiMouseButton_Left));
		if (marker_hovered)
			ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

		bool curent_shiftstate_down = m_shiftstate_down;
		const bool buttons_down = (ShiftState & (ssLeft | ssRight | ssMiddle)) != 0;
		const bool mouse_clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
			ImGui::IsMouseClicked(ImGuiMouseButton_Right) || ImGui::IsMouseClicked(ImGuiMouseButton_Middle);
		const bool focused = ImGui::IsWindowFocused() && !ImGui::GetIO().AppFocusLost;

		// Finish captured drags even when the pointer leaves the canvas or focus is lost.
		if (m_mouse_down && (!buttons_down || !focused ||
			(EDevice.m_Camera.IsMoving() && EDevice.m_Camera.MoveEnd(TShiftState(ShiftState)))))
		{
			UI->MouseRelease(focused ? TShiftState(ShiftState) : ssNone,
				mouse_pos.x - canvas_pos.x, mouse_pos.y - canvas_pos.y);
			m_mouse_down = false;
			m_mouse_move = false;
			m_shiftstate_down = false;
		}
		else if (!m_mouse_down && mouse_clicked && cursor_in_zone && !marker_hovered && !m_block_menu &&
			!(gizmo && ImGui::IsMouseClicked(ImGuiMouseButton_Left)))
		{
			ImGui::SetWindowFocus();
			UI->MousePress(TShiftState(ShiftState), mouse_pos.x - canvas_pos.x, mouse_pos.y - canvas_pos.y);
			m_mouse_down = true;
			m_shiftstate_down = (ShiftState & (ssShift | ssCtrl | ssAlt | ssMiddle)) != 0;
		}
		else if (m_mouse_down && focused)
		{
			UI->MouseMove(TShiftState(ShiftState), mouse_pos.x - canvas_pos.x, mouse_pos.y - canvas_pos.y);
			m_mouse_move = true;
			m_shiftstate_down = m_shiftstate_down || (ShiftState & (ssShift | ssCtrl | ssAlt | ssMiddle));
		}

		if (cursor_in_zone && !gizmo_dragged && (!m_mouse_down || EDevice.m_Camera.IsMoving()))
			EDevice.m_Camera.Zoom(ImGui::GetIO().MouseWheel);

		m_mouse_position.set(mouse_pos.x - canvas_pos.x, mouse_pos.y - canvas_pos.y);

		if (!m_OnContextMenu.empty() && !curent_shiftstate_down && !m_block_menu)
		{
			if (over_hud ? ImGui::BeginPopup("Menu") : ImGui::BeginPopupContextItem("Menu"))
			{
				m_OnContextMenu();
				ImGui::EndPopup();
			}
		}

		draw_list->AddImage(UI->RT->pSurface, canvas_pos, ImVec2(canvas_pos.x + canvas_size.x, canvas_pos.y + canvas_size.y));
		XrUIManager::SetGlassAmbient(canvas_pos.x, canvas_pos.y, canvas_pos.x + canvas_size.x, canvas_pos.y + canvas_size.y);

		static void* sdk_overlay_texture = nullptr;
        static bool overlayAttempted = false;
		if (!sdk_overlay_texture && !overlayAttempted)
		{
            overlayAttempted = true;
			u32 mem = 0;
			sdk_overlay_texture = RImplementation.texture_load("ui\\ui_sdk_overlay", mem);
		}

		if (sdk_overlay_texture)
		{
			const float overlay_aspect = 256.f / 256.f;
			const float margin = 12.f; // Чуть уменьшил отступ от края

			// Уменьшаем размер рамки на экране
			const float overlay_width = 40.f;
			const float overlay_height = overlay_width / overlay_aspect; // Вычислится автоматически

			const ImVec2 overlay_size = { overlay_width, overlay_height };
			const ImVec2 overlay_pos =
			{
				canvas_pos.x + canvas_size.x - m_Insets[2] - overlay_size.x - margin,
				canvas_pos.y + canvas_size.y - m_Insets[3] - overlay_size.y - margin
			};

			draw_list->AddImage((ImTextureID)sdk_overlay_texture, overlay_pos,
				ImVec2(overlay_pos.x + overlay_size.x, overlay_pos.y + overlay_size.y),
				ImVec2(0.f, 0.f), ImVec2(1.f, 1.f), IM_COL32(255, 255, 255, 185));
		}
		DrawMarkerTexts(draw_list, canvas_pos, canvas_size);
		Tools->GizmoDraw(draw_list);
		// The controls of the view keep out of the panels over the scene
		const ImVec2 safe_pos(canvas_pos.x + m_Insets[0], canvas_pos.y + m_Insets[1]);
		const ImVec2 safe_size(_max(1.f, canvas_size.x - m_Insets[0] - m_Insets[2]), _max(1.f, canvas_size.y - m_Insets[1] - m_Insets[3]));
		m_Hud.Draw(safe_pos, safe_size, m_mouse_down || gizmo_dragged);
	}
	ImGui::End();
}
