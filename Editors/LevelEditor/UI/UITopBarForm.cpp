#include "stdafx.h"
#include <unordered_map>
#include <string>
#include <functional>
#include "../../XrEUI/ModernUI.h"
#include "UIStatusBar.h"
#include "UISceneTabBar.h"
#include "UICommandPalette.h"
#include "UIGizmo.h"
#include "../../XrECore/Editor/Workspace.h"

// ------------------------------------------------------------------
//     .
//     (  "Name"  UITopBarForm_ButtonList.h),
//   ,     .
//          .
// ------------------------------------------------------------------
static const char* GetTopBarTooltip(const char* name)
{
	static const std::unordered_map<std::string, const char*> tooltips = {
		{"Undo",       "Undo last action"},
		{"Redo",       "Redo last undone action"},
		{"Zoom",       "Zoom extents (show whole scene)"},
		{"ZoomSel",    "Zoom to selected object"},

		{"Select",     "Selection mode"},
		{"Add",        "Add objects mode"},
		{"Move",       "Move mode"},
		{"Rotate",     "Rotate mode"},
		{"Scale",      "Scale mode"},

		{"X",          "Constrain transform to X axis"},
		{"Y",          "Constrain transform to Y axis"},
		{"Z",          "Constrain transform to Z axis"},
		{"ZX",         "Constrain transform to ZX plane"},

		{"CsLocal",    "Local coordinate system"},
		{"NuScale",    "Non-uniform scale"},
		{"GSnap",      "Snap to grid"},
		{"OSnap",      "Snap to object"},
		{"MoveToSnap", "Move object to snap point"},
		{"NSnap",      "Align to normal"},
		{"VSnap",      "Snap to vertex"},
		{"ASnap",      "Angle snap"},
		{"MSnap",      "Magnet snap"},

		{"CameraP",    "Camera: plane move"},
		{"CameraA",    "Camera: arcball (orbit)"},
		{"CameraF",    "Camera: free fly"},

		{"ViewB1",     "Back view"},
		{"ViewB2",     "Bottom view"},
		{"ViewF",      "Front view"},
		{"ViewL",      "Left view"},
		{"ViewR",      "Right view"},
		{"ViewT",      "Top view"},
		{"ViewX",      "Reset view"},

		{"RunInGame",  "InGame: walk in current scene (F5)"},
	};
	auto it = tooltips.find(name);
	return it != tooltips.end() ? it->second : nullptr;
}

//  ,        
// if (ImGui::IsItemHovered()) if (tip) SetTooltip(...)   .
static void ShowTopBarTooltipIfHovered(const char* name)
{
	if (ImGui::IsItemHovered())
	{
		if (const char* tip = GetTopBarTooltip(name))
		{
			// The current shortcut of the command is a part of the hint
			struct Entry { const char* name; u32 command; int sub; };
			static const Entry entries[] = {
				{"Undo",COMMAND_UNDO,0}, {"Redo",COMMAND_REDO,0}, {"Select",COMMAND_CHANGE_ACTION,0}, {"Add",COMMAND_CHANGE_ACTION,1},
				{"Move",COMMAND_CHANGE_ACTION,2}, {"Rotate",COMMAND_CHANGE_ACTION,3}, {"Scale",COMMAND_CHANGE_ACTION,4},
				{"X",COMMAND_CHANGE_AXIS,0}, {"Y",COMMAND_CHANGE_AXIS,1}, {"Z",COMMAND_CHANGE_AXIS,2}, {"ZX",COMMAND_CHANGE_AXIS,3},
				{"Zoom",COMMAND_ZOOM_EXTENTS,0}, {"ZoomSel",COMMAND_ZOOM_EXTENTS,1} };
			xr_string shortcut;
			for (const Entry& entry : entries)
				if (!strcmp(entry.name, name)) shortcut = CommandShortcutText(entry.command, entry.sub);
			ImGui::BeginTooltip();
			ImGui::TextUnformatted(tip);
			if (!shortcut.empty()) { ImGui::SameLine(0, 12.f); ImGui::TextDisabled("%s", shortcut.c_str()); }
			ImGui::EndTooltip();
		}
	}
}

UITopBarForm::UITopBarForm()
{
    // Textures are no longer needed: toolbar icons are embedded vector paths.
#define ADD_BUTTON_IMAGE_T1(Class, Name)
#define ADD_BUTTON_IMAGE_T2(Class, Name)
#define ADD_BUTTON_IMAGE_S(Name)
#define ADD_BUTTON_IMAGE_D(Name) m_b##Name = false;
#include "UITopBarForm_ButtonList.h"
    RefreshBar();
}

