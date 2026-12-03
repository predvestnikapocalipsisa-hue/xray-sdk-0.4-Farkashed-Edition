#include "stdafx.h"
#pragma hdrstop

#include "ViewportEffects.h"
#include "UI_ToolsCustom.h"
#include "ui_main.h"
#include "D3DUtils.h"

ECORE_API CViewportEffects ViewportEffects;

namespace
{
const u32 ShadowMapSize = 4096;
const float ShadowDepthRange = 1200.f;
const u32 ShadowRefreshTime = 120; // ms
const D3DFORMAT FormatNULL = (D3DFORMAT)MAKEFOURCC('N', 'U', 'L', 'L');

const char VertexShader[] = R"(
struct V { float4 p : POSITION; float2 t : TEXCOORD0; };
V main(V i) { return i; }
)";

const char Common[] = R"(
float4 cProj : register(c0);      // 1/P11, 1/P22, P33, P43
float4 cSize : register(c1);      // 1/w, 1/h, w, h
float4 cAO : register(c2);        // radius, intensity, pixels per unit at z=1, enabled
float4 cViewI : register(c3);     // inverse view
float4 cViewJ : register(c4);
float4 cViewK : register(c5);
float4 cViewC : register(c6);
float4 cSunDir : register(c7);    // to the sun, intensity
float4 cSunColor : register(c8);  // rgb, shadows enabled
float4 cSky : register(c9);       // rgb, lighting enabled
float4 cGround : register(c10);   // rgb
float4 cHaze : register(c11);     // rgb, density
float4 cGrade : register(c12);    // exposure, contrast, saturation, sharpness
float4 cBlur : register(c13);     // step
float4 cFinal : register(c14);    // antialiasing, transparent background
float4 cBack : register(c15);     // background color
float4 cShadowX : register(c16);
float4 cShadowY : register(c17);
float4 cShadowZ : register(c18);
float4 cShadow : register(c20);   // texel, bias, normal offset

sampler2D sDepth : register(s0);
sampler2D sColor : register(s1);
sampler2D sGeometry : register(s2);
sampler2D sShadow : register(s3);

float Depth(float2 uv) { return tex2Dlod(sDepth, float4(uv, 0, 0)).r; }
float ViewZ(float d) { return cProj.w / (d - cProj.z); }
float3 ViewPos(float2 uv, float d)
{
    float z = ViewZ(d);
    return float3(float2(uv.x * 2 - 1, 1 - uv.y * 2) * cProj.xy * z, z);
}
// Texel k of the half resolution buffer corresponds to the pixel 2k. Interpolated coordinates
// would hit the borders of depth texels, where point sampling picks either side at random.
float2 Texel(float2 vpos) { return floor(vpos + 0.25); }
float2 PixelUV(float2 pixel) { return (pixel + 0.5) * cSize.xy; }
float3 PixelPos(float2 pixel)
{
    float2 uv = PixelUV(clamp(pixel, 0, cSize.zw - 1));
    return ViewPos(uv, Depth(uv));
}
float3 ToWorld(float3 v) { return v.x * cViewI.xyz + v.y * cViewJ.xyz + v.z * cViewK.xyz; }
float3 ToView(float3 v) { return float3(dot(v, cViewI.xyz), dot(v, cViewJ.xyz), dot(v, cViewK.xyz)); }
float Noise(float2 p) { return frac(52.9829189 * frac(dot(floor(p), float2(0.06711056, 0.00583715)))); }

float3 Grade(float3 c)
{
    // Luminance only: materials keep the hue and saturation of their textures
    c = max(c * cGrade.x, 0);
    float l = dot(c, float3(0.2126, 0.7152, 0.0722));
    c *= (1 + l / 4) / (1 + l);
    c = pow(saturate(c), 1 / 2.2);
    c = lerp(dot(c, float3(0.299, 0.587, 0.114)).xxx, c, cGrade.z);
    return saturate((c - 0.5) * cGrade.y + 0.5);
}

float3 SkyColor(float3 d)
{
    float up = saturate(d.y);
    float3 c = lerp(cHaze.rgb, float3(0.20, 0.40, 0.85), 1 - pow(1 - up, 3));
    c = lerp(c, cGround.rgb * 0.6 + cHaze.rgb * 0.15, smoothstep(0, -0.25, d.y));
    float s = saturate(dot(d, cSunDir.xyz));
    return c + cSunColor.rgb * (pow(s, 12) * 0.10 + pow(s, 900) * 2.0) * saturate(d.y * 8 + 0.6);
}
)";

