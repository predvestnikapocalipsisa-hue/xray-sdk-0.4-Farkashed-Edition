#include "stdafx.h"
#include "UIGizmo.h"
#include "UIStatusBar.h"
#include "../../XrECore/Editor/UIRenderForm.h"
#include "../../XrEUI/ModernUI.h"
#include "../../XrEUI/imgui_internal.h"
#include "../Entry/WayPoint/WayPoint.h"
#include "../Entry/Group/GroupObject.h"
#include "../../XrECore/Editor/Workspace.h"

CGizmo Gizmo;

extern void SetTransformInProgress(bool on);

// The tools of another editor of the SDK (Actor, Particle): their own target instead of the scene
static IGizmoTarget *External()
{
	return Workspaces::HostActive() || !Tools ? nullptr : Tools->GizmoTarget();
}

// The service for the other editors
static bool ServiceEnabled() { return Gizmo.Enabled(); }
static void ServiceEnable(bool on) { Gizmo.Enable(on); }
static bool ServiceUpdate(const ImVec2 &min, const ImVec2 &max, bool hovered) { return Gizmo.Update(min, max, hovered); }
static bool ServiceDragging() { return Gizmo.Dragging(); }
static void ServiceDraw(ImDrawList *draw) { Gizmo.Draw(draw); }
static void ServiceShelf(SViewportHud &hud, const ImVec2 &min, const ImVec2 &max, bool busy) { Gizmo.DrawShelf(hud, min, max, busy); }
static struct SGizmoServiceInstaller
{
	SGizmoServiceInstaller()
	{
		GizmoService.enabled = ServiceEnabled;
		GizmoService.enable = ServiceEnable;
		GizmoService.update = ServiceUpdate;
		GizmoService.dragging = ServiceDragging;
		GizmoService.draw = ServiceDraw;
		GizmoService.shelf = ServiceShelf;
	}
} GizmoServiceInstaller;

static const ImVec4 AxisColors[3] = {ImVec4(0.96f, 0.31f, 0.36f, 1.f), ImVec4(0.49f, 0.84f, 0.29f, 1.f), ImVec4(0.27f, 0.57f, 0.99f, 1.f)};
static const char *AxisNames[3] = {"X", "Y", "Z"}, *AxisTitles[3] = {"X ", "Y ", "Z "};
static const float RingOuter = 1.22f;  // ring of the view
static const float DiscRadius = 0.13f; // in the middle
static const float ConeLength = 0.24f;
static const float CubeHalf = 0.058f;

// ---------------------------------------------------------------- vectors

static Fvector Turned(const Fvector &v, const Fvector &k, float angle)
{
	Fvector cross, r;
	cross.crossproduct(k, v);
	const float c = _cos(angle), s = _sin(angle), d = k.dotproduct(v) * (1.f - c);
	r.set(v.x * c + cross.x * s + k.x * d, v.y * c + cross.y * s + k.y * d, v.z * c + cross.z * s + k.z * d);
	return r;
}

// Angle which turns a into b around k, both are perpendicular to it
static float AngleBetween(const Fvector &a, const Fvector &b, const Fvector &k)
{
	Fvector cross;
	cross.crossproduct(a, b);
	return atan2f(cross.dotproduct(k), a.dotproduct(b));
}

static float Wrap(float angle)
{
	while (angle > PI)
		angle -= PI_MUL_2;
	while (angle < -PI)
		angle += PI_MUL_2;
	return angle;
}

static Fvector ToWorld(const Fvector (&axis)[3], const Fvector &v)
{
	Fvector r;
	r.mul(axis[0], v.x);
	r.mad(axis[1], v.y);
	r.mad(axis[2], v.z);
	return r;
}

static Fvector ToLocal(const Fvector (&axis)[3], const Fvector &v)
{
	return Fvector().set(axis[0].dotproduct(v), axis[1].dotproduct(v), axis[2].dotproduct(v));
}

static void Identity(Fvector (&axis)[3])
{
	axis[0].set(1, 0, 0);
	axis[1].set(0, 1, 0);
	axis[2].set(0, 0, 1);
}

static void FromAngles(Fvector (&axis)[3], const Fvector &angles)
{
	Fmatrix m;
	m.setXYZi(-angles.x, -angles.y, -angles.z);
	axis[0].set(m.i);
	axis[1].set(m.j);
	axis[2].set(m.k);
}

// Out of two equal triples of angles the one which is closer to the old angles
static Fvector ToAngles(const Fvector (&axis)[3], const Fvector &old)
{
	Fmatrix m;
	m.identity();
	m.i.set(axis[0]);
	m.j.set(axis[1]);
	m.k.set(axis[2]);
	Fvector a, b;
	m.getXYZ(a);
	b.set(PI - a.x, a.y + PI, a.z + PI);
	const auto near_ = [&old](Fvector &v) {
		float *value = &v.x;
		const float *to = &old.x;
		float sum = 0.f;
		for (int i = 0; i < 3; ++i)
		{
			const float difference = Wrap(value[i] - to[i]);
			value[i] = to[i] + difference;
			sum += _abs(difference);
		}
		return sum;
	};
	const float da = near_(a), db = near_(b);
	return db < da - 0.001f ? b : a;
}

static float Distance(const ImVec2 &a, const ImVec2 &b)
{
	return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y));
}

static float Distance(const ImVec2 &p, const ImVec2 &a, const ImVec2 &b)
{
	return Distance(p, ImLineClosestPoint(a, b, p));
}

