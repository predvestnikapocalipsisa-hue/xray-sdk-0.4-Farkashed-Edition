#pragma once

// Everything in the viewport which is not a part of the level: icons of objects, volumes, lines, cells of the AI map.
// Elements are collected while the scene is rendered and drawn together, a class of them takes a few draw calls.
class ECORE_API CEditorMarkers
{
public:
    enum EIcon
    {
        icObject,
        icActor,
        icHuman,
        icMonster,
        icAnomaly,
        icItem,
        icWeapon,
        icPhysics,
        icLamp,
        icRestrictor,
        icLevelChanger,
        icSmartTerrain,
        icVehicle,
        icBox,
        icGraph,
        icLight,
        icSound,
        icGlow,
        icWay,
        icEnvironment,
        icTeam,
        icParticles,
        icFire,
        icSmartCover,
        icCount
    };

    struct SText
    {
        Fvector position;
        xr_string text;
        u32 color;
        float distance;
    };

    // Icons of the last frame, they work as buttons
    struct SPick
    {
        const void *owner;
        Fvector position;
        float size;
        float alpha;
        float pixels;
    };

    CEditorMarkers();
    ~CEditorMarkers();

    // Between these calls markers are collected, at other times old immediate drawing is used
    void Begin(IDirect3DTexture9 *depth, u32 width, u32 height);
    void Flush();
    bool IsActive() const { return m_Active; }

    // The disc is above the point, a thin leg leads to it
    void Icon(const Fvector &position, EIcon icon, u32 color, bool selected = false, float leg = 0.f, float size = 1.f);
    void Line(const Fvector &a, const Fvector &b, u32 color, float width = 1.6f);
    void Arrow(const Fvector &a, const Fvector &b, float head, u32 color, float width = 1.8f);
    void Circle(const Fvector &center, const Fvector &normal, float radius, u32 color, float width = 1.5f);
    // Corners of a box
    void Brackets(const Fmatrix &world, const Fvector &center, const Fvector &size, u32 color);
    // Unit sphere or a box with the side of 1 in the space of the matrix
    void Volume(const Fmatrix &world, bool sphere, u32 color, bool selected);
    void Triangles(const Fvector *vertices, u32 count, u32 color);
    // Corners of a node of the AI map; links: 1 - left, 2 - forward, 4 - right, 8 - back
    void Cell(const Fvector &p00, const Fvector &p10, const Fvector &p11, const Fvector &p01, u32 links, u32 color, float fade);
    void Text(const Fvector &position, LPCSTR text, u32 color);
    // Visibility of everything added next
    void SetAlpha(float alpha) { m_Alpha = alpha; }
    // Object which the next icons belong to
    void SetOwner(const void *owner) { m_Owner = owner; }

    // Called by the viewport. Returns true when there is a button under the cursor.
    bool UpdateHover(const Fvector2 &min, const Fvector2 &max, const Fvector2 &mouse, bool enabled, bool clicked);
    const SPick *Hovered() const { return m_Hovered.owner ? &m_Hovered : nullptr; }
    // The button does not react for a while
    void Block(const void *owner);
    // A button was pressed, or the click was in an empty place
    bool TakeClick(bool &empty);
    const Fvector2 &ViewMin() const { return m_ViewMin; }
    const Fvector2 &ViewMax() const { return m_ViewMax; }

    const xr_vector<SText> &Texts() const { return m_Texts; }
    u32 Accent() const { return m_Accent; }

    void DestroyDevice();

private:
    struct SVertex
    {
        Fvector p;
        float a[4];
        float b[4];
        u32 color;
    };
    struct SVolume
    {
        Fmatrix world;
        u32 color;
        bool sphere;
        bool selected;
        float distance;
        float alpha;
    };
    enum EShader
    {
        eLine,
        eIcon,
        eVolume,
        eCell,
        eFlat,
        eShaderCount
    };

    bool CreateDevice();
    bool CreateAtlas();
    void Draw(const xr_vector<SVertex> &vertices);
    void Shader(EShader shader);
    void DrawVolumes();
    void SetConstants();

    xr_vector<SVertex> m_Lines;
    xr_vector<SVertex> m_Icons;
    xr_vector<SVertex> m_Cells;
    xr_vector<SVertex> m_Flat;
    xr_vector<SVolume> m_Volumes;
    xr_vector<SText> m_Texts;
    xr_vector<SVertex> m_SphereMesh;
    xr_vector<SVertex> m_BoxMesh;

    IDirect3DVertexShader9 *m_VS[eShaderCount];
    IDirect3DPixelShader9 *m_PS[eShaderCount];
    IDirect3DVertexDeclaration9 *m_Declaration;
    IDirect3DStateBlock9 *m_States;
    IDirect3DVertexBuffer9 *m_Mesh; // sphere and box
    IDirect3DTexture9 *m_Atlas;
    IDirect3DTexture9 *m_Depth; // not owned
    u32 Faded(u32 color) const;
    u32 m_Width;
    u32 m_Height;
    u32 m_Accent;
    float m_Scale;
    float m_Alpha;
    const void *m_Owner;
    xr_vector<SPick> m_Picks;
    SPick m_Hovered;
    const void *m_Blocked;
    u32 m_BlockedTime;
    const void *m_Highlight; // keeps the phase while it fades
    float m_HighlightPhase;
    bool m_Clicked;
    bool m_EmptyClick;
    Fvector2 m_ViewMin;
    Fvector2 m_ViewMax;
    bool m_Active;
    bool m_Failed;
};

extern ECORE_API CEditorMarkers Markers;