UITopBarForm::~UITopBarForm()
{}

// Buttons sharing a plate. The highlight of the selected one slides.
struct ToolSegment
{
	ImDrawList* draw;
	ImVec2 start;
	float dpi;
	explicit ToolSegment(const char* id) : draw(ImGui::GetWindowDrawList()), start(ImGui::GetCursorScreenPos()), dpi(XrUIManager::GetUIScale())
	{
		ImGui::PushID(id);
		// The plate is under the buttons, its width is known from the last frame
		const float width = ImGui::GetStateStorage()->GetFloat(ImGui::GetID("width"), 0.f);
		const ImGuiStyle& style = ImGui::GetStyle();
		if (width > 0.f)
			draw->AddRectFilled(ImVec2(start.x - 3.f * dpi, start.y - 2.f * dpi), ImVec2(start.x + width + 3.f * dpi, start.y + 30.f * dpi),
				ImGui::GetColorU32(ImGuiCol_FrameBg, 0.55f), style.FrameRounding + 2.f * dpi);
	}
	void Highlight(int selected, const ImVec4& tint)
	{
		ImGuiStorage* storage = ImGui::GetStateStorage();
		const float shown = ModernUI::AnimateState(storage, ImGui::GetID("shown"), selected >= 0, 16.f);
		const ImGuiID key = ImGui::GetID("position");
		float position = storage->GetFloat(key, float(selected < 0 ? 0 : selected));
		if (selected >= 0)
		{
			position = shown < 0.05f ? float(selected) : ModernUI::Step(position, float(selected), 18.f);
			storage->SetFloat(key, position);
		}
		if (shown <= 0.f) return;
		const ImGuiStyle& style = ImGui::GetStyle();
		const float x = start.x + position * 31.f * dpi, rounding = style.FrameRounding < 7.f * dpi ? style.FrameRounding : 7.f * dpi;
		draw->AddRectFilled(ImVec2(x, start.y), ImVec2(x + 28.f * dpi, start.y + 28.f * dpi), ImGui::GetColorU32(ModernUI::Alpha(tint, 0.24f * shown)), rounding);
		draw->AddRect(ImVec2(x + .5f, start.y + .5f), ImVec2(x + 28.f * dpi - .5f, start.y + 28.f * dpi - .5f), ImGui::GetColorU32(ModernUI::Alpha(tint, 0.6f * shown)), rounding);
	}
	void End()
	{
		ImGui::SameLine(0, 0);
		const float spacing = 3.f * dpi;
		ImGui::GetStateStorage()->SetFloat(ImGui::GetID("width"), ImGui::GetCursorScreenPos().x - start.x);
		ImGui::PopID();
		ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x + spacing * 4.f, start.y));
	}
};