// World normal reconstructed from depth + ambient occlusion
const char GeometryShader[] = R"(
float4 main(float2 uv : TEXCOORD0, float2 vpos : VPOS) : COLOR
{
    float2 pixel = Texel(vpos) * 2;
    float d = Depth(PixelUV(pixel));
    float3 p = PixelPos(pixel);
    float3 l = PixelPos(pixel - float2(1, 0)), r = PixelPos(pixel + float2(1, 0));
    float3 t = PixelPos(pixel - float2(0, 1)), b = PixelPos(pixel + float2(0, 1));
    float3 dx = abs(r.z - p.z) < abs(p.z - l.z) ? r - p : p - l;
    float3 dy = abs(t.z - p.z) < abs(p.z - b.z) ? t - p : p - b;
    float3 n = normalize(cross(dy, dx) + float3(0, 0, -1e-9));
    n = dot(n, p) > 0 ? -n : n;

    float radius = clamp(cAO.x * cAO.z / p.z, 4, 120);
    float angle = Noise(vpos) * 6.2831853;
    float occlusion = 0;
    [unroll] for (int i = 0; i < 14; i++)
    {
        float a = (i + 0.5) / 14;
        float s, c;
        sincos(angle + a * 6.2831853 * 5, s, c);
        float3 v = PixelPos(floor(pixel + float2(c, s) * a * radius * 2 + 0.5)) - p;
        float vv = dot(v, v);
        float f = saturate(1 - vv / (cAO.x * cAO.x * 1.5));
        occlusion += f * saturate(dot(v, n) / sqrt(vv + 1e-4) - 0.08 - p.z * 0.0004);
    }
    float ao = saturate(1 - cAO.y * occlusion * (2.2 / 14));
    ao = lerp(1, ao, cAO.w * saturate(2 - p.z / 150));
    return d >= 0.999999 ? float4(0.5, 1, 0.5, 1) : float4(ToWorld(n) * 0.5 + 0.5, ao);
}
)";

// Smooths the facets of reconstructed normals and the noise of the occlusion
const char BlurShader[] = R"(
float4 main(float2 uv : TEXCOORD0, float2 vpos : VPOS) : COLOR
{
    float2 size = floor(cSize.zw * 0.5);
    float2 texel = Texel(vpos);
    float3 p = PixelPos(texel * 2);
    float4 g = tex2Dlod(sGeometry, float4((texel + 0.5) / size, 0, 0));
    float3 n = normalize(g.rgb * 2 - 1);
    float3 nv = ToView(n);
    float4 sumN = float4(n, 1);
    float2 sumA = float2(g.a, 1);
    [unroll] for (int i = -6; i <= 6; i++)
    {
        float2 st = clamp(texel + cBlur.xy * i, 0, size - 1);
        float4 s = tex2Dlod(sGeometry, float4((st + 0.5) / size, 0, 0));
        float3 sn = s.rgb * 2 - 1;
        float3 sp = PixelPos(st * 2);
        float plane = saturate(1 - abs(dot(sp - p, nv)) / (0.04 + p.z * 0.006));
        float w = plane * exp(-i * i * 0.04);
        sumA += float2(s.a, 1) * w;
        sumN += float4(sn, 1) * w * saturate(dot(sn, n) * 5 - 3.6);
    }
    return float4(normalize(sumN.xyz) * 0.5 + 0.5, sumA.x / sumA.y);
}
)";

const char CompositeShader[] = R"(
float ShadowTap(float3 p, float2 o) { return tex2Dlod(sShadow, float4(p.xy + o * cShadow.x, p.z, 0)).r; }

float Shadow(float3 world, float3 n, float2 vpos)
{
    float4 w = float4(world + n * cShadow.z, 1);
    float3 p = float3(dot(w, cShadowX), dot(w, cShadowY), dot(w, cShadowZ) - cShadow.y);
    float s, c;
    sincos(Noise(vpos) * 6.2831853, s, c);
    float2x2 m = float2x2(c, s, -s, c);
    float v = ShadowTap(p, mul(float2(-0.94, -0.40), m)) + ShadowTap(p, mul(float2(0.95, -0.77), m))
        + ShadowTap(p, mul(float2(-0.09, -0.93), m)) + ShadowTap(p, mul(float2(0.34, 0.29), m))
        + ShadowTap(p, mul(float2(-0.92, 0.46), m)) + ShadowTap(p, mul(float2(-0.38, 0.28), m))
        + ShadowTap(p, mul(float2(0.97, 0.16), m)) + ShadowTap(p, mul(float2(-0.24, 1.00), m));
    float2 e = abs(p.xy * 2 - 1);
    float fade = saturate((1 - max(e.x, e.y)) * 8);
    return lerp(1, v / 8, fade);
}