static float Cross(const ImVec2 &o, const ImVec2 &a, const ImVec2 &b)
{
	return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

static int Hull(ImVec2 *points, int count, ImVec2 *out)
{
	std::sort(points, points + count, [](const ImVec2 &a, const ImVec2 &b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
	int n = 0;
	for (int i = 0; i < count; ++i)
	{
		while (n >= 2 && Cross(out[n - 2], out[n - 1], points[i]) <= 0.f)
			--n;
		out[n++] = points[i];
	}
	for (int i = count - 2, lower = n + 1; i >= 0; --i)
	{
		while (n >= lower && Cross(out[n - 2], out[n - 1], points[i]) <= 0.f)
			--n;
		out[n++] = points[i];
	}
	return n - 1;
}

static ImU32 Pack(const ImVec4 &color, float alpha)
{
	return ImGui::ColorConvertFloat4ToU32(ImVec4(color.x, color.y, color.z, color.w * clampr(alpha, 0.f, 1.f)));
}

// ---------------------------------------------------------------- state

bool CGizmo::Active() const
{
	if (!Workspaces::HostActive())
		return m_Enabled && External() != nullptr;
	if (!m_Enabled || LUI->IsInGame() || UI->GetEState() != esEditScene || g_scene_physics.Simulating())
		return false;
	const ObjClassID cls = LTools->CurrentClassID();
	if (cls == OBJCLASS_DUMMY || cls == OBJCLASS_PORTAL || cls == OBJCLASS_SECTOR)
		return false;
	return Scene->GetOTool(cls) != nullptr;
}

LPCSTR CGizmo::ModeName(EMode mode)
{
	static const char *names[] = {"Select", "Move", "Rotate", "Scale", "Transform"};
	return names[mode];
}

void CGizmo::Enable(bool on)
{
	if (on == m_Enabled)
		return;
	if (Dragging())
		End(true);
	m_Enabled = on;
	UI->RedrawScene();
	ExecCommand(COMMAND_REFRESH_UI_BAR);
}

void CGizmo::SetMode(EMode mode)
{
	if (Dragging())
		return;
	m_Mode = mode;
	if (Tools->GetAction() != etaSelect)
		Tools->SetAction(etaSelect);
	UI->RedrawScene();
}

void CGizmo::SetOrientation(EOrientation orientation)
{
	if (!Dragging())
		m_Orientation = orientation;
	UI->RedrawScene();
}

void CGizmo::Load(CInifile *I)
{
	m_Enabled = R_BOOL_SAFE("gizmo", "enabled", true);
	u32 value = R_U32_SAFE("gizmo", "mode", u32(gmMove));
	m_Mode = value < gmCount ? EMode(value) : gmMove;
	value = R_U32_SAFE("gizmo", "orientation", u32(goGlobal));
	m_Orientation = value < goCount ? EOrientation(value) : goGlobal;
	value = R_U32_SAFE("gizmo", "pivot", u32(gpMedian));
	m_Pivot = value < gpCount ? EPivot(value) : gpMedian;
}

void CGizmo::Save(CInifile *I)
{
	I->w_bool("gizmo", "enabled", m_Enabled);
	I->w_u32("gizmo", "mode", m_Mode);
	I->w_u32("gizmo", "orientation", m_Orientation);
	I->w_u32("gizmo", "pivot", m_Pivot);
}

// ---------------------------------------------------------------- selection

bool CGizmo::Collect(xr_vector<STarget> &targets, bool children) const
{
	targets.clear();
	if (IGizmoTarget *target = External())
	{
		STarget t;
		Fmatrix rotation;
		if (!target->GizmoGet(t.position, rotation, t.scale))
			return false;
		t.object = nullptr;
		t.point = nullptr;
		t.parent = -1;
		t.rotation.set(0, 0, 0);
		t.basis.axis[0].set(rotation.i);
		t.basis.axis[1].set(rotation.j);
		t.basis.axis[2].set(rotation.k);
		t.factor.set(1, 1, 1);
		targets.push_back(t);
		return true;
	}
	if (Workspaces::HostActive() == false)
		return false;
	ESceneCustomOTool *tool = Scene->GetOTool(LTools->CurrentClassID());
	if (!tool || !tool->IsEditable() || !tool->IsVisible())
		return false;
	const auto add = [&targets](CCustomObject *object, int parent) {
		STarget t;
		t.object = object;
		t.point = nullptr;
		t.parent = parent;
		t.position.set(object->GetPosition());
		t.rotation.set(object->GetRotation());
		t.scale.set(object->GetScale());
		FromAngles(t.basis.axis, t.rotation);
		t.factor.set(1, 1, 1);
		targets.push_back(t);
		return int(targets.size()) - 1;
	};
	const auto points = [&targets](CWayObject *way, int parent, bool selected) {
		for (CWayPoint *point : way->GetWayPoints())
		{
			if (selected && !point->IsSelected())
				continue;
			STarget t;
			t.object = way;
			t.point = point;
			t.parent = parent;
			t.position.set(point->GetPosition());
			t.rotation.set(0, 0, 0);
			t.scale.set(1, 1, 1);
			Identity(t.basis.axis);
			t.factor.set(1, 1, 1);
			targets.push_back(t);
		}
	};
	for (CCustomObject *object : tool->GetObjects())
	{
		if (!object->Selected() || !object->Visible())
			continue;
		if (!object->Editable())
		{
			targets.clear();
			return false;
		}
		if (object->FClassID == OBJCLASS_WAY)
		{
			points(static_cast<CWayObject *>(object), -1, IsPointMode());
			continue;
		}
		const int index = add(object, -1);
		if (children && object->FClassID == OBJCLASS_GROUP)
		{
			ObjectList list;
			static_cast<CGroupObject *>(object)->GetObjects(list);
			for (CCustomObject *child : list)
				if (child->FClassID == OBJCLASS_WAY)
					points(static_cast<CWayObject *>(child), index, false);
				else
					add(child, index);
		}
	}
	return !targets.empty();
}

bool CGizmo::Frame(const xr_vector<STarget> &targets, Fvector &pivot, SBasis &basis) const
{
	const STarget *active = nullptr;
	ESceneCustomOTool *tool = External() ? nullptr : Scene->GetOTool(LTools->CurrentClassID());
	const CCustomObject *last = tool ? tool->LastSelected() : nullptr;
	pivot.set(0, 0, 0);
	int count = 0;
	for (const STarget &t : targets)
	{
		if (t.parent >= 0)
			continue;
		if (!active || t.object == last)
			active = &t;
		pivot.add(t.position);
		++count;
	}
	if (!active)
		return false;
	pivot.div(float(count));
	if (m_Pivot == gpActive && !active->point)
		pivot.set(active->position);
	Identity(basis.axis);
	// A single object is scaled along its own axes, there are no others for it
	const bool local = m_Orientation == goLocal || (m_Mode == gmScale && count == 1);
	if (local && !active->point)
		basis = active->basis;
	else if (m_Orientation == goView)
	{
		basis.axis[0].set(EDevice.m_Camera.GetRight());
		basis.axis[1].set(EDevice.m_Camera.GetNormal());
		basis.axis[2].set(EDevice.m_Camera.GetDirection());
	}
	return true;
}

// ---------------------------------------------------------------- projection

bool CGizmo::Project(const Fvector &p, ImVec2 &out) const
{
	const Fmatrix &m = EDevice.mFullTransform;
	const float w = p.x * m._14 + p.y * m._24 + p.z * m._34 + m._44;
	if (w < 0.05f)
		return false;
	out.x = m_Min.x + ((p.x * m._11 + p.y * m._21 + p.z * m._31 + m._41) / w * 0.5f + 0.5f) * (m_Max.x - m_Min.x);
	out.y = m_Min.y + (0.5f - (p.x * m._12 + p.y * m._22 + p.z * m._32 + m._42) / w * 0.5f) * (m_Max.y - m_Min.y);
	return true;
}

void CGizmo::Ray(const ImVec2 &mouse, Fvector &start, Fvector &direction) const
{
	const CUI_Camera &camera = EDevice.m_Camera;
	const float x = ((mouse.x - m_Min.x) / (m_Max.x - m_Min.x) * 2.f - 1.f) / EDevice.mProject._11;
	const float y = (1.f - (mouse.y - m_Min.y) / (m_Max.y - m_Min.y) * 2.f) / EDevice.mProject._22;
	start.set(camera.GetPosition());
	direction.set(camera.GetDirection());
	direction.mad(camera.GetRight(), x);
	direction.mad(camera.GetNormal(), y);
	direction.normalize();
}

bool CGizmo::OnPlane(const ImVec2 &mouse, const Fvector &normal, Fvector &out) const
{
	Fvector start, direction, to;
	Ray(mouse, start, direction);
	const float d = normal.dotproduct(direction);
	if (_abs(d) < 0.02f)
		return false;
	to.sub(m_StartPosition, start);
	const float t = normal.dotproduct(to) / d;
	// Beyond the horizon
	if (t < 0.f || t > 5000.f)
		return false;
	out.mad(start, direction, t);
	return true;
}

// Place on the axis which is the closest to the cursor
float CGizmo::OnAxis(const ImVec2 &mouse, const Fvector &axis) const
{
	Fvector start, direction, w;
	Ray(mouse, start, direction);
	w.sub(m_StartPosition, start);
	const float b = axis.dotproduct(direction), d = axis.dotproduct(w), e = direction.dotproduct(w), denominator = 1.f - b * b;
	if (denominator < 0.0005f)
		return 0.f;
	return clampr((b * e - d) / denominator, -5000.f, 5000.f);
}

Fvector CGizmo::At(const Fvector &direction, float distance) const
{
	Fvector p;
	p.mad(m_Position, direction, distance * m_Unit);
	return p;
}

float CGizmo::AxisFade(int axis) const
{
	Fvector view;
	view.sub(m_Position, EDevice.m_Camera.GetPosition());
	view.normalize_safe();
	return clampr((0.985f - _abs(view.dotproduct(m_Basis.axis[axis]))) / 0.05f, 0.f, 1.f);
}

float CGizmo::PlaneFade(int axis) const
{
	Fvector view;
	view.sub(m_Position, EDevice.m_Camera.GetPosition());
	view.normalize_safe();
	return clampr((_abs(view.dotproduct(m_Basis.axis[axis])) - 0.12f) / 0.14f, 0.f, 1.f);
}

void CGizmo::Plane(int axis, ImVec2 out[4], bool &visible) const
{
	const Fvector &u = m_Basis.axis[(axis + 1) % 3], &v = m_Basis.axis[(axis + 2) % 3];
	const float half = m_Mode == gmTransform ? 0.075f : 0.105f;
	static const float corners[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
	visible = true;
	for (int i = 0; i < 4; ++i)
	{
		Fvector p = At(u, m_PlaneAt + corners[i][0] * half);
		p.mad(v, (m_PlaneAt + corners[i][1] * half) * m_Unit);
		visible = Project(p, out[i]) && visible;
	}
	if (visible && Cross(out[0], out[1], out[2]) < 0.f)
		std::swap(out[1], out[3]);
}

Fvector CGizmo::RingNormal(EHandle handle) const
{
	if (handle >= hRotateX && handle <= hRotateZ)
		return m_Basis.axis[handle - hRotateX];
	Fvector view;
	view.sub(Dragging() ? m_StartPosition : m_Position, EDevice.m_Camera.GetPosition());
	view.normalize_safe();
	return view;
}

void CGizmo::Ring(const Fvector &normal, float radius, xr_vector<Fvector> &points) const
{
	points.resize(96);
	Fvector u, v;
	u.set(_abs(normal.y) < 0.9f ? Fvector().set(0, 1, 0) : Fvector().set(1, 0, 0));
	v.crossproduct(normal, u);
	v.normalize_safe();
	u.crossproduct(v, normal);
	for (size_t i = 0; i < points.size(); ++i)
	{
		const float angle = PI_MUL_2 * float(i) / float(points.size());
		points[i].mad(m_Position, u, _cos(angle) * radius * m_Unit);
		points[i].mad(v, _sin(angle) * radius * m_Unit);
	}
}

// ---------------------------------------------------------------- picking

CGizmo::EHandle CGizmo::Pick(const ImVec2 &mouse) const
{
	ImVec2 center;
	if (!m_Visible || m_Show < 0.5f || !Project(m_Position, center))
		return hNone;
	const float dpi = XrUIManager::GetUIScale(), reach = 7.f * dpi;
	const bool moves = m_Mode == gmMove || m_Mode == gmTransform, rotates = m_Mode == gmRotate || m_Mode == gmTransform;
	const bool scales = m_Mode == gmScale || m_Mode == gmTransform;
	const float fromCenter = Distance(mouse, center);
	if (fromCenter > m_Radius * 1.75f)
		return hNone;
	if (moves && fromCenter < m_Radius * DiscRadius + 3.f * dpi)
		return hMoveView;
	if (m_Mode == gmScale && fromCenter < m_Radius * DiscRadius + 3.f * dpi)
		return hScaleAll;

	EHandle best = hNone;
	float nearest = reach;
	const auto offer = [&](EHandle handle, float distance) {
		// The hovered handle does not slip away
		if (handle == m_Hover)
			distance -= 2.f * dpi;
		if (distance < nearest)
		{
			nearest = distance;
			best = handle;
		}
	};
	// ---- ends of axes
	for (int i = 0; i < 3; ++i)
	{
		if (AxisFade(i) < 0.35f)
			continue;
		ImVec2 a, b;
		if (moves && Project(At(m_Basis.axis[i], m_MoveTip), a) && Project(At(m_Basis.axis[i], m_MoveTip + ConeLength), b))
			offer(EHandle(hMoveX + i), Distance(mouse, a, b) - 4.f * dpi);
		if (scales && Project(At(m_Basis.axis[i], m_ScaleTip), a))
			offer(EHandle(hScaleX + i), Distance(mouse, a) - 5.f * dpi);
	}
	if (best != hNone)
		return best;
	// ---- planes
	if (moves || scales)
		for (int i = 0; i < 3; ++i)
		{
			if (PlaneFade(i) < 0.35f)
				continue;
			ImVec2 p[4];
			bool visible;
			Plane(i, p, visible);
			if (!visible)
				continue;
			bool inside = true;
			for (int k = 0; k < 4; ++k)
				inside = inside && Cross(p[k], p[(k + 1) % 4], mouse) >= 0.f;
			if (inside)
				return EHandle((moves ? hMovePlaneX : hScalePlaneX) + i);
		}
	// ---- lines and rings
	for (int i = 0; i < 3; ++i)
	{
		if (AxisFade(i) < 0.35f)
			continue;
		ImVec2 a, b;
		if (moves && Project(At(m_Basis.axis[i], m_MoveFrom), a) && Project(At(m_Basis.axis[i], m_MoveTip), b))
			offer(EHandle(hMoveX + i), Distance(mouse, a, b));
		if (scales && Project(At(m_Basis.axis[i], 0.16f), a) && Project(At(m_Basis.axis[i], m_ScaleTip), b))
			offer(EHandle(hScaleX + i), Distance(mouse, a, b));
	}
	if (rotates)
	{
		xr_vector<Fvector> points;
		Fvector eye;
		eye.sub(EDevice.m_Camera.GetPosition(), m_Position);
		eye.normalize_safe();
		for (int i = 0; i < 3; ++i)
		{
			Ring(m_Basis.axis[i], m_RingRadius, points);
			for (size_t k = 0; k < points.size(); ++k)
			{
				const Fvector &p = points[k], &q = points[(k + 1) % points.size()];
				// The far half is behind the near one
				if (Fvector().sub(p, m_Position).dotproduct(eye) < -0.02f * m_Unit)
					continue;
				ImVec2 a, b;
				if (Project(p, a) && Project(q, b))
					offer(EHandle(hRotateX + i), Distance(mouse, a, b));
			}
		}
		offer(hRotateView, _abs(fromCenter - m_Radius * RingOuter * m_RingRadius));
		if (best == hNone && m_Mode == gmRotate && fromCenter < m_Radius * m_RingRadius)
			return hRotateFree;
	}
	if (m_Mode == gmScale)
		offer(hScaleAll, _abs(fromCenter - m_Radius * RingOuter));
	return best;
}

// ---------------------------------------------------------------- dragging

void CGizmo::Begin(EHandle handle, const ImVec2 &mouse)
{
	if (!Collect(m_Targets, true))
		return;
	m_Drag = handle;
	m_StartMouse = m_Mouse = m_LastMouse = mouse;
	m_StartPosition.set(m_Position);
	m_LastAngle = m_RawAngle = 0.f;
	m_Moved = false;
	m_Offset.set(0, 0, 0);
	m_Amount.set(0, 0, 0);
	m_Angle = 0.f;
	m_Factor.set(1, 1, 1);
	Identity(m_Turn.axis);
	if (handle >= hRotateX && handle <= hRotateView)
	{
		// Place of the ring under the cursor
		const Fvector normal = RingNormal(handle);
		xr_vector<Fvector> points;
		Ring(normal, handle == hRotateView ? m_RingRadius * RingOuter : m_RingRadius, points);
		float nearest = flt_max;
		Fvector eye;
		eye.sub(EDevice.m_Camera.GetPosition(), m_Position);
		for (const Fvector &p : points)
		{
			ImVec2 a;
			if (!Project(p, a))
				continue;
			float distance = Distance(mouse, a);
			if (handle != hRotateView && Fvector().sub(p, m_Position).dotproduct(eye) < 0.f)
				distance += 20.f;
			if (distance < nearest)
			{
				nearest = distance;
				m_Grab.sub(p, m_Position);
			}
		}
		m_Grab.normalize_safe();
	}
	SetTransformInProgress(true);
}

void CGizmo::SwitchAxis(int axis, bool plane)
{
	const EHandle old = m_Drag;
	const auto choose = [&](EHandle single, EHandle pair, EHandle free) {
		const EHandle wanted = EHandle((plane && pair != hNone ? pair : single) + axis);
		m_Drag = wanted == old ? free : wanted;
	};
	if (old <= hMoveView)
		choose(hMoveX, hMovePlaneX, hMoveView);
	else if (old <= hRotateFree)
	{
		choose(hRotateX, hNone, hRotateView);
		Fvector point;
		const Fvector normal = RingNormal(m_Drag);
		m_Grab.set(_abs(normal.y) < 0.9f ? Fvector().set(0, 1, 0) : Fvector().set(1, 0, 0));
		if (OnPlane(m_StartMouse, normal, point))
			m_Grab.sub(point, m_StartPosition);
		m_Grab.mad(normal, -normal.dotproduct(m_Grab));
		m_Grab.normalize_safe();
		m_LastAngle = m_RawAngle = 0.f;
	}
	else
		choose(hScaleX, hScalePlaneX, hScaleAll);
}

void CGizmo::Drag()
{
	const ImGuiIO &io = ImGui::GetIO();
	const float fine = io.KeyShift ? Tools->m_ShiftFineFactor : 1.f, dpi = XrUIManager::GetUIScale();
	m_Mouse.x += (io.MousePos.x - m_LastMouse.x) * fine;
	m_Mouse.y += (io.MousePos.y - m_LastMouse.y) * fine;
	m_LastMouse = io.MousePos;
	if (!m_Moved && Distance(m_Mouse, m_StartMouse) < 2.f * dpi * fine)
		return;
	m_Moved = true;
	m_Offset.set(0, 0, 0);
	m_Amount.set(0, 0, 0);
	m_Angle = 0.f;
	m_Factor.set(1, 1, 1);
	Identity(m_Turn.axis);
	const auto snapped = [](float value, float step) { return step > EPS ? floorf(value / step + 0.5f) * step : value; };

	if (m_Drag <= hMoveView)
	{
		if (m_Drag <= hMoveZ)
		{
			const int i = m_Drag - hMoveX;
			(&m_Amount.x)[i] = OnAxis(m_Mouse, m_Basis.axis[i]) - OnAxis(m_StartMouse, m_Basis.axis[i]);
		}
		else
		{
			const Fvector normal = m_Drag == hMoveView ? EDevice.m_Camera.GetDirection() : m_Basis.axis[m_Drag - hMovePlaneX];
			Fvector from, to;
			if (!OnPlane(m_StartMouse, normal, from) || !OnPlane(m_Mouse, normal, to))
				return;
			m_Amount = ToLocal(m_Basis.axis, to.sub(from));
			if (m_Drag != hMoveView)
				(&m_Amount.x)[m_Drag - hMovePlaneX] = 0.f;
		}
		if (Tools->GetSettings(etfMSnap) || io.KeyCtrl)
		{
			const float step = Tools->m_MoveSnap * fine;
			m_Amount.set(snapped(m_Amount.x, step), snapped(m_Amount.y, step), snapped(m_Amount.z, step));
		}
		m_Offset = ToWorld(m_Basis.axis, m_Amount);
	}
	else if (m_Drag == hRotateFree)
	{
		// The near side of the ball follows the cursor
		Fvector eye, move, axis;
		eye.sub(EDevice.m_Camera.GetPosition(), m_StartPosition);
		eye.normalize_safe();
		const ImVec2 delta(m_Mouse.x - m_StartMouse.x, m_Mouse.y - m_StartMouse.y);
		move.mul(EDevice.m_Camera.GetRight(), delta.x);
		move.mad(EDevice.m_Camera.GetNormal(), -delta.y);
		axis.crossproduct(eye, move);
		axis.normalize_safe();
		m_Angle = sqrtf(delta.x * delta.x + delta.y * delta.y) / m_Radius;
		for (Fvector &v : m_Turn.axis)
			v = Turned(v, axis, m_Angle);
	}
	else if (m_Drag <= hRotateView)
	{
		const Fvector normal = RingNormal(m_Drag);
		Fvector view, point;
		view.sub(m_StartPosition, EDevice.m_Camera.GetPosition());
		view.normalize_safe();
		if (_abs(view.dotproduct(normal)) > 0.15f && OnPlane(m_Mouse, normal, point))
		{
			Fvector from;
			if (!OnPlane(m_StartMouse, normal, from))
				from.add(m_StartPosition, m_Grab);
			from.sub(m_StartPosition);
			point.sub(m_StartPosition);
			const float raw = AngleBetween(from, point, normal);
			m_RawAngle += Wrap(raw - m_LastAngle);
			m_LastAngle = raw;
		}
		else
		{
			// The ring is seen from its edge: the mouse goes along the tangent
			Fvector tangent;
			tangent.crossproduct(normal, m_Grab);
			ImVec2 a, b;
			if (Project(At(m_Grab, 1.f), a) && Project(Fvector().mad(At(m_Grab, 1.f), tangent, 0.2f * m_Unit), b))
			{
				const float length = _max(Distance(a, b), 0.01f);
				m_RawAngle = ((m_Mouse.x - m_StartMouse.x) * (b.x - a.x) + (m_Mouse.y - m_StartMouse.y) * (b.y - a.y)) / length / (m_Radius * m_RingRadius);
			}
		}
		m_Angle = m_RawAngle;
		if (Tools->GetSettings(etfASnap) || io.KeyCtrl)
			m_Angle = snapped(m_Angle, (io.KeyCtrl ? Tools->m_CtrlRotateSnapAngle : Tools->m_RotateSnapAngle) * fine);
		for (Fvector &v : m_Turn.axis)
			v = Turned(v, normal, m_Angle);
	}
	else
	{
		float factor = 1.f;
		if (m_Drag == hScaleAll || m_Drag >= hScalePlaneX)
		{
			ImVec2 center;
			if (!Project(m_StartPosition, center))
				return;
			const float from = Distance(m_StartMouse, center);
			if (from > m_Radius * 0.3f)
				factor = Distance(m_Mouse, center) / from;
			else
				factor = 1.f + ((m_Mouse.x - m_StartMouse.x) - (m_Mouse.y - m_StartMouse.y)) / (m_Radius * 1.2f);
		}
		else
		{
			const Fvector &axis = m_Basis.axis[m_Drag - hScaleX];
			const float from = OnAxis(m_StartMouse, axis), to = OnAxis(m_Mouse, axis);
			factor = from > 0.15f * m_Unit ? to / from : 1.f + (to - from) / m_Unit;
		}
		if (io.KeyCtrl)
			factor = snapped(factor, 0.1f * fine);
		factor = _max(factor, 0.01f);
		for (int i = 0; i < 3; ++i)
		{
			const bool affected = m_Drag == hScaleAll || (m_Drag >= hScalePlaneX ? m_Drag - hScalePlaneX != i : m_Drag - hScaleX == i);
			if (affected)
				(&m_Factor.x)[i] = factor;
		}
	}
	Apply();
}

void CGizmo::Apply()
{
	const bool rotates = m_Drag >= hRotateX && m_Drag <= hRotateFree, scales = m_Drag >= hScaleX;
	const bool single = m_Drag >= hMoveX && m_Drag <= hMoveZ;
	// Objects lie on the surface under them, only a move straight up is free
	IGizmoTarget *external = External();
	const bool surface = !external && m_Drag <= hMoveView && m_Moved && Tools->GetSettings(etfMTSnap) && !(single && _abs(m_Basis.axis[m_Drag - hMoveX].y) > 0.9f);
	if (surface)
		for (STarget &t : m_Targets)
			t.object->m_RT_Flags.set(CCustomObject::flRT_Visible, FALSE);

	for (STarget &t : m_Targets)
	{
		if (t.parent >= 0)
		{
			// A part of the group follows it
			const STarget &group = m_Targets[t.parent];
			Fvector to;
			to.sub(t.position, group.position);
			Fvector local = ToLocal(group.basis.axis, to);
			local.mul(group.factor);
			t.newPosition.add(group.newPosition, ToWorld(group.newBasis.axis, local));
			for (int i = 0; i < 3; ++i)
				t.newBasis.axis[i] = ToWorld(group.newBasis.axis, ToLocal(group.basis.axis, t.basis.axis[i]));
			for (int i = 0; i < 3; ++i)
			{
				Fvector axis = ToLocal(group.basis.axis, t.basis.axis[i]);
				axis.mul(group.factor);
				(&t.factor.x)[i] = axis.magnitude();
			}
			continue;
		}
		t.newPosition.set(t.position);
		t.newBasis = t.basis;
		t.factor.set(1, 1, 1);
		const Fvector pivot = m_Pivot == gpIndividual && !t.point ? t.position : m_StartPosition;
		Fvector to;
		to.sub(t.position, pivot);
		if (rotates)
		{
			t.newPosition.add(pivot, ToWorld(m_Turn.axis, to));
			for (int i = 0; i < 3; ++i)
				t.newBasis.axis[i] = ToWorld(m_Turn.axis, t.basis.axis[i]);
		}
		else if (scales)
		{
			Fvector local = ToLocal(m_Basis.axis, to);
			local.mul(m_Factor);
			t.newPosition.add(pivot, ToWorld(m_Basis.axis, local));
			// Objects have no shear: every own axis takes its part of the scale
			for (int i = 0; i < 3; ++i)
			{
				Fvector axis = ToLocal(m_Basis.axis, t.basis.axis[i]);
				axis.mul(m_Factor);
				(&t.factor.x)[i] = axis.magnitude();
			}
		}
		else if (surface && !t.point)
		{
			Fmatrix m;
			m.identity();
			m.i.set(t.basis.axis[0]);
			m.j.set(t.basis.axis[1]);
			m.k.set(t.basis.axis[2]);
			Fvector rotation = t.rotation;
			CCustomObject::SnapMove(t.newPosition, rotation, m, m_Offset);
			FromAngles(t.newBasis.axis, rotation);
		}
		else
			t.newPosition.add(m_Offset);
	}

	if (surface)
		for (STarget &t : m_Targets)
			t.object->m_RT_Flags.set(CCustomObject::flRT_Visible, TRUE);

	for (STarget &t : m_Targets)
	{
		if (external)
		{
			const bool start = !m_Moved;
			Fmatrix rotation;
			rotation.identity();
			const SBasis &basis = start ? t.basis : t.newBasis;
			rotation.i.set(basis.axis[0]);
			rotation.j.set(basis.axis[1]);
			rotation.k.set(basis.axis[2]);
			Fvector scale = t.scale;
			if (!start)
			{
				scale.mul(t.factor);
				scale.set(_max(scale.x, EPS), _max(scale.y, EPS), _max(scale.z, EPS));
			}
			external->GizmoSet(start ? t.position : t.newPosition, rotation, scale);
			continue;
		}
		if (t.point)
		{
			t.point->MoveTo(m_Moved ? t.newPosition : t.position);
			static_cast<CWayObject *>(t.object)->OnPointsMoved();
			continue;
		}
		const bool start = !m_Moved;
		if (rotates || surface || t.parent >= 0 || start)
			t.object->SetRotation(start ? t.rotation : ToAngles(t.newBasis.axis, t.rotation));
		if (scales || start)
		{
			Fvector scale = t.scale;
			scale.mul(t.factor);
			scale.set(_max(scale.x, EPS), _max(scale.y, EPS), _max(scale.z, EPS));
			t.object->SetScale(start ? t.scale : scale);
		}
		t.object->SetPosition(start ? t.position : t.newPosition);
		t.object->UpdateTransform();
	}
	UI->UpdateScene();
	UI->RedrawScene();
}

void CGizmo::End(bool commit)
{
	const bool moved = m_Moved;
	if (!commit && moved)
	{
		m_Offset.set(0, 0, 0);
		m_Amount.set(0, 0, 0);
		m_Angle = 0.f;
		m_Factor.set(1, 1, 1);
		Identity(m_Turn.axis);
		m_Moved = false;
		Apply();
	}
	m_Drag = hNone;
	m_Targets.clear();
	SetTransformInProgress(false);
	if (moved)
	{
		if (commit)
		{
			if (IGizmoTarget *target = External())
				target->GizmoCommit();
			else
				Scene->UndoSave();
		}
		ExecCommand(COMMAND_UPDATE_PROPERTIES);
		ExecCommand(COMMAND_UPDATE_CAPTION);
	}
	UI->RedrawScene();
}

bool CGizmo::Update(const ImVec2 &min, const ImVec2 &max, bool hovered)
{
	const ImGuiIO &io = ImGui::GetIO();
	const float dpi = XrUIManager::GetUIScale();
	m_Min = min;
	m_Max = max;
	m_Radius = 86.f * dpi;
	if (_min(max.x - min.x, max.y - min.y) < 420.f * dpi)
		m_Radius = _max(40.f * dpi, _min(max.x - min.x, max.y - min.y) * 0.2f);

	// Old modes have no buttons while the gizmo is on
	const bool active = Active();
	if (active && Tools->GetAction() >= etaMove)
		SetMode(Tools->GetAction() == etaMove ? gmMove : Tools->GetAction() == etaRotate ? gmRotate : gmScale);

	const bool works = active && m_Mode != gmSelect && Tools->GetAction() == etaSelect;
	xr_vector<STarget> targets;
	bool found = works && Collect(targets, false);
	if (Dragging())
	{
		// Objects could be deleted or selected by something else
		size_t own = 0, same = 0;
		for (const STarget &t : m_Targets)
			if (t.parent < 0)
			{
				if (own < targets.size() && targets[own].object == t.object && targets[own].point == t.point)
					++same;
				++own;
			}
		if (!found || own != targets.size() || same != own)
		{
			m_Drag = hNone;
			m_Targets.clear();
			SetTransformInProgress(false);
		}
	}
	const void *signature = found ? (targets[0].point ? (const void *)targets[0].point : targets[0].object ? (const void *)targets[0].object : (const void *)External()) : nullptr;
	if (!Dragging() && found && (signature != m_Signature || int(targets.size()) != m_SignatureCount) && m_Show > 0.f)
		m_Show = _min(m_Show, 0.55f);
	m_Signature = signature;
	m_SignatureCount = int(targets.size());

	if (Dragging())
	{
		if (io.AppFocusLost || !ImGui::IsMouseDown(ImGuiMouseButton_Left))
			End(true);
		else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsMouseClicked(ImGuiMouseButton_Right))
			End(false);
		else
		{
			for (int i = 0; i < 3; ++i)
				if (ImGui::IsKeyPressed(ImGuiKey(ImGuiKey_X + i), false))
					SwitchAxis(i, io.KeyShift);
			Drag();
			if (m_Drag <= hMoveView)
			{
				// With snapping to a surface the object is not where the mouse is
				Fvector pivot;
				SBasis unused;
				Collect(targets, false);
				if (Frame(targets, pivot, unused))
					m_Position.set(pivot);
			}
		}
	}
	else if (found)
		found = Frame(targets, m_Position, m_Basis);

	// ---- size on the screen does not depend on the distance
	const Fmatrix &m = EDevice.mFullTransform;
	const float w = m_Position.x * m._14 + m_Position.y * m._24 + m_Position.z * m._34 + m._44;
	if (w > 0.05f)
		m_Unit = m_Radius * w / (EDevice.mProject._22 * (max.y - min.y) * 0.5f);
	m_Visible = found && w > 0.1f;

	// ---- animation
	m_Show = ModernUI::Step(m_Show, m_Visible ? 1.f : 0.f, m_Visible ? 14.f : 22.f);
	const float show = works ? 1.f : 0.f;
	m_MoveAlpha = ModernUI::Step(m_MoveAlpha, m_Mode == gmMove || m_Mode == gmTransform ? show : 0.f, 14.f);
	m_RotateAlpha = ModernUI::Step(m_RotateAlpha, m_Mode == gmRotate || m_Mode == gmTransform ? show : 0.f, 14.f);
	m_ScaleAlpha = ModernUI::Step(m_ScaleAlpha, m_Mode == gmScale || m_Mode == gmTransform ? show : 0.f, 14.f);
	const bool all = m_Mode == gmTransform;
	m_MoveFrom = ModernUI::Step(m_MoveFrom, all ? 1.02f : 0.17f, 14.f);
	m_MoveTip = ModernUI::Step(m_MoveTip, all ? 1.2f : m_Mode == gmMove ? 1.f : 0.6f, 14.f);
	m_ScaleTip = ModernUI::Step(m_ScaleTip, all ? 0.62f : m_Mode == gmScale ? 1.05f : 0.5f, 14.f);
	m_RingRadius = ModernUI::Step(m_RingRadius, all ? 0.9f : m_Mode == gmRotate ? 1.f : 0.7f, 14.f);
	m_PlaneAt = ModernUI::Step(m_PlaneAt, all ? 0.34f : 0.5f, 14.f);
	m_DragPhase = ModernUI::Step(m_DragPhase, Dragging() ? 1.f : 0.f, 16.f);

	// ---- mouse
	if (!Dragging())
	{
		const bool free = !io.KeyShift && !io.KeyAlt && !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle);
		m_Hover = hovered && m_Visible && free ? Pick(io.MousePos) : hNone;
		if (m_Hover != hNone && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			Begin(m_Hover, io.MousePos);
	}
	const EHandle lit = Dragging() ? m_Drag : m_Hover;
	for (int i = 0; i < hCount; ++i)
		m_Hot[i] = ModernUI::Step(m_Hot[i], i != hNone && i == lit ? 1.f : 0.f, 20.f);
	if (Dragging())
		ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
	else if (m_Hover != hNone)
		ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
	return lit != hNone;
}

// ---------------------------------------------------------------- drawing

float CGizmo::HandleAlpha(EHandle handle) const
{
	float alpha = m_Show;
	if (handle <= hMoveView)
		alpha *= m_MoveAlpha;
	else if (handle <= hRotateFree)
		alpha *= m_RotateAlpha;
	else
		alpha *= m_ScaleAlpha;
	// The others step back while one is dragged
	return alpha * (1.f - m_DragPhase * (handle == m_Drag || (!Dragging() && m_Hot[handle] > 0.5f) ? 0.f : 0.88f));
}

ImU32 CGizmo::Color(EHandle handle, float alpha) const
{
	ImVec4 color(0.95f, 0.95f, 0.97f, 1.f);
	if (handle <= hMoveZ)
		color = AxisColors[handle - hMoveX];
	else if (handle <= hMovePlaneZ)
		color = AxisColors[handle - hMovePlaneX];
	else if (handle >= hRotateX && handle <= hRotateZ)
		color = AxisColors[handle - hRotateX];
	else if (handle >= hScaleX && handle <= hScaleZ)
		color = AxisColors[handle - hScaleX];
	else if (handle >= hScalePlaneX && handle <= hScalePlaneZ)
		color = AxisColors[handle - hScalePlaneX];
	return Pack(ModernUI::Mix(color, ImVec4(1, 1, 1, 1), 0.45f * Hot(handle)), alpha);
}

void CGizmo::DrawLine3(ImDrawList *draw, const Fvector &a, const Fvector &b, ImU32 color, float width) const
{
	ImVec2 p, q;
	if (!Project(a, p) || !Project(b, q))
		return;
	// A dark edge keeps the line readable on bright surfaces
	draw->AddLine(p, q, IM_COL32(0, 0, 0, ((color >> IM_COL32_A_SHIFT) & 255) * 90 / 255), width + 2.f);
	draw->AddLine(p, q, color, width);
}

void CGizmo::DrawCone(ImDrawList *draw, const Fvector &base, const Fvector &tip, float radius, ImU32 color, ImU32 shade) const
{
	Fvector direction, u, v;
	direction.sub(tip, base);
	direction.normalize_safe();
	u.set(_abs(direction.y) < 0.9f ? Fvector().set(0, 1, 0) : Fvector().set(1, 0, 0));
	v.crossproduct(direction, u);
	v.normalize_safe();
	u.crossproduct(v, direction);
	const int segments = 28;
	ImVec2 points[segments + 1], ring[segments], hull[segments * 2 + 4];
	for (int i = 0; i < segments; ++i)
	{
		const float angle = PI_MUL_2 * float(i) / float(segments);
		Fvector p;
		p.mad(base, u, _cos(angle) * radius);
		p.mad(v, _sin(angle) * radius);
		if (!Project(p, points[i]))
			return;
		ring[i] = points[i];
	}
	if (!Project(tip, points[segments]))
		return;
	const ImVec2 top = points[segments];
	int count = Hull(points, segments + 1, hull);
	if (count < 3)
		return;
	draw->AddConvexPolyFilled(hull, count, color);
	// The side turned away from the light
	ImVec2 middle;
	if (Project(base, middle))
	{
		ImVec2 side[segments + 2];
		int n = 0;
		const float turn = top.y < middle.y || _abs(top.y - middle.y) < _abs(top.x - middle.x) * 0.2f ? 1.f : -1.f;
		for (int i = 0; i < segments; ++i)
			if (Cross(top, middle, ring[i]) * turn <= 0.f)
				side[n++] = ring[i];
		side[n++] = top;
		side[n++] = middle;
		const int edge = Hull(side, n, hull);
		if (edge >= 3)
			draw->AddConvexPolyFilled(hull, edge, (shade & ~IM_COL32_A_MASK) | ((((shade >> IM_COL32_A_SHIFT) & 255) / 3) << IM_COL32_A_SHIFT));
	}
	Fvector eye;
	eye.sub(EDevice.m_Camera.GetPosition(), base);
	if (eye.dotproduct(direction) < 0.f)
	{
		count = Hull(ring, segments, hull);
		if (count >= 3)
			draw->AddConvexPolyFilled(hull, count, shade);
	}
}

void CGizmo::DrawCube(ImDrawList *draw, const Fvector &center, float half, const ImVec4 &color, float alpha) const
{
	Fvector light;
	light.set(0.35f, 0.85f, -0.4f);
	light.normalize();
	for (int face = 0; face < 6; ++face)
	{
		const int axis = face / 2;
		Fvector normal = m_Basis.axis[axis];
		if (face & 1)
			normal.mul(-1.f);
		Fvector middle, to;
		middle.mad(center, normal, half);
		to.sub(EDevice.m_Camera.GetPosition(), middle);
		if (to.dotproduct(normal) <= 0.f)
			continue;
		const Fvector &u = m_Basis.axis[(axis + 1) % 3], &v = m_Basis.axis[(axis + 2) % 3];
		static const float corners[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
		ImVec2 p[4];
		for (int i = 0; i < 4; ++i)
		{
			Fvector q;
			q.mad(middle, u, corners[i][0] * half);
			q.mad(v, corners[i][1] * half);
			if (!Project(q, p[i]))
				return;
		}
		if (Cross(p[0], p[1], p[2]) < 0.f)
			std::swap(p[1], p[3]);
		const float shade = 0.72f + 0.28f * _max(-0.6f, normal.dotproduct(light));
		draw->AddConvexPolyFilled(p, 4, Pack(ImVec4(color.x * shade, color.y * shade, color.z * shade, 1.f), alpha));
	}
}

// Lines of constraints, the old place, the turned sector
void CGizmo::DrawGuides(ImDrawList *draw)
{
	if (m_DragPhase <= 0.f || !Dragging())
		return;
	const float dpi = XrUIManager::GetUIScale(), alpha = m_DragPhase * m_Show;
	const auto endless = [&](int axis, float strength) {
		// Clipped by the near plane
		const Fmatrix &m = EDevice.mFullTransform;
		Fvector a, b;
		a.mad(m_StartPosition, m_Basis.axis[axis], -2000.f);
		b.mad(m_StartPosition, m_Basis.axis[axis], 2000.f);
		const auto depth = [&m](const Fvector &p) { return p.x * m._14 + p.y * m._24 + p.z * m._34 + m._44; };
		const float da = depth(a), db = depth(b), limit = 0.1f;
		if (da < limit && db < limit)
			return;
		if (da < limit)
			a.lerp(Fvector(a), b, (limit - da) / (db - da));
		else if (db < limit)
			b.lerp(Fvector(b), a, (limit - db) / (da - db));
		ImVec2 p, q;
		if (Project(a, p) && Project(b, q))
			draw->AddLine(p, q, Pack(AxisColors[axis], 0.55f * strength * alpha), 1.4f * dpi);
	};
	if (m_Drag <= hMoveZ)
		endless(m_Drag - hMoveX, 1.f);
	else if (m_Drag <= hMovePlaneZ || (m_Drag >= hScalePlaneX && m_Drag <= hScalePlaneZ))
	{
		const int normal = m_Drag <= hMovePlaneZ ? m_Drag - hMovePlaneX : m_Drag - hScalePlaneX;
		endless((normal + 1) % 3, 1.f);
		endless((normal + 2) % 3, 1.f);
	}
	else if (m_Drag >= hRotateX && m_Drag <= hRotateZ)
		endless(m_Drag - hRotateX, 0.8f);
	else if (m_Drag >= hScaleX && m_Drag <= hScaleZ)
		endless(m_Drag - hScaleX, 1.f);

	ImVec2 from, to;
	if (m_Drag <= hMoveView && m_Moved && Project(m_StartPosition, from) && Project(m_Position, to))
	{
		// Dashes from the old place to the new one
		const float length = Distance(from, to), dash = 6.f * dpi;
		const ImU32 ink = Pack(ImVec4(1, 1, 1, 1), 0.75f * alpha);
		if (length > 2.f && length < 6000.f)
			for (float t = 0.f; t < length; t += dash * 1.8f)
			{
				const float e = _min(t + dash, length);
				draw->AddLine(ImVec2(from.x + (to.x - from.x) * t / length, from.y + (to.y - from.y) * t / length),
					ImVec2(from.x + (to.x - from.x) * e / length, from.y + (to.y - from.y) * e / length), ink, 1.4f * dpi);
			}
		draw->AddCircleFilled(from, 4.5f * dpi, IM_COL32(0, 0, 0, int(110 * alpha)), 20);
		draw->AddCircle(from, 4.5f * dpi, ink, 20, 1.6f * dpi);
	}
	if (m_Drag >= hRotateX && m_Drag <= hRotateView)
	{
		const Fvector normal = RingNormal(m_Drag);
		const float radius = m_Drag == hRotateView ? m_RingRadius * RingOuter : m_RingRadius;
		ImVec2 center;
		if (!Project(m_Position, center))
			return;
		// Turns over a full circle overlay each other
		const float angle = m_Angle;
		const float shown = _abs(angle) > PI_MUL_2 ? fmodf(angle, PI_MUL_2) : angle;
		const int segments = _max(2, int(_abs(shown) / 0.07f));
		const ImDrawListFlags flags = draw->Flags;
		draw->Flags &= ~ImDrawListFlags_AntiAliasedFill;
		const auto sector = [&](float total, int count, ImU32 color) {
			ImVec2 old;
			bool valid = Project(At(m_Grab, radius), old);
			for (int i = 1; i <= count; ++i)
			{
				ImVec2 next;
				const bool ok = Project(At(Turned(m_Grab, normal, total * float(i) / float(count)), radius), next);
				if (ok && valid)
					draw->AddTriangleFilled(center, old, next, color);
				old = next;
				valid = ok;
			}
		};
		if (_abs(angle) > PI_MUL_2)
			sector(PI_MUL_2, 90, Color(m_Drag, 0.16f * alpha));
		sector(shown, segments, Color(m_Drag, 0.24f * alpha));
		draw->Flags = flags;
		// Marks of snapping
		const bool ctrl = ImGui::GetIO().KeyCtrl;
		const float step = ctrl ? Tools->m_CtrlRotateSnapAngle : Tools->m_RotateSnapAngle;
		if ((ctrl || Tools->GetSettings(etfASnap)) && step > deg2rad(0.9f))
		{
			const int count = int(PI_MUL_2 / step + 0.5f);
			for (int i = 0; i < count; ++i)
			{
				const float a = step * float(i), quarter = a / deg2rad(45.f);
				const bool big = _abs(quarter - floorf(quarter + 0.5f)) < 0.01f;
				const Fvector d = Turned(m_Grab, normal, a);
				ImVec2 p, q;
				if (Project(At(d, radius), p) && Project(At(d, radius * (big ? 0.9f : 0.95f)), q))
					draw->AddLine(p, q, Color(m_Drag, (big ? 0.9f : 0.5f) * alpha), 1.2f * dpi);
			}
		}
		const Fvector now = Turned(m_Grab, normal, angle);
		DrawLine3(draw, m_Position, At(m_Grab, radius), Color(m_Drag, 0.55f * alpha), 1.4f * dpi);
		DrawLine3(draw, m_Position, At(now, radius), Color(m_Drag, alpha), 2.2f * dpi);
		if (Project(At(now, radius), to))
			draw->AddCircleFilled(to, 4.f * dpi, Color(m_Drag, alpha), 20);
	}
}

// What has been done by the drag
void CGizmo::DrawReadout(ImDrawList *draw)
{
	ImVec2 center;
	if (m_DragPhase <= 0.02f || !Dragging() || !Project(m_Position, center))
		return;
	struct SPart
	{
		string64 text;
		ImVec4 color;
	};
	SPart parts[4];
	int count = 0;
	const ImGuiStyle &style = ImGui::GetStyle();
	const auto add = [&](const ImVec4 &color) -> char * {
		parts[count].color = color;
		return parts[count++].text;
	};
	const ImVec4 ink = style.Colors[ImGuiCol_Text];
	const size_t size = sizeof(string64);
	if (m_Drag <= hMoveView)
	{
		for (int i = 0; i < 3; ++i)
		{
			const bool shown = m_Drag <= hMoveZ ? m_Drag - hMoveX == i : m_Drag == hMoveView || m_Drag - hMovePlaneX != i;
			if (shown)
				_snprintf_s(add(AxisColors[i]), size, _TRUNCATE, "%s %+.3f", AxisNames[i], (&m_Amount.x)[i]);
		}
		if (m_Drag > hMoveZ)
			_snprintf_s(add(ink), size, _TRUNCATE, "%.3f m", m_Offset.magnitude());
	}
	else if (m_Drag <= hRotateFree)
	{
		const bool axis = m_Drag <= hRotateZ;
		_snprintf_s(add(axis ? AxisColors[m_Drag - hRotateX] : ink), size, _TRUNCATE, "%s%+.1f\xC2\xB0", axis ? AxisTitles[m_Drag - hRotateX] : "", rad2deg(m_Angle));
	}
	else if (m_Drag == hScaleAll)
		_snprintf_s(add(ink), size, _TRUNCATE, "x %.3f", m_Factor.x);
	else
		for (int i = 0; i < 3; ++i)
		{
			const bool shown = m_Drag >= hScalePlaneX ? m_Drag - hScalePlaneX != i : m_Drag - hScaleX == i;
			if (shown)
				_snprintf_s(add(AxisColors[i]), size, _TRUNCATE, "%s x %.3f", AxisNames[i], (&m_Factor.x)[i]);
		}
	const char *hint = "Shift  precise     Ctrl  snap     X Y Z  axis     Esc  cancel";
	const float dpi = XrUIManager::GetUIScale(), font = ImGui::GetFontSize(), small_ = font * 0.82f, gap = 14.f * dpi, pad = 12.f * dpi;
	float width = 0.f;
	for (int i = 0; i < count; ++i)
		width += ImGui::CalcTextSize(parts[i].text).x + (i ? gap : 0.f);
	const ImVec2 hintSize = ImGui::GetFont()->CalcTextSizeA(small_, FLT_MAX, 0.f, hint);
	const float total = _max(width, hintSize.x) + pad * 2.f, height = font + small_ + 21.f * dpi;
	// Below the gizmo, above it when there is no place
	ImVec2 a(floorf(center.x - total * 0.5f), floorf(center.y + m_Radius * 1.62f + (1.f - m_DragPhase) * 8.f * dpi));
	if (a.y + height > m_Max.y - 8.f * dpi)
		a.y = floorf(center.y - m_Radius * 1.62f - height);
	a.x = clampr(a.x, m_Min.x + 8.f * dpi, _max(m_Min.x + 8.f * dpi, m_Max.x - total - 8.f * dpi));
	a.y = clampr(a.y, m_Min.y + 8.f * dpi, _max(m_Min.y + 8.f * dpi, m_Max.y - height - 8.f * dpi));
	const ImVec2 b(a.x + total, a.y + height);
	ImVec4 back = style.Colors[ImGuiCol_WindowBg];
	back.w = 0.92f;
	ModernUI::Shadow(draw, a, b, 10.f * dpi, 9.f * dpi, 0.8f * m_DragPhase);
	draw->AddRectFilled(a, b, Pack(back, m_DragPhase), 10.f * dpi);
	draw->AddRect(a, b, Pack(style.Colors[ImGuiCol_Border], 0.8f * m_DragPhase), 10.f * dpi);
	float x = floorf((a.x + b.x - width) * 0.5f);
	for (int i = 0; i < count; ++i)
	{
		draw->AddText(ImVec2(x, a.y + 7.f * dpi), Pack(parts[i].color, m_DragPhase), parts[i].text);
		x += ImGui::CalcTextSize(parts[i].text).x + gap;
	}
	draw->AddText(ImGui::GetFont(), small_, ImVec2(floorf((a.x + b.x - hintSize.x) * 0.5f), b.y - small_ - 7.f * dpi), Pack(style.Colors[ImGuiCol_TextDisabled], m_DragPhase), hint);
}

void CGizmo::Draw(ImDrawList *draw)
{
	ImVec2 center;
	if (m_Show <= 0.01f || m_MoveAlpha + m_RotateAlpha + m_ScaleAlpha <= 0.01f || !Project(m_Position, center))
		return;
	// Far out of the panel nothing is visible
	const float far_ = m_Radius * 3.f;
	const bool outside = center.x < m_Min.x - far_ || center.y < m_Min.y - far_ || center.x > m_Max.x + far_ || center.y > m_Max.y + far_;
	const float dpi = XrUIManager::GetUIScale();
	draw->PushClipRect(m_Min, m_Max, true);
	const ImDrawListFlags flags = draw->Flags;
	draw->Flags |= ImDrawListFlags_AntiAliasedLines | ImDrawListFlags_AntiAliasedFill;
	// It pops up from the middle
	const float unit = m_Unit;
	const float pop = m_Show >= 1.f ? 1.f : 0.6f + 0.4f * ModernUI::EaseBack(m_Show);
	m_Unit *= pop;
	const float radius = m_Radius * pop;
	DrawGuides(draw);
	Fvector view, eye;
	view.sub(m_Position, EDevice.m_Camera.GetPosition());
	view.normalize_safe();
	eye.mul(view, -1.f);

	if (!outside)
	{
		// ---- free rotation
		float alpha = HandleAlpha(hRotateFree);
		if (alpha > 0.f && m_Mode == gmRotate)
			draw->AddCircleFilled(center, radius * m_RingRadius, Pack(ImVec4(1, 1, 1, 1), (0.03f + 0.07f * Hot(hRotateFree)) * alpha), 64);
		// ---- rings
		if (m_RotateAlpha > 0.f)
		{
			xr_vector<Fvector> points;
			xr_vector<ImVec2> line;
			for (int i = 0; i < 3; ++i)
			{
				const EHandle handle = EHandle(hRotateX + i);
				alpha = HandleAlpha(handle);
				if (alpha <= 0.f)
					continue;
				Ring(m_Basis.axis[i], m_RingRadius, points);
				const size_t size = points.size();
				const bool whole = m_Drag == handle;
				const auto front = [&](size_t k) { return whole || Fvector().sub(points[k], m_Position).dotproduct(eye) >= -0.02f * m_Unit; };
				// The near part is one line, it starts after a point of the far part
				size_t start = 0;
				while (start < size && front(start))
					++start;
				const bool closed = start == size;
				if (closed)
					start = 0;
				const float width = (2.6f + 1.6f * Hot(handle)) * dpi;
				const auto stroke = [&](bool near_, bool loop) {
					if (line.size() > 1)
					{
						const ImDrawFlags mode = loop ? ImDrawFlags_Closed : 0;
						if (near_)
						{
							draw->AddPolyline(line.data(), int(line.size()), IM_COL32(0, 0, 0, int(80 * alpha)), mode, width + 2.f);
							draw->AddPolyline(line.data(), int(line.size()), Color(handle, alpha), mode, width);
						}
						else
							draw->AddPolyline(line.data(), int(line.size()), Color(handle, 0.16f * alpha), mode, 1.4f * dpi);
					}
					line.clear();
				};
				for (int pass = 0; pass < 2; ++pass)
				{
					// The far half is hardly visible, it goes first
					const bool near_ = pass == 1;
					for (size_t n = 0; n < size; ++n)
					{
						const size_t k = (start + n) % size;
						ImVec2 p;
						if (front(k) == near_ && Project(points[k], p))
							line.push_back(p);
						else
							stroke(near_, false);
					}
					stroke(near_, closed && line.size() == size);
				}
			}
			alpha = HandleAlpha(hRotateView);
			const float outer = radius * RingOuter * m_RingRadius, hot = Hot(hRotateView);
			draw->AddCircle(center, outer, IM_COL32(0, 0, 0, int(70 * alpha)), 96, (3.6f + 1.4f * hot) * dpi);
			draw->AddCircle(center, outer, Color(hRotateView, (0.6f + 0.4f * hot) * alpha), 96, (1.8f + 1.4f * hot) * dpi);
		}
		if (m_ScaleAlpha > 0.f && m_Mode == gmScale)
		{
			alpha = HandleAlpha(hScaleAll);
			const float outer = radius * RingOuter, hot = Hot(hScaleAll);
			draw->AddCircle(center, outer, IM_COL32(0, 0, 0, int(60 * alpha)), 96, (3.4f + 1.4f * hot) * dpi);
			draw->AddCircle(center, outer, Color(hScaleAll, (0.45f + 0.55f * hot) * alpha), 96, (1.6f + 1.4f * hot) * dpi);
		}

		// ---- planes
		for (int i = 0; i < 3; ++i)
		{
			const EHandle handle = EHandle((m_Mode == gmScale ? hScalePlaneX : hMovePlaneX) + i);
			alpha = HandleAlpha(handle) * PlaneFade(i);
			ImVec2 p[4];
			bool visible;
			Plane(i, p, visible);
			if (alpha <= 0.01f || !visible || m_Mode == gmRotate || m_Mode == gmSelect)
				continue;
			draw->AddConvexPolyFilled(p, 4, Color(handle, (0.34f + 0.36f * Hot(handle)) * alpha));
			draw->AddPolyline(p, 4, Color(handle, alpha), ImDrawFlags_Closed, (1.5f + 0.8f * Hot(handle)) * dpi);
		}

		// ---- axes, far ones first
		int order[3] = {0, 1, 2};
		std::sort(order, order + 3, [&](int a, int b) { return m_Basis.axis[a].dotproduct(view) > m_Basis.axis[b].dotproduct(view); });
		bool discDrawn = false;
		const auto disc = [&]() {
			discDrawn = true;
			const EHandle handle = m_Mode == gmScale ? hScaleAll : hMoveView;
			const float a = HandleAlpha(handle), hot = Hot(handle);
			if (a <= 0.f || m_Mode == gmRotate)
				return;
			const float r = radius * DiscRadius * (1.f + 0.12f * hot);
			draw->AddCircleFilled(center, r, Pack(ImVec4(1, 1, 1, 1), (0.10f + 0.28f * hot) * a), 40);
			draw->AddCircle(center, r, IM_COL32(0, 0, 0, int(80 * a)), 40, 3.6f * dpi);
			draw->AddCircle(center, r, Color(handle, a), 40, (1.8f + 0.6f * hot) * dpi);
		};
		for (int n = 0; n < 3; ++n)
		{
			const int i = order[n];
			if (!discDrawn && m_Basis.axis[i].dotproduct(view) < 0.f)
				disc();
			const float fade = AxisFade(i);
			EHandle handle = EHandle(hScaleX + i);
			alpha = HandleAlpha(handle) * fade;
			if (alpha > 0.01f)
			{
				const float hot = Hot(handle);
				const float stretch = Dragging() && m_Drag >= hScaleX ? clampr((&m_Factor.x)[i], 0.1f, 4.f) : 1.f;
				const float tip = m_ScaleTip * stretch;
				DrawLine3(draw, At(m_Basis.axis[i], 0.17f), At(m_Basis.axis[i], tip), Color(handle, alpha), (2.8f + 1.2f * hot) * dpi);
				DrawCube(draw, At(m_Basis.axis[i], tip), CubeHalf * (1.f + 0.25f * hot) * m_Unit, ModernUI::Mix(AxisColors[i], ImVec4(1, 1, 1, 1), 0.45f * hot), alpha);
			}
			handle = EHandle(hMoveX + i);
			alpha = HandleAlpha(handle) * fade;
			if (alpha > 0.01f)
			{
				const float hot = Hot(handle);
				DrawLine3(draw, At(m_Basis.axis[i], m_MoveFrom), At(m_Basis.axis[i], m_MoveTip + 0.02f), Color(handle, alpha), (2.8f + 1.2f * hot) * dpi);
				const ImVec4 tint = ModernUI::Mix(AxisColors[i], ImVec4(1, 1, 1, 1), 0.45f * hot);
				DrawCone(draw, At(m_Basis.axis[i], m_MoveTip), At(m_Basis.axis[i], m_MoveTip + ConeLength * (1.f + 0.12f * hot)), 0.072f * (1.f + 0.18f * hot) * m_Unit,
					Pack(tint, alpha), Pack(ImVec4(tint.x * 0.62f, tint.y * 0.62f, tint.z * 0.62f, 1.f), alpha));
			}
		}
		if (!discDrawn)
			disc();
	}
	DrawReadout(draw);
	m_Unit = unit;
	draw->Flags = flags;
	draw->PopClipRect();
}

// ---------------------------------------------------------------- shelf

static bool ShelfButton(const char *id, const char *icon, const ImVec2 &at, float size, float on, float alpha)
{
	const ImGuiStyle &style = ImGui::GetStyle();
	ImDrawList *draw = ImGui::GetWindowDrawList();
	ImGui::SetCursorScreenPos(at);
	const bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size));
	ImGuiStorage *storage = ImGui::GetStateStorage();
	const float over = ModernUI::AnimateState(storage, ImGui::GetID(id) ^ 0x51AD9C33u, ImGui::IsItemHovered());
	const float down = ModernUI::AnimateState(storage, ImGui::GetID(id) ^ 0x2C6F1B07u, ImGui::IsItemActive(), 26.f);
	const float dpi = XrUIManager::GetUIScale();
	if (over > 0.f)
		draw->AddRectFilled(at, ImVec2(at.x + size, at.y + size), Pack(style.Colors[ImGuiCol_ButtonHovered], 0.8f * over * (1.f - on) * alpha), 8.f * dpi);
	const ImVec4 rest = ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], style.Colors[ImGuiCol_Text], 0.6f);
	const ImVec4 ink = ModernUI::Mix(ModernUI::Mix(rest, style.Colors[ImGuiCol_Text], over), style.Colors[ImGuiCol_CheckMark], on);
	const float extent = 19.f * dpi * (1.f + 0.08f * over - 0.12f * down);
	ModernUI::DrawPath(ModernUI::IconPath(icon), ImVec2(at.x + (size - extent) * 0.5f, at.y + (size - extent) * 0.5f), extent, Pack(ink, alpha), draw);
	return pressed;
}