void UITopBarForm::Draw()
{
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float dpi = XrUIManager::GetUIScale();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x, viewport->Pos.y + UI->GetMenuBarHeight()));
    ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, XrUIManager::GetToolBarHeight()));
    ImGui::SetNextWindowViewport(viewport->ID);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoSavedSettings;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(11.f * dpi, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(3.f * dpi, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 4.f * dpi);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::Begin("TOOLBAR", nullptr, flags);
    // Small windows retain every command through horizontal scrolling.
    if (ImGui::BeginChild("Tool strip", ImVec2(0,0), false, ImGuiWindowFlags_HorizontalScrollbar))
    {
        ImGui::SetCursorPos(ImVec2(3.f * dpi, floorf((XrUIManager::GetToolBarHeight() - 28.f * dpi) * .5f)));
        RefreshBar();
        const ImVec4 accent = ImGui::GetStyle().Colors[ImGuiCol_CheckMark];
        const ImVec4 red(0.93f, 0.33f, 0.36f, 1.f), green(0.47f, 0.80f, 0.31f, 1.f), blue(0.30f, 0.58f, 0.96f, 1.f);
#define TOOL_SIMPLE(Name) \
        if (ModernUI::ToolButton(#Name)) Click##Name(); \
        ShowTopBarTooltipIfHovered(#Name); ImGui::SameLine();
#define TOOL_MODE(Name, Tint) \
        if (ModernUI::ToolButton(#Name, m_b##Name, nullptr, Tint, true)) Click##Name(); \
        ShowTopBarTooltipIfHovered(#Name); ImGui::SameLine();
#define TOOL_TOGGLE(Name) \
        if (ModernUI::ToolButton(#Name, m_b##Name)) { m_b##Name = !m_b##Name; Click##Name(); } \
        ShowTopBarTooltipIfHovered(#Name); ImGui::SameLine();
        // An editor without a scene (scripts): only history and its own buttons
        CWorkspace *activeWorkspace = Workspaces::Active();
        const bool scene = !activeWorkspace || activeWorkspace->HasViewport();
        // The gizmo replaces old modes and axes: their buttons fold up
        const float oldTarget = Gizmo.Active() ? 0.f : 1.f;
        m_Old = m_Old < 0.f ? oldTarget : ModernUI::Step(m_Old, oldTarget, 13.f);
        const auto folded = [&](float width, const std::function<void()>& content)
        {
            if (m_Old <= 0.f) return;
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImGui::PushClipRect(ImVec2(at.x - 4.f * dpi, at.y - 8.f * dpi), ImVec2(at.x + width * m_Old, at.y + 40.f * dpi), true);
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * m_Old);
            ImGui::BeginDisabled(m_Old < 0.99f);
            content();
            ImGui::EndDisabled();
            ImGui::PopStyleVar();
            ImGui::PopClipRect();
            if (m_Old < 1.f) ImGui::SetCursorScreenPos(ImVec2(at.x + width * m_Old, at.y));
        };
        {
            ToolSegment group("history");
            TOOL_SIMPLE(Undo) TOOL_SIMPLE(Redo)
            group.End();
        }
        if (scene)
        {
            ToolSegment group("action");
            group.Highlight(m_bSelect ? 0 : m_bAdd ? 1 : m_bMove ? 2 : m_bRotate ? 3 : m_bScale ? 4 : -1, accent);
            TOOL_MODE(Select, nullptr) TOOL_MODE(Add, nullptr)
            folded(93.f * dpi, [&]() { TOOL_MODE(Move, nullptr) TOOL_MODE(Rotate, nullptr) TOOL_MODE(Scale, nullptr) });
            group.End();
        }
        if (scene) folded(136.f * dpi, [&]() {
            ToolSegment group("axis");
            group.Highlight(m_bX ? 0 : m_bY ? 1 : m_bZ ? 2 : m_bZX ? 3 : -1, m_bX ? red : m_bY ? green : m_bZ ? blue : accent);
            TOOL_MODE(X, &red) TOOL_MODE(Y, &green) TOOL_MODE(Z, &blue) TOOL_MODE(ZX, nullptr)
            group.End();
        });
        if (scene)
        {
            ToolSegment group("space");
            TOOL_TOGGLE(CsLocal)
            folded(31.f * dpi, [&]() { TOOL_TOGGLE(NuScale) });
            group.End();
        }
        if (scene)
        {
            ToolSegment group("snap");
            TOOL_TOGGLE(GSnap) TOOL_TOGGLE(OSnap) TOOL_TOGGLE(MoveToSnap) TOOL_TOGGLE(NSnap) TOOL_TOGGLE(VSnap) TOOL_TOGGLE(ASnap) TOOL_TOGGLE(MSnap)
            group.End();
        }
        if (scene)
        {
            ToolSegment group("view");
            TOOL_SIMPLE(Zoom) TOOL_SIMPLE(ZoomSel)
            if (ModernUI::ToolButton("Eye")) ImGui::OpenPopup("View presets");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("View presets");
            ImGui::SameLine();
            if (ModernUI::ToolButton("Camera")) ImGui::OpenPopup("Camera modes");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Camera mode");
            ImGui::SameLine();
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.f * dpi, 6.f * dpi));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.f * dpi, 5.f * dpi));
            const float popupY = UI->GetMenuBarHeight() + viewport->Pos.y + XrUIManager::GetToolBarHeight() + 2.f * dpi;
            ImGui::SetNextWindowPos(ImVec2(group.start.x + 62.f * dpi, popupY), ImGuiCond_Appearing);
            if (ImGui::BeginPopup("View presets"))
            {
                if (ImGui::MenuItem("Front")) ClickViewF();
                if (ImGui::MenuItem("Back")) ClickViewB1();
                if (ImGui::MenuItem("Left")) ClickViewL();
                if (ImGui::MenuItem("Right")) ClickViewR();
                if (ImGui::MenuItem("Top")) ClickViewT();
                if (ImGui::MenuItem("Bottom")) ClickViewB2();
                ImGui::Separator();
                if (ImGui::MenuItem("Reset view")) ClickViewX();
                ImGui::EndPopup();
            }
            ImGui::SetNextWindowPos(ImVec2(group.start.x + 93.f * dpi, popupY), ImGuiCond_Appearing);
            if (ImGui::BeginPopup("Camera modes"))
            {
                const ECameraStyle style = EDevice.m_Camera.GetStyle();
                if (ImGui::MenuItem("Plane move", nullptr, style == csPlaneMove)) ClickCameraP();
                if (ImGui::MenuItem("Orbit", nullptr, style == cs3DArcBall)) ClickCameraA();
                if (ImGui::MenuItem("Free fly", nullptr, style == csFreeFly)) ClickCameraF();
                ImGui::EndPopup();
            }
            ImGui::PopStyleVar(2);
            group.End();
        }
#undef TOOL_SIMPLE
#undef TOOL_MODE
#undef TOOL_TOGGLE
        // Another editor of the SDK: its own buttons; the game starts from the level only
        const bool host = Workspaces::HostActive();
        if (host)
        {
            UISceneTabBar::Draw();
            ImGui::SameLine(0.f, 12.f * dpi);
        }
        if (!host)
            if (CWorkspace *workspace = Workspaces::Active())
                workspace->DrawToolbarExtras();
        // ---- right side: search and start of the game
        const float y = ImGui::GetCursorScreenPos().y, playWidth = host ? 78.f * dpi : 0.f, searchWidth = 250.f * dpi;
        const float windowRight = ImGui::GetWindowPos().x + ImGui::GetWindowWidth();
        float x = ImGui::GetCursorScreenPos().x;
        const bool wide = windowRight - x > playWidth + searchWidth + 30.f * dpi;
        if (windowRight - x > playWidth) x = windowRight - playWidth;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImGuiStyle& style = ImGui::GetStyle();
        if (wide)
        {
            const ImVec2 p(x - searchWidth - 10.f * dpi, y), end(p.x + searchWidth, y + 28.f * dpi);
            ImGui::SetCursorScreenPos(p);
            if (ImGui::InvisibleButton("palette", ImVec2(searchWidth, 28.f * dpi))) UICommandPalette::Open();
            const float over = ModernUI::AnimateState(ImGui::GetStateStorage(), ImGui::GetID("palette over"), ImGui::IsItemHovered());
            draw->AddRectFilled(p, end, ImGui::GetColorU32(ModernUI::Mix(style.Colors[ImGuiCol_FrameBg], style.Colors[ImGuiCol_FrameBgHovered], over)), 14.f * dpi);
            draw->AddRect(p, end, ImGui::GetColorU32(ModernUI::Mix(ModernUI::Alpha(style.Colors[ImGuiCol_Border], .7f), ModernUI::Alpha(accent, .6f), over)), 14.f * dpi);
            const float font = ImGui::GetFontSize(), textY = floorf(y + (28.f * dpi - font) * .5f), icon = 15.f * dpi;
            ModernUI::DrawPath(ModernUI::IconPath("Search"), ImVec2(p.x + 11.f * dpi, y + (28.f * dpi - icon) * .5f), icon, ImGui::GetColorU32(ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], accent, over)));
            draw->AddText(ImVec2(p.x + 33.f * dpi, textY), ImGui::GetColorU32(ImGuiCol_TextDisabled), "Search commands");
            const float hint = ImGui::CalcTextSize("Ctrl+Space").x * .85f;
            draw->AddText(ImGui::GetFont(), font * .85f, ImVec2(end.x - hint - 12.f * dpi, textY + font * .08f), ImGui::GetColorU32(ImGuiCol_TextDisabled, .8f), "Ctrl+Space");
        }
        if (host)
        {
            const ImVec2 p(x, y), end(x + playWidth - 3.f * dpi, y + 28.f * dpi);
            ImGui::SetCursorScreenPos(p);
            const bool play = ImGui::InvisibleButton("play", ImVec2(playWidth - 3.f * dpi, 28.f * dpi));
            const float over = ModernUI::AnimateState(ImGui::GetStateStorage(), ImGui::GetID("play over"), ImGui::IsItemHovered());
            const float down = ModernUI::AnimateState(ImGui::GetStateStorage(), ImGui::GetID("play down"), ImGui::IsItemActive(), 26.f);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("InGame: walk in the current scene (F5)");
            const ImVec4 ink = ModernUI::Contrast(accent);
            ImVec4 fill = ModernUI::Mix(accent, ImVec4(1, 1, 1, 1), over * .12f);
            fill = ModernUI::Mix(fill, ImVec4(0, 0, 0, 1), down * .2f);
            if (over > 0.f) draw->AddRect(ImVec2(p.x - 2.f * dpi, p.y - 2.f * dpi), ImVec2(end.x + 2.f * dpi, end.y + 2.f * dpi), ImGui::GetColorU32(ModernUI::Alpha(accent, over * .35f)), 16.f * dpi, 0, 2.f * dpi);
            draw->AddRectFilled(p, end, ImGui::GetColorU32(fill), 14.f * dpi);
            const float cx = p.x + 18.f * dpi + over * 1.5f * dpi, cy = y + 14.f * dpi, r = 5.f * dpi;
            draw->AddTriangleFilled(ImVec2(cx - r * .8f, cy - r), ImVec2(cx + r, cy), ImVec2(cx - r * .8f, cy + r), ImGui::GetColorU32(ink));
            draw->AddText(ImVec2(p.x + 31.f * dpi, floorf(y + (28.f * dpi - ImGui::GetFontSize()) * .5f)), ImGui::GetColorU32(ink), "Play");
            if (play) ClickRunInGame();
        }
    }
    ImGui::EndChild();
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(5);
}
void UITopBarForm::RefreshBar()
{
	{
		m_bSelect = false;
		m_bAdd = false;
		m_bMove = false;
		m_bRotate = false;
		m_bScale = false;

		switch (Tools->GetAction())
		{
		case etaSelect:
			m_bSelect = true;
			break;
		case etaAdd:
			m_bAdd = true;
			break;
		case etaMove:
			m_bMove = true;
			break;
		case etaRotate:
			m_bRotate = true;
			break;
		case etaScale:
			m_bScale = true;
			break;
		default:
			THROW;
		}
	}
	{
		m_bX = false;
		m_bY = false;
		m_bZ = false;
		m_bZX = false;
		// axis
		switch (Tools->GetAxis())
		{
		case etAxisX:
			m_bX = true;
			break;
		case etAxisY:
			m_bY = true;
			break;
		case etAxisZ:
			m_bZ = true;
			break;
		case etAxisZX:
			m_bZX = true;
			break;
		default:
			// Camera/unconstrained axes have no corresponding toolbar toggle.
			break;
		}
	}
	// settings
	m_bCsLocal = Gizmo.Active() ? Gizmo.Orientation() == CGizmo::goLocal : !!Tools->GetSettings(etfCSParent);
	m_bNuScale = Tools->GetSettings(etfNUScale);
	m_bNSnap = Tools->GetSettings(etfNormalAlign);
	m_bGSnap = Tools->GetSettings(etfGSnap);
	m_bOSnap = Tools->GetSettings(etfOSnap);
	m_bMoveToSnap = Tools->GetSettings(etfMTSnap);
	m_bVSnap = Tools->GetSettings(etfVSnap);
	m_bASnap = Tools->GetSettings(etfASnap);
	m_bMSnap = Tools->GetSettings(etfMSnap);
}

void UITopBarForm::ClickUndo()
{
	ExecCommand(COMMAND_UNDO);
}

void UITopBarForm::ClickRedo()
{
	ExecCommand(COMMAND_REDO);
}
void UITopBarForm::ClickZoom()
{
	ExecCommand(COMMAND_ZOOM_EXTENTS, FALSE);
}

void UITopBarForm::ClickRunInGame()
{
    LUI->StartInGame();
}

void UITopBarForm::ClickZoomSel()
{
	ExecCommand(COMMAND_ZOOM_EXTENTS, TRUE);
}
void UITopBarForm::ClickSelect()
{
	ExecCommand(COMMAND_CHANGE_ACTION, etaSelect);
	m_bSelect = true;
	m_bAdd = false;
	m_bMove = false;
	m_bRotate = false;
	m_bScale = false;
}
void UITopBarForm::ClickAdd()
{
	ExecCommand(COMMAND_CHANGE_ACTION, etaAdd);
	m_bSelect = false;
	m_bAdd = true;
	m_bMove = false;
	m_bRotate = false;
	m_bScale = false;
}
void UITopBarForm::ClickMove()
{
	ExecCommand(COMMAND_CHANGE_ACTION, etaMove);
	m_bSelect = false;
	m_bAdd = false;
	m_bMove = true;
	m_bRotate = false;
	m_bScale = false;
}
void UITopBarForm::ClickRotate()
{
	ExecCommand(COMMAND_CHANGE_ACTION, etaRotate);
	m_bSelect = false;
	m_bAdd = false;
	m_bMove = false;
	m_bRotate = true;
	m_bScale = false;
}
void UITopBarForm::ClickScale()
{
	ExecCommand(COMMAND_CHANGE_ACTION, etaScale);
	m_bSelect = false;
	m_bAdd = false;
	m_bMove = false;
	m_bRotate = false;
	m_bScale = true;
}
void UITopBarForm::ClickX()
{
	//  X  ,       Undefined
	ETAxis newAxis = (Tools->GetAxis() == etAxisX) ? etAxisUndefined : etAxisX;
	ExecCommand(COMMAND_CHANGE_AXIS, newAxis);
	RefreshBar(); //    ()
}

void UITopBarForm::ClickY()
{
	ETAxis newAxis = (Tools->GetAxis() == etAxisY) ? etAxisUndefined : etAxisY;
	ExecCommand(COMMAND_CHANGE_AXIS, newAxis);
	RefreshBar();
}

void UITopBarForm::ClickZ()
{
	ETAxis newAxis = (Tools->GetAxis() == etAxisZ) ? etAxisUndefined : etAxisZ;
	ExecCommand(COMMAND_CHANGE_AXIS, newAxis);
	RefreshBar();
}

void UITopBarForm::ClickZX()
{
	ETAxis newAxis = (Tools->GetAxis() == etAxisZX) ? etAxisUndefined : etAxisZX;
	ExecCommand(COMMAND_CHANGE_AXIS, newAxis);
	RefreshBar();
}

void UITopBarForm::ClickCsLocal()
{
	if (Gizmo.Active())
		Gizmo.SetOrientation(m_bCsLocal ? CGizmo::goLocal : CGizmo::goGlobal);
	else
		ExecCommand(COMMAND_SET_SETTINGS, etfCSParent, m_bCsLocal);
}
void UITopBarForm::ClickNuScale() { ExecCommand(COMMAND_SET_SETTINGS, etfNUScale, m_bNuScale); }
void UITopBarForm::ClickGSnap() { ExecCommand(COMMAND_SET_SETTINGS, etfGSnap, m_bGSnap); }
void UITopBarForm::ClickOSnap() { ExecCommand(COMMAND_SET_SETTINGS, etfOSnap, m_bOSnap); }
void UITopBarForm::ClickMoveToSnap() { ExecCommand(COMMAND_SET_SETTINGS, etfMTSnap, m_bMoveToSnap); }
void UITopBarForm::ClickNSnap() { ExecCommand(COMMAND_SET_SETTINGS, etfNormalAlign, m_bNSnap); }
void UITopBarForm::ClickVSnap() { ExecCommand(COMMAND_SET_SETTINGS, etfVSnap, m_bVSnap); }
void UITopBarForm::ClickASnap() { ExecCommand(COMMAND_SET_SETTINGS, etfASnap, m_bASnap); }
void UITopBarForm::ClickMSnap() { ExecCommand(COMMAND_SET_SETTINGS, etfMSnap, m_bMSnap); }

void UITopBarForm::ClickCameraP()
{
	EDevice.m_Camera.SetStyle(csPlaneMove);
	UI->RedrawScene();
}
void UITopBarForm::ClickCameraA()
{
	EDevice.m_Camera.SetStyle(cs3DArcBall);
	UI->RedrawScene();
}
void UITopBarForm::ClickCameraF()
{
	EDevice.m_Camera.SetStyle(csFreeFly);
	UI->RedrawScene();
}

void UITopBarForm::ClickViewB1()
{
	EDevice.m_Camera.ViewBack();
	UI->RedrawScene();
}
void UITopBarForm::ClickViewB2()
{
	EDevice.m_Camera.ViewBottom();
	UI->RedrawScene();
}
void UITopBarForm::ClickViewF()
{
	EDevice.m_Camera.ViewFront();
	UI->RedrawScene();
}
void UITopBarForm::ClickViewL()
{
	EDevice.m_Camera.ViewLeft();
	UI->RedrawScene();
}
void UITopBarForm::ClickViewR()
{
	EDevice.m_Camera.ViewRight();
	UI->RedrawScene();
}
void UITopBarForm::ClickViewT()
{
	EDevice.m_Camera.ViewTop();
	UI->RedrawScene();
}
void UITopBarForm::ClickViewX()
{
	EDevice.m_Camera.ViewReset();
	UI->RedrawScene();
}