float4 main(float2 uv : TEXCOORD0, float2 vpos : VPOS) : COLOR
{
    float4 source = tex2Dlod(sColor, float4(uv, 0, 0));
    float d = Depth(uv);
    float3 p = ViewPos(uv, d);

    // Joint bilateral upsampling of the half resolution buffer
    float2 size = floor(cSize.zw * 0.5);
    float2 f = Texel(vpos) * 0.5;
    float2 base = floor(f);
    f -= base;
    float4 g = 0;
    float total = 0;
    [unroll] for (int y = 0; y < 2; y++)
        [unroll] for (int x = 0; x < 2; x++)
        {
            float2 st = min(base + float2(x, y), size - 1);
            float2 suv = (st + 0.5) / size;
            float z = ViewZ(Depth(PixelUV(st * 2)));
            float w = (x ? f.x : 1 - f.x) * (y ? f.y : 1 - f.y) + 0.01;
            w /= 0.002 + abs(z - p.z) / p.z;
            g += tex2Dlod(sGeometry, float4(suv, 0, 0)) * w;
            total += w;
        }
    g /= total;
    float3 n = normalize(g.rgb * 2 - 1 + 1e-5);
    float ao = g.a;

    float3 view = ToWorld(p);
    float3 world = view + cViewC.xyz;
    float3 albedo = pow(abs(source.rgb), 2.2);

    float ndl = saturate(dot(n, cSunDir.xyz));
    float shadow = cSunColor.a > 0 ? Shadow(world, n, vpos) : 1;
    float3 ambient = lerp(cGround.rgb, cSky.rgb, n.y * 0.5 + 0.5) * ao;
    float3 lit = albedo * (ambient + cSunColor.rgb * ndl * shadow * lerp(1, ao, 0.35));
    float distance = length(view);
    float3 haze = cHaze.rgb + cSunColor.rgb * pow(saturate(dot(view / distance, cSunDir.xyz)), 12) * 0.10;
    lit = lerp(haze, lit, exp(-distance * cHaze.a));
    float3 result = cSky.a > 0 ? Grade(lit) : source.rgb * ao;

    result += (Noise(vpos + 17) - 0.5) / 255;
    float3 back = abs(source.rgb - cBack.rgb);
    float covered = d < 0.999999 || max(back.r, max(back.g, back.b)) > 0.006 ? 1 : 0;
    return float4(d >= 0.999999 ? source.rgb : result, cFinal.y > 0 ? covered : 1);
}
)";

const char FinalShader[] = R"(
float3 C(float2 uv) { return tex2Dlod(sColor, float4(uv, 0, 0)).rgb; }
float Luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }

float4 main(float2 uv : TEXCOORD0) : COLOR
{
    float2 px = cSize.xy;
    float4 center = tex2Dlod(sColor, float4(uv, 0, 0));
    float3 m = center.rgb;
    float3 n = C(uv - float2(0, px.y)), s = C(uv + float2(0, px.y));
    float3 w = C(uv - float2(px.x, 0)), e = C(uv + float2(px.x, 0));

    float nw = Luma(C(uv - px)), se = Luma(C(uv + px));
    float ne = Luma(C(uv + float2(px.x, -px.y))), sw = Luma(C(uv + float2(-px.x, px.y)));
    float lm = Luma(m);
    float lo = min(lm, min(min(nw, ne), min(sw, se)));
    float hi = max(lm, max(max(nw, ne), max(sw, se)));
    float2 dir = float2(-((nw + ne) - (sw + se)), (nw + sw) - (ne + se));
    float reduce = max((nw + ne + sw + se) * 0.03125, 0.0078125);
    dir = clamp(dir / (min(abs(dir.x), abs(dir.y)) + reduce), -8, 8) * px;
    float3 a = 0.5 * (C(uv + dir * (1.0 / 3 - 0.5)) + C(uv + dir * (2.0 / 3 - 0.5)));
    float3 b = a * 0.5 + 0.25 * (C(uv - dir * 0.5) + C(uv + dir * 0.5));
    float lb = Luma(b);
    float3 aa = lb < lo || lb > hi ? a : b;
    bool edge = hi - lo > max(0.04, hi * 0.11);
    float3 result = cFinal.x > 0 && edge ? aa : m;

    // Contrast limited sharpening of the interior
    float3 mn = min(m, min(min(n, s), min(w, e)));
    float3 mx = max(m, max(max(n, s), max(w, e)));
    float3 sharp = clamp(result + (m - (n + s + w + e) * 0.25) * cGrade.w, mn, mx);
    result = edge && cFinal.x > 0 ? result : sharp;
    return float4(result, cFinal.y > 0 ? center.a : 1);
}
)";

