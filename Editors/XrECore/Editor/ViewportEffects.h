#pragma once

// Lighting and post processing of the editor viewport. Works on the rendered
// color and depth only, so it does not depend on the materials of the scene.
class ECORE_API CViewportEffects
{
public:
    struct SSettings
    {
        bool enabled;
        bool lighting;
        bool shadows;
        bool ambientOcclusion;
        bool sky;
        bool antialiasing;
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
    void UpdateShadows();
    void RenderSky(IDirect3DSurface9 *target, IDirect3DSurface9 *depth);
    void Apply(IDirect3DSurface9 *target, IDirect3DSurface9 *depth);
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
        eShaderCount
    };

    bool CreateShaders();
    bool CreateTargets(u32 width, u32 height, D3DFORMAT format);
    bool CreateShadowMap();
    void DestroyTargets();
    void BeginStates();
    void EndStates();
    void SetConstants();
    void Bind(u32 stage, IDirect3DBaseTexture9 *texture, bool linear);
    void Draw(EShader shader, IDirect3DSurface9 *target, u32 width, u32 height);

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
};

extern ECORE_API CViewportEffects ViewportEffects;
