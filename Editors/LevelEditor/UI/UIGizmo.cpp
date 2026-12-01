#include "stdafx.h"
#include "UIGizmo.h"
#include "UIStatusBar.h"
#include "../../XrECore/Editor/UIRenderForm.h"
#include "../../XrEUI/ModernUI.h"
#include "../../XrEUI/imgui_internal.h"
#include "../Entry/WayPoint/WayPoint.h"
#include "../Entry/Group/GroupObject.h"

CGizmo Gizmo;

extern void SetTransformInProgress(bool on);

static const ImVec4 AxisColors[3] = {ImVec4(0.96f, 0.31f, 0.36f, 1.f), ImVec4(0.49f, 0.84f, 0.29f, 1.f), ImVec4(0.27f, 0.57f, 0.99f, 1.f)};
static const char *AxisNames[3] = {"X", "Y", "Z"};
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
	if (LTools->GetAction() != etaSelect)
		LTools->SetAction(etaSelect);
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
	ESceneCustomOTool *tool = Scene->GetOTool(LTools->CurrentClassID());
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
	const bool surface = m_Drag <= hMoveView && m_Moved && Tools->GetSettings(etfMTSnap) && !(single && _abs(m_Basis.axis[m_Drag - hMoveX].y) > 0.9f);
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
		if (t.point)
		{
			t.point->MoveTo(t.newPosition);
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
			Scene->UndoSave();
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
	if (active && LTools->GetAction() >= etaMove)
		SetMode(LTools->GetAction() == etaMove ? gmMove : LTools->GetAction() == etaRotate ? gmRotate : gmScale);

	const bool works = active && m_Mode != gmSelect && LTools->GetAction() == etaSelect;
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
	const void *signature = found ? (targets[0].point ? (const void *)targets[0].point : targets[0].object) : nullptr;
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
	const float w = m_Position.x * m._14 + m_Position.y * m._24 + m_Position.z * m._34 + m_Position.w_dummy();
	(void)w;
	return false;
}