const char SkyShader[] = R"(
float4 main(float2 uv : TEXCOORD0, float2 vpos : VPOS) : COLOR
{
    float3 v = float3(float2(uv.x * 2 - 1, 1 - uv.y * 2) * cProj.xy, 1);
    float3 c = Grade(SkyColor(normalize(ToWorld(v))));
    return float4(c + (Noise(vpos) - 0.5) / 255, 1);
}
)";

// Compiled once per run: instances are recreated together with the device
typedef xr_vector<DWORD> ShaderCode;
const ShaderCode *Compile(LPCSTR name, const char *common, const char *source, LPCSTR profile)
{
    static xr_map<xr_string, ShaderCode> cache;
    xr_map<xr_string, ShaderCode>::iterator cached = cache.find(name);
    if (cached != cache.end())
        return &cached->second;
    xr_string text = common;
    text += source;
    ID3DXBuffer *code = nullptr;
    ID3DXBuffer *errors = nullptr;
    const HRESULT result = D3DXCompileShader(text.c_str(), UINT(text.size()), nullptr, nullptr, "main", profile, 0, &code, &errors, nullptr);
    if (FAILED(result))
        Msg("! Viewport effects: shader '%s' failed (0x%08X): %s", name, u32(result), errors ? (LPCSTR)errors->GetBufferPointer() : "");
    _RELEASE(errors);
    if (FAILED(result) || !code)
        return nullptr;
    ShaderCode &binary = cache[name];
    binary.resize(code->GetBufferSize() / sizeof(DWORD));
    CopyMemory(&binary.front(), code->GetBufferPointer(), binary.size() * sizeof(DWORD));
    _RELEASE(code);
    return &binary;
}

struct SVertex
{
    float x, y, z, w;
    float u, v;
};

Fvector SunDirection(const CViewportEffects::SSettings &settings)
{
    const float h = deg2rad(settings.sunAzimuth), p = deg2rad(settings.sunElevation);
    Fvector result;
    result.set(_cos(p) * _sin(h), _sin(p), _cos(p) * _cos(h));
    return result;
}
}

void CViewportEffects::SSettings::Reset()
{
    enabled = true;
    lighting = true;
    shadows = true;
    ambientOcclusion = true;
    sky = true;
    antialiasing = true;
    sunAzimuth = 140.f;
    sunElevation = 48.f;
    sunIntensity = 1.f;
    ambientIntensity = 1.f;
    shadowDistance = 120.f;
    aoRadius = 1.2f;
    aoIntensity = 1.f;
    haze = 0.25f;
    exposure = 1.f;
    contrast = 1.f;
    saturation = 1.f;
    sharpness = 0.35f;
    transparent = false;
    background = 0;
}

CViewportEffects::CViewportEffects()
    : m_VS(nullptr), m_Declaration(nullptr), m_States(nullptr), m_Color(nullptr), m_ShadowMap(nullptr), m_ShadowTarget(nullptr),
      m_Depth(nullptr), m_Format(D3DFMT_UNKNOWN), m_Width(0), m_Height(0), m_Failed(false), m_ShadowFailed(false), m_ShadowPass(false), m_ShadowValid(false),
      m_ShadowTime(0), m_ShadowDistance(0.f)
{
    ZeroMemory(m_PS, sizeof(m_PS));
    ZeroMemory(m_Geometry, sizeof(m_Geometry));
    m_ShadowCenter.set(0, 0, 0);
    m_ShadowSun.set(0, 0, 0);
    m_ShadowMatrix.identity();
}

CViewportEffects::~CViewportEffects()
{
    // Device objects are released by TUI before the device is destroyed.
}

#define EFFECT_SETTINGS(BOOLEAN, FLOAT)          \
    BOOLEAN(enabled)                             \
    BOOLEAN(lighting)                            \
    BOOLEAN(shadows)                             \
    BOOLEAN(ambientOcclusion)                    \
    BOOLEAN(sky)                                 \
    BOOLEAN(antialiasing)                        \
    FLOAT(sunAzimuth, 0.f, 360.f)                \
    FLOAT(sunElevation, 5.f, 90.f)               \
    FLOAT(sunIntensity, 0.f, 3.f)                \
    FLOAT(ambientIntensity, 0.f, 3.f)            \
    FLOAT(shadowDistance, 30.f, 300.f)           \
    FLOAT(aoRadius, 0.2f, 4.f)                   \
    FLOAT(aoIntensity, 0.f, 2.f)                 \
    FLOAT(haze, 0.f, 1.f)                        \
    FLOAT(exposure, 0.3f, 3.f)                   \
    FLOAT(contrast, 0.6f, 1.5f)                  \
    FLOAT(saturation, 0.f, 2.f)                  \
    FLOAT(sharpness, 0.f, 1.f)

