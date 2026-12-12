#pragma once

// Lighting and post processing of the editor viewport. Works on the rendered
// color and depth only, so it does not depend on the materials of the scene.
class ECORE_API CViewportEffects
{
public:
    enum EAntialiasing { aaOff, aaFXAA, aaTAA };
    struct SSettings
    {
        bool enabled;
        bool lighting;
        bool shadows;
        bool ambientOcclusion;
        bool sky;
        int antialiasing;
        float sunAzimuth;   // degrees
        float sunElevation; // degrees
        float sunIntensity;
        float ambientIntensity;
        float shadowDistance;
        float aoRadius;
        float aoIntensity;
        float haze;
        float exposure;
        float contrast;
        float saturation;
        float sharpness;

        // Not saved: alpha of the result is the coverage of the background color
        bool transparent;
        u32 background;

        SSettings() { Reset(); }
        void Reset();
    };

    CViewportEffects();
    ~CViewportEffects();

    void Load(CInifile *ini);
    void Save(CInifile *ini);

    // Releases everything bound to the device (Reset and shutdown).
    void DestroyDevice();

    // Must be called inside of BeginScene. Return false when effects are unavailable.
    bool Begin(IDirect3DTexture9 *depth, u32 width, u32 height, D3DFORMAT format = D3DFMT_UNKNOWN);
    void PrepareTemporalFrame();
    void InvalidateHistory();
    void AbortTemporalFrame();
    void InvalidateScene();
    void SetScene(const void* scene);
    void RejectHistory(const Fbox& bounds);
    Fmatrix RenderProjection() const;
    bool IsTemporalActive() const { return m_TemporalActive; }
    void UpdateShadows();
    void RenderSky(IDirect3DSurface9 *target, IDirect3DSurface9 *depth);
    void Apply(IDirect3DSurface9 *target, IDirect3DSurface9 *depth, IDirect3DTexture9 *sceneColor = nullptr);
    // The ground of a studio scene: receives shadows and ambient occlusion. Inside of the geometry phase.
    void RenderFloor(float height);

    // True while casters are being rendered into the shadow map.
    bool IsShadowPass() const { return m_ShadowPass; }

    SSettings Settings;

private:
    enum EShader
    {
        eGeometry,
        eBlur,
        eComposite,
        eFinal,
        eSky,
        eTemporal,
        eReactive,
        eShaderCount
    };

    bool CreateShaders();
    bool CreateTargets(u32 width, u32 height, D3DFORMAT format);
    bool CreateShadowMap();
    bool CreateTemporalTargets();
    bool ResolveTemporal(IDirect3DTexture9* current);
    bool DrawReactiveMask();
    void DestroyTemporalTargets();
    void DestroyTargets();
    void BeginStates();
    void EndStates();
    void SetConstants();
    void Bind(u32 stage, IDirect3DBaseTexture9 *texture, bool linear);
    bool Draw(EShader shader, IDirect3DSurface9 *target, u32 width, u32 height);

    IDirect3DVertexShader9 *m_VS;
    IDirect3DPixelShader9 *m_PS[eShaderCount];
    IDirect3DVertexDeclaration9 *m_Declaration;
    IDirect3DStateBlock9 *m_States;
    IDirect3DTexture9 *m_Color;
    IDirect3DTexture9 *m_Geometry[2];
    IDirect3DTexture9 *m_ShadowMap;
    IDirect3DSurface9 *m_ShadowTarget;
    IDirect3DTexture9 *m_Depth; // not owned
    D3DFORMAT m_Format;
    u32 m_Width;
    u32 m_Height;
    bool m_Failed;
    bool m_ShadowFailed;
    bool m_ShadowPass;
    bool m_ShadowValid;
    u32 m_ShadowTime;
    Fvector m_ShadowCenter;
    Fvector m_ShadowSun;
    float m_ShadowDistance;
    bool m_ShadowFocused = false;
    Fmatrix m_ShadowMatrix;
    IDirect3DTexture9* m_History[2] = {};
    IDirect3DTexture9* m_ReactiveMask = nullptr;
    bool m_HistoryValid = false, m_TemporalActive = false, m_TemporalFailed = false;
    bool m_ReactiveOverflow = false, m_PreviousReactiveOverflow = false;
    u32 m_HistoryIndex = 0, m_TemporalSample = 0, m_ConvergedFrames = 0, m_HistoryTime = 0;
    u32 m_HistoryDeviceFlags = 0, m_HistoryObjectFlags = 0;
    float m_Jitter[2] = {};
    Fmatrix m_PreviousView, m_PreviousProjection, m_PreviousVP;
    SSettings m_HistorySettings;
    const void* m_Scene = nullptr;
    struct SReactiveRect { float minX, minY, maxX, maxY; };
    xr_vector<SReactiveRect> m_ReactiveRects, m_PreviousReactiveRects;
};

extern ECORE_API CViewportEffects ViewportEffects;