static void ShelfTip(const char *text, const xr_string &shortcut)
{
	if (!ImGui::IsItemHovered())
		return;
	ImGui::BeginTooltip();
	ImGui::TextUnformatted(text);
	if (!shortcut.empty())
	{
		ImGui::SameLine(0, 12.f);
		ImGui::TextDisabled("%s", shortcut.c_str());
	}
	ImGui::EndTooltip();
}

void CGizmo::DrawShelf(SViewportHud &hud, const ImVec2 &min, const ImVec2 &max, bool busy)
{
	const float dpi = XrUIManager::GetUIScale(), button = 32.f * dpi, pad = 4.f * dpi, gap = 2.f * dpi, split = 9.f * dpi;
	const float width = button + pad * 2.f;
	const float height = pad * 2.f + button * (gmCount + 2) + gap * gmCount + split;
	const bool room = max.y - min.y > height + 40.f * dpi && max.x - min.x > 240.f * dpi;
	m_Shelf = ModernUI::Step(m_Shelf, Active() && room ? 1.f : 0.f, 13.f);
	if (m_Shelf <= 0.01f)
		return;
	const ImGuiStyle &style = ImGui::GetStyle();
	ImDrawList *draw = ImGui::GetWindowDrawList();
	const float shown = ModernUI::EaseOut(m_Shelf);
	// It slides out of the left side of the panel
	const ImVec2 a(floorf(min.x + 10.f * dpi - (1.f - shown) * (width + 20.f * dpi)), floorf(min.y + (max.y - min.y - height) * 0.5f)), b(a.x + width, a.y + height);
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	ImGui::PushID("gizmo shelf");
	const bool popup = ImGui::IsPopupOpen("##gizmo_orientation") || ImGui::IsPopupOpen("##gizmo_pivot");
	const bool near_ = mouse.x >= a.x - 40.f * dpi && mouse.x < b.x + 60.f * dpi && mouse.y >= a.y - 40.f * dpi && mouse.y < b.y + 40.f * dpi;
	m_ShelfFade = ModernUI::Step(m_ShelfFade, busy ? 0.18f : near_ || popup ? 1.f : 0.78f, 9.f);
	const float alpha = shown * m_ShelfFade;
	hud.Add(a, b);
	ImVec4 back = style.Colors[ImGuiCol_WindowBg];
	back.w = 0.86f;
	ModernUI::Shadow(draw, a, b, 11.f * dpi, 10.f * dpi, 0.8f * alpha);
	draw->AddRectFilled(a, b, Pack(back, alpha), 11.f * dpi);
	draw->AddRect(a, b, Pack(style.Colors[ImGuiCol_Border], 0.8f * alpha), 11.f * dpi);

	ImVec2 at(a.x + pad, a.y + pad);
	// ---- modes, the mark slides between them
	m_ShelfMark = ModernUI::Step(m_ShelfMark, float(m_Mode), 18.f);
	m_ShelfMarkAlpha = ModernUI::Step(m_ShelfMarkAlpha, Tools->GetAction() == etaAdd ? 0.f : 1.f, 14.f);
	const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
	const ImVec2 mark(at.x, at.y + m_ShelfMark * (button + gap));
	draw->AddRectFilled(mark, ImVec2(mark.x + button, mark.y + button), Pack(accent, 0.2f * alpha * m_ShelfMarkAlpha), 8.f * dpi);
	draw->AddRect(ImVec2(mark.x + 0.5f, mark.y + 0.5f), ImVec2(mark.x + button - 0.5f, mark.y + button - 0.5f), Pack(accent, 0.6f * alpha * m_ShelfMarkAlpha), 8.f * dpi);
	static const char *tips[gmCount] = {"Select: no handles", "Move", "Rotate", "Scale", "Transform: all handles together"};
	for (int i = 0; i < gmCount; ++i)
	{
		const float on = clampr(1.f - _abs(m_ShelfMark - float(i)), 0.f, 1.f) * m_ShelfMarkAlpha;
		if (ShelfButton(ModeName(EMode(i)), ModeName(EMode(i)), at, button, on, alpha))
			SetMode(EMode(i));
		ShelfTip(tips[i], i == gmTransform ? CommandShortcutText(COMMAND_GIZMO_TRANSFORM) : CommandShortcutText(COMMAND_CHANGE_ACTION, i == gmSelect ? 0 : i + 1));
		at.y += button + gap;
	}
	at.y += split - gap;
	draw->AddLine(ImVec2(a.x + 9.f * dpi, at.y - split * 0.5f), ImVec2(b.x - 9.f * dpi, at.y - split * 0.5f), Pack(style.Colors[ImGuiCol_Border], alpha));

	// ---- options of handles
	static const char *orientationIcons[goCount] = {"Globe", "CsLocal", "Eye"};
	static const char *orientationNames[goCount] = {"Global", "Local", "View"};
	static const char *pivotIcons[gpCount] = {"PivotMedian", "PivotActive", "PivotIndividual"};
	static const char *pivotNames[gpCount] = {"Median point", "Active object", "Individual origins"};
	string128 tip;
	const ImVec2 first = at;
	if (ShelfButton("orientation", orientationIcons[m_Orientation], at, button, m_Orientation != goGlobal ? 1.f : 0.f, alpha))
		ImGui::OpenPopup("##gizmo_orientation");
	xr_sprintf(tip, "Orientation: %s", orientationNames[m_Orientation]);
	if (!ImGui::IsPopupOpen("##gizmo_orientation"))
		ShelfTip(tip, xr_string());
	at.y += button + gap;
	const ImVec2 second = at;
	if (ShelfButton("pivot", pivotIcons[m_Pivot], at, button, m_Pivot != gpMedian ? 1.f : 0.f, alpha))
		ImGui::OpenPopup("##gizmo_pivot");
	xr_sprintf(tip, "Pivot: %s", pivotNames[m_Pivot]);
	if (!ImGui::IsPopupOpen("##gizmo_pivot"))
		ShelfTip(tip, xr_string());
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.f * dpi, 6.f * dpi));
	ImGui::SetNextWindowPos(ImVec2(b.x + 6.f * dpi, first.y), ImGuiCond_Appearing);
	if (ImGui::BeginPopup("##gizmo_orientation"))
	{
		for (int i = 0; i < goCount; ++i)
			if (ImGui::MenuItem(orientationNames[i], nullptr, m_Orientation == i))
				SetOrientation(EOrientation(i));
		ImGui::EndPopup();
	}
	ImGui::SetNextWindowPos(ImVec2(b.x + 6.f * dpi, second.y), ImGuiCond_Appearing);
	if (ImGui::BeginPopup("##gizmo_pivot"))
	{
		for (int i = 0; i < gpCount; ++i)
			if (ImGui::MenuItem(pivotNames[i], nullptr, m_Pivot == i) && !Dragging())
				m_Pivot = EPivot(i);
		ImGui::EndPopup();
	}
	ImGui::PopStyleVar();
	ImGui::PopID();
}