void CViewportEffects::Load(CInifile *ini)
{
#define LOAD_BOOL(N) \
    if (ini->line_exist("viewport", #N)) Settings.N = !!ini->r_bool("viewport", #N);
#define LOAD_FLOAT(N, A, B) \
    if (ini->line_exist("viewport", #N)) { const float v = ini->r_float("viewport", #N); Settings.N = v >= A && v <= B ? v : Settings.N; }
    EFFECT_SETTINGS(LOAD_BOOL, LOAD_FLOAT)
#undef LOAD_BOOL
#undef LOAD_FLOAT
    if (UI && ini->line_exist("viewport", "frameLimit"))
        UI->SetFrameLimit(ini->r_u32("viewport", "frameLimit"));
}

void CViewportEffects::Save(CInifile *ini)
{
#define SAVE_BOOL(N) ini->w_bool("viewport", #N, Settings.N);
#define SAVE_FLOAT(N, A, B) ini->w_float("viewport", #N, Settings.N);
    EFFECT_SETTINGS(SAVE_BOOL, SAVE_FLOAT)
#undef SAVE_BOOL
#undef SAVE_FLOAT
    if (UI)
        ini->w_u32("viewport", "frameLimit", UI->GetFrameLimit());
}

void CViewportEffects::DestroyTargets()
{
    _RELEASE(m_Color);
    _RELEASE(m_Geometry[0]);
    _RELEASE(m_Geometry[1]);
    m_Depth = nullptr;
    m_Width = m_Height = 0;
}

void CViewportEffects::DestroyDevice()
{
    DestroyTargets();
    _RELEASE(m_ShadowMap);
    _RELEASE(m_ShadowTarget);
    _RELEASE(m_States);
    _RELEASE(m_Declaration);
    _RELEASE(m_VS);
    for (u32 i = 0; i < eShaderCount; ++i)
        _RELEASE(m_PS[i]);
    m_ShadowValid = false;
    m_Failed = m_ShadowFailed = false;
}

bool CViewportEffects::CreateShaders()
{
    if (m_VS)
        return true;
    const ShaderCode *code = Compile("vertex", "", VertexShader, "vs_3_0");
    if (!code || FAILED(HW.pDevice->CreateVertexShader(&code->front(), &m_VS)))
        return false;

    const char *sources[eShaderCount] = {GeometryShader, BlurShader, CompositeShader, FinalShader, SkyShader};
    LPCSTR names[eShaderCount] = {"geometry", "blur", "composite", "final", "sky"};
    for (u32 i = 0; i < eShaderCount; ++i)
    {
        code = Compile(names[i], Common, sources[i], "ps_3_0");
        if (!code || FAILED(HW.pDevice->CreatePixelShader(&code->front(), &m_PS[i])))
            return false;
    }

    const D3DVERTEXELEMENT9 elements[] = {
        {0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
        {0, 16, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
        D3DDECL_END()};
    return SUCCEEDED(HW.pDevice->CreateVertexDeclaration(elements, &m_Declaration)) &&
        SUCCEEDED(HW.pDevice->CreateStateBlock(D3DSBT_ALL, &m_States));
}

bool CViewportEffects::CreateTargets(u32 width, u32 height, D3DFORMAT format)
{
    if (m_Color && m_Width == width && m_Height == height && m_Format == format)
        return true;
    DestroyTargets();
    m_Format = format;
    m_Width = width;
    m_Height = height;
    const u32 w = _max(width / 2, 1u), h = _max(height / 2, 1u);
    return SUCCEEDED(HW.pDevice->CreateTexture(width, height, 1, D3DUSAGE_RENDERTARGET, format, D3DPOOL_DEFAULT, &m_Color, nullptr)) &&
        SUCCEEDED(HW.pDevice->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &m_Geometry[0], nullptr)) &&
        SUCCEEDED(HW.pDevice->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &m_Geometry[1], nullptr));
}

bool CViewportEffects::CreateShadowMap()
{
    if (m_ShadowMap)
        return true;
    if (m_ShadowFailed)
        return false;
    m_ShadowFailed = FAILED(HW.pDevice->CreateTexture(ShadowMapSize, ShadowMapSize, 1, D3DUSAGE_DEPTHSTENCIL, D3DFMT_D24X8, D3DPOOL_DEFAULT, &m_ShadowMap, nullptr)) ||
        FAILED(HW.pDevice->CreateRenderTarget(ShadowMapSize, ShadowMapSize, FormatNULL, D3DMULTISAMPLE_NONE, 0, FALSE, &m_ShadowTarget, nullptr));
    if (m_ShadowFailed)
    {
        Msg("! Viewport effects: shadow map is not supported");
        _RELEASE(m_ShadowMap);
        _RELEASE(m_ShadowTarget);
    }
    return !m_ShadowFailed;
}

bool CViewportEffects::Begin(IDirect3DTexture9 *depth, u32 width, u32 height, D3DFORMAT format)
{
    if (!Settings.enabled || m_Failed || !depth || !width || !height)
        return false;
    if (!CreateShaders() || !CreateTargets(width, height, format == D3DFMT_UNKNOWN ? HW.Caps.fTarget : format))
    {
        Msg("! Viewport effects are disabled: device objects can't be created");
        DestroyDevice();
        m_Failed = true;
        return false;
    }
    m_Depth = depth;
    return true;
}

void CViewportEffects::UpdateShadows()
{
    if (!Settings.lighting || !Settings.shadows || !CreateShadowMap())
        return;

    float distance = Settings.shadowDistance;
    const Fvector sun = SunDirection(Settings);
    Fvector direction;
    direction.invert(sun);

    Fvector center, focus;
    float radius = 0.f, floor = 0.f;
    m_ShadowFocused = Tools && Tools->ShadowFocus(focus, radius, floor) && _valid(radius) && radius > EPS_L;
    if (m_ShadowFocused)
    {
        // A model: the whole map is spent on it and on its shadow on the floor
        distance = _max(radius * 2.2f, 1.f);
        center = focus;
    }
    else
    {
        // Most of the map covers the area in front of the camera.
        Fvector forward = EDevice.m_Camera.GetDirection();
        forward.y = 0;
        forward.normalize_safe();
        center = EDevice.m_Camera.GetPosition();
        center.mad(forward, distance * 0.7f);
    }

    // The center moves by steps of whole texels, otherwise edges crawl with the camera.
    Fvector up;
    up.set(0, _abs(direction.y) > 0.99f ? 0.f : 1.f, _abs(direction.y) > 0.99f ? 1.f : 0.f);
    Fmatrix view;
    view.build_camera_dir(Fvector().set(0, 0, 0), direction, up);
    Fvector light;
    view.transform_tiny(light, center);
    if (!m_ShadowFocused)
    {
        const float step = 2.f * distance / float(ShadowMapSize) * 64.f;
        light.x = floorf(light.x / step) * step;
        light.y = floorf(light.y / step) * step;
        light.z = floorf(light.z / 32.f) * 32.f;
    }

    const u32 time = EDevice.dwTimeGlobal;
    // An animated model moves every frame: its shadow follows it
    if (!m_ShadowFocused && m_ShadowValid && m_ShadowCenter.similar(light) && m_ShadowSun.similar(sun) && fsimilar(m_ShadowDistance, distance) &&
        time - m_ShadowTime < ShadowRefreshTime)
        return;

    view._41 = -light.x;
    view._42 = -light.y;
    view._43 = -light.z + ShadowDepthRange * 0.5f;
    Fmatrix project, full;
    project.build_projection_ortho(distance * 2.f, distance * 2.f, 0.f, ShadowDepthRange);
    full.mul(project, view);

    IDirect3DSurface9 *surface = nullptr;
    if (FAILED(m_ShadowMap->GetSurfaceLevel(0, &surface)))
        return;
    RCache.set_RT(m_ShadowTarget);
    RCache.set_ZB(surface);
    CHK_DX(HW.pDevice->Clear(0, nullptr, D3DCLEAR_ZBUFFER, 0, 1.f, 0));

    Fmatrix savedView = EDevice.mView, savedProject = EDevice.mProject, savedFull = EDevice.mFullTransform;
    EDevice.mView = view;
    EDevice.mProject = project;
    EDevice.mFullTransform = full;
    RCache.set_xform_view(view);
    RCache.set_xform_project(project);
    ::Render->ViewBase.CreateFromMatrix(full, FRUSTUM_P_ALL);
    EDevice.SetRS(D3DRS_FILLMODE, D3DFILL_SOLID);

    m_ShadowPass = true;
    Tools->RenderShadowCasters();
    m_ShadowPass = false;

    EDevice.SetRS(D3DRS_FILLMODE, EDevice.dwFillMode);
    EDevice.mView = savedView;
    EDevice.mProject = savedProject;
    EDevice.mFullTransform = savedFull;
    RCache.set_xform_view(savedView);
    RCache.set_xform_project(savedProject);
    RCache.set_xform_world(Fidentity);
    ::Render->ViewBase.CreateFromMatrix(savedFull, FRUSTUM_P_ALL);
    _RELEASE(surface);

    // World -> shadow texture coordinates
    Fmatrix bias;
    bias.identity();
    bias._11 = 0.5f;
    bias._22 = -0.5f;
    bias._41 = 0.5f + 0.5f / float(ShadowMapSize);
    bias._42 = 0.5f + 0.5f / float(ShadowMapSize);
    m_ShadowMatrix.mul(bias, full);
    m_ShadowCenter = light;
    m_ShadowSun = sun;
    m_ShadowDistance = distance;
    m_ShadowTime = time;
    m_ShadowValid = true;
}

void CViewportEffects::BeginStates()
{
    m_States->Capture();
    IDirect3DDevice9 *device = HW.pDevice;
    device->SetVertexShader(m_VS);
    device->SetVertexDeclaration(m_Declaration);
    device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
    device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    device->SetRenderState(D3DRS_FOGENABLE, FALSE);
    device->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
    device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
    device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    device->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    device->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
    SetConstants();
}

void CViewportEffects::EndStates()
{
    for (u32 i = 0; i < 4; ++i)
        HW.pDevice->SetTexture(i, nullptr);
    m_States->Apply();
}

void CViewportEffects::Bind(u32 stage, IDirect3DBaseTexture9 *texture, bool linear)
{
    const DWORD filter = linear ? D3DTEXF_LINEAR : D3DTEXF_POINT;
    HW.pDevice->SetTexture(stage, texture);
    HW.pDevice->SetSamplerState(stage, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    HW.pDevice->SetSamplerState(stage, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    HW.pDevice->SetSamplerState(stage, D3DSAMP_MINFILTER, filter);
    HW.pDevice->SetSamplerState(stage, D3DSAMP_MAGFILTER, filter);
    HW.pDevice->SetSamplerState(stage, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    HW.pDevice->SetSamplerState(stage, D3DSAMP_MIPMAPLODBIAS, 0);
    HW.pDevice->SetSamplerState(stage, D3DSAMP_SRGBTEXTURE, 0);
}

void CViewportEffects::SetConstants()
{
    const SSettings &s = Settings;
    const Fmatrix &p = EDevice.mProject;
    Fmatrix inverse;
    inverse.invert(EDevice.mView);
    const Fvector sun = SunDirection(s);

    // The lower the sun, the warmer it is.
    const float warm = 1.f - _min(s.sunElevation / 50.f, 1.f);
    const float sunPower = 2.2f * s.sunIntensity;
    const float ambient = 0.95f * s.ambientIntensity;
    const bool shadows = s.lighting && s.shadows && m_ShadowValid;

    float c[21][4] = {};
    auto set = [&c](u32 i, float x, float y, float z, float w) { c[i][0] = x; c[i][1] = y; c[i][2] = z; c[i][3] = w; };
    set(0, 1.f / p._11, 1.f / p._22, p._33, p._43);
    set(1, 1.f / float(m_Width), 1.f / float(m_Height), float(m_Width), float(m_Height));
    set(2, s.aoRadius, s.aoIntensity, p._22 * float(m_Height) * 0.25f, s.ambientOcclusion ? 1.f : 0.f);
    set(3, inverse._11, inverse._12, inverse._13, 0);
    set(4, inverse._21, inverse._22, inverse._23, 0);
    set(5, inverse._31, inverse._32, inverse._33, 0);
    set(6, inverse._41, inverse._42, inverse._43, 0);
    set(7, sun.x, sun.y, sun.z, sunPower);
    set(8, sunPower, sunPower * (0.93f - 0.30f * warm), sunPower * (0.82f - 0.50f * warm), shadows ? 1.f : 0.f);
    set(9, 0.80f * ambient, 0.93f * ambient, 1.12f * ambient, s.lighting ? 1.f : 0.f);
    set(10, 0.46f * ambient, 0.42f * ambient, 0.37f * ambient, 0);
    set(11, 0.90f + 0.25f * warm, 0.97f, 1.08f - 0.35f * warm, s.haze * 0.003f);
    set(12, 0.80f * s.exposure, s.contrast, s.saturation, s.sharpness);
    set(14, s.antialiasing ? 1.f : 0.f, s.transparent ? 1.f : 0.f, 0, 0);
    set(15, float((s.background >> 16) & 0xFF) / 255.f, float((s.background >> 8) & 0xFF) / 255.f, float(s.background & 0xFF) / 255.f, 0);
    const Fmatrix &m = m_ShadowMatrix;
    set(16, m._11, m._21, m._31, m._41);
    set(17, m._12, m._22, m._32, m._42);
    set(18, m._13, m._23, m._33, m._43);
    const float texel = 2.f * m_ShadowDistance / float(ShadowMapSize);
    set(20, 1.6f / float(ShadowMapSize), (0.05f + texel) / ShadowDepthRange, 0.03f + texel * 1.5f, 0);
    HW.pDevice->SetPixelShaderConstantF(0, &c[0][0], 21);
}

void CViewportEffects::Draw(EShader shader, IDirect3DSurface9 *target, u32 width, u32 height)
{
    RCache.set_RT(target);
    HW.pDevice->SetPixelShader(m_PS[shader]);
    const float ox = -1.f / float(width), oy = 1.f / float(height);
    const SVertex quad[4] = {
        {-1.f + ox, 1.f + oy, 0, 1, 0, 0},
        {1.f + ox, 1.f + oy, 0, 1, 1, 0},
        {-1.f + ox, -1.f + oy, 0, 1, 0, 1},
        {1.f + ox, -1.f + oy, 0, 1, 1, 1}};
    HW.pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(SVertex));
}

void CViewportEffects::RenderFloor(float height)
{
    // Big enough to reach the horizon; slightly below the grid, which is drawn over it
    const float size = 2000.f, y = height - 0.004f;
    Fvector quad[4];
    quad[0].set(-size, y, -size);
    quad[1].set(-size, y, size);
    quad[2].set(size, y, size);
    quad[3].set(size, y, -size);
    RCache.set_xform_world(Fidentity);
    EDevice.SetShader(EDevice.m_WireShader);
    const u32 fill = EDevice.dwFillMode;
    EDevice.SetRS(D3DRS_FILLMODE, D3DFILL_SOLID);
    DU_impl.DrawPrimitiveL(D3DPT_TRIANGLEFAN, 2, quad, 4, 0xFF5F6268, FALSE, FALSE);
    EDevice.SetRS(D3DRS_FILLMODE, fill);
}

void CViewportEffects::RenderSky(IDirect3DSurface9 *target, IDirect3DSurface9 *depth)
{
    if (!Settings.lighting || !Settings.sky)
        return;
    BeginStates();
    Draw(eSky, target, m_Width, m_Height);
    EndStates();
}

void CViewportEffects::Apply(IDirect3DSurface9 *target, IDirect3DSurface9 *depth)
{
    IDirect3DSurface9 *color = nullptr, *geometry[2] = {};
    m_Color->GetSurfaceLevel(0, &color);
    m_Geometry[0]->GetSurfaceLevel(0, &geometry[0]);
    m_Geometry[1]->GetSurfaceLevel(0, &geometry[1]);
    const u32 w = _max(m_Width / 2, 1u), h = _max(m_Height / 2, 1u);

    if (Settings.lighting || Settings.ambientOcclusion)
    {
        HW.pDevice->StretchRect(target, nullptr, color, nullptr, D3DTEXF_NONE);
        BeginStates();
        RCache.set_ZB(nullptr);
        Bind(0, m_Depth, false);
        Draw(eGeometry, geometry[0], w, h);
        for (u32 i = 0; i < 2; ++i)
        {
            const float step[4] = {i ? 0.f : 1.f, i ? 1.f : 0.f, 0, 0};
            HW.pDevice->SetPixelShaderConstantF(13, step, 1);
            HW.pDevice->SetTexture(2, nullptr);
            RCache.set_RT(geometry[1 - i]);
            Bind(2, m_Geometry[i], false);
            Draw(eBlur, geometry[1 - i], w, h);
        }
        HW.pDevice->SetTexture(2, nullptr);
        RCache.set_RT(target);
        Bind(1, m_Color, false);
        Bind(2, m_Geometry[0], false);
        Bind(3, m_ShadowMap, true);
        Draw(eComposite, target, m_Width, m_Height);
        EndStates();
    }
    if (Settings.antialiasing || Settings.sharpness > 0.f)
    {
        HW.pDevice->StretchRect(target, nullptr, color, nullptr, D3DTEXF_NONE);
        BeginStates();
        RCache.set_ZB(nullptr);
        Bind(1, m_Color, true);
        Draw(eFinal, target, m_Width, m_Height);
        EndStates();
    }
    RCache.set_RT(target);
    RCache.set_ZB(depth);
    _RELEASE(color);
    _RELEASE(geometry[0]);
    _RELEASE(geometry[1]);
}
