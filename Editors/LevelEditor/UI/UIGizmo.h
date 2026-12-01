#pragma once

class CWayPoint;
struct SViewportHud;

// Main tool for moving, rotating and scaling of objects: handles in the viewport and the shelf with their modes
class CGizmo
{
public:
	enum EMode
	{
		gmSelect,
		gmMove,
		gmRotate,
		gmScale,
		gmTransform,
		gmCount
	};
	enum EOrientation
	{
		goGlobal,
		goLocal,
		goView,
		goCount
	};
	enum EPivot
	{
		gpMedian,
		gpActive,
		gpIndividual,
		gpCount
	};

	// The gizmo is on and works with objects of the current class
	bool Active() const;
	bool Enabled() const { return m_Enabled; }
	void Enable(bool on);
	EMode Mode() const { return m_Mode; }
	void SetMode(EMode mode);
	static LPCSTR ModeName(EMode mode);
	EOrientation Orientation() const { return m_Orientation; }
	void SetOrientation(EOrientation orientation);

	// Returns true when the mouse belongs to the gizmo
	bool Update(const ImVec2 &min, const ImVec2 &max, bool hovered);
	bool Dragging() const { return m_Drag != hNone; }
	void Draw(ImDrawList *draw);
	void DrawShelf(SViewportHud &hud, const ImVec2 &min, const ImVec2 &max, bool busy);

	void Load(CInifile *ini);
	void Save(CInifile *ini);

private:
	enum EHandle
	{
		hNone,
		hMoveX,
		hMoveY,
		hMoveZ,
		hMovePlaneX, // plane with this normal
		hMovePlaneY,
		hMovePlaneZ,
		hMoveView,
		hRotateX,
		hRotateY,
		hRotateZ,
		hRotateView,
		hRotateFree,
		hScaleX,
		hScaleY,
		hScaleZ,
		hScalePlaneX,
		hScalePlaneY,
		hScalePlaneZ,
		hScaleAll,
		hCount
	};
	struct SBasis
	{
		Fvector axis[3];
	};
	struct STarget
	{
		CCustomObject *object;
		CWayPoint *point; // of the way, has no transformation of its own
		int parent;		  // index of the group
		Fvector position;
		Fvector rotation;
		Fvector scale;
		SBasis basis;
		// results
		Fvector newPosition;
		SBasis newBasis;
		Fvector factor;
	};

	bool Collect(xr_vector<STarget> &targets, bool children) const;
	bool Frame(const xr_vector<STarget> &targets, Fvector &pivot, SBasis &basis) const;
	EHandle Pick(const ImVec2 &mouse) const;
	void Begin(EHandle handle, const ImVec2 &mouse);
	void End(bool commit);
	void Drag();
	void Apply();
	void SwitchAxis(int axis, bool plane);

	bool Project(const Fvector &p, ImVec2 &out) const;
	void Ray(const ImVec2 &mouse, Fvector &start, Fvector &direction) const;
	bool OnPlane(const ImVec2 &mouse, const Fvector &normal, Fvector &out) const;
	float OnAxis(const ImVec2 &mouse, const Fvector &axis) const;
	Fvector At(const Fvector &direction, float distance) const; // distance is in sizes of the gizmo
	Fvector RingNormal(EHandle handle) const;
	void Ring(const Fvector &normal, float radius, xr_vector<Fvector> &points) const;
	float AxisFade(int axis) const;
	float PlaneFade(int axis) const;
	void Plane(int axis, ImVec2 out[4], bool &visible) const;
	float Hot(EHandle handle) const { return m_Hot[handle]; }
	float HandleAlpha(EHandle handle) const;
	ImU32 Color(EHandle handle, float alpha) const;
	void DrawLine3(ImDrawList *draw, const Fvector &a, const Fvector &b, ImU32 color, float width) const;
	void DrawCone(ImDrawList *draw, const Fvector &base, const Fvector &tip, float radius, ImU32 color, ImU32 shade) const;
	void DrawCube(ImDrawList *draw, const Fvector &center, float half, const ImVec4 &color, float alpha) const;
	void DrawGuides(ImDrawList *draw);
	void DrawReadout(ImDrawList *draw);

	bool m_Enabled = true;
	EMode m_Mode = gmMove;
	EOrientation m_Orientation = goGlobal;
	EPivot m_Pivot = gpMedian;

	// frame of the handles
	Fvector m_Position = {0, 0, 0};
	SBasis m_Basis;
	float m_Unit = 1.f; // meters in the radius of the gizmo
	float m_Radius = 90.f;
	ImVec2 m_Min = ImVec2(0, 0), m_Max = ImVec2(1, 1);
	bool m_Visible = false;
	const void *m_Signature = nullptr;
	int m_SignatureCount = 0;

	// animation
	float m_Show = 0.f;
	float m_MoveAlpha = 0.f, m_RotateAlpha = 0.f, m_ScaleAlpha = 0.f;
	float m_MoveFrom = 0.16f, m_MoveTip = 1.f, m_ScaleTip = 1.f, m_RingRadius = 1.f, m_PlaneAt = 0.5f;
	float m_Hot[hCount] = {};
	float m_DragPhase = 0.f;
	float m_Shelf = 0.f;
	float m_ShelfMark = 1.f;
	float m_ShelfFade = 0.8f;
	float m_ShelfMarkAlpha = 1.f;

	// dragging
	EHandle m_Hover = hNone;
	EHandle m_Drag = hNone;
	xr_vector<STarget> m_Targets;
	ImVec2 m_StartMouse = ImVec2(0, 0);
	ImVec2 m_Mouse = ImVec2(0, 0); // slower than the real one while Shift is held
	ImVec2 m_LastMouse = ImVec2(0, 0);
	Fvector m_StartPosition = {0, 0, 0};
	Fvector m_Grab = {0, 0, 0}; // direction to the place where a ring was taken
	float m_LastAngle = 0.f;
	float m_RawAngle = 0.f;
	bool m_Moved = false;
	// result
	Fvector m_Offset = {0, 0, 0};
	Fvector m_Amount = {0, 0, 0}; // along the axes of the gizmo
	float m_Angle = 0.f;
	SBasis m_Turn; // rotation of the drag
	Fvector m_Factor = {1, 1, 1};
};

extern CGizmo Gizmo;
