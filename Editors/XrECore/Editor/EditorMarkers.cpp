#include "stdafx.h"
#pragma hdrstop

#include "EditorMarkers.h"
#include "ui_main.h"
#include "../XrEUI/ModernUI.h"

ECORE_API CEditorMarkers Markers;

namespace
{
const u32 CellSize = 64, AtlasColumns = 8, AtlasRows = 4;
const u32 MaxTexts = 500;

const char Common[] = R"(
float4x4 cViewProj : register(c0); // rows are the columns of the matrix
float4 cScreen : register(c4);     // 2/w, 2/h, w, h
float4 cEye : register(c5);        // position, pixel scale
float4 cRight : register(c6);      // camera axis, pixels per unit at the distance 1
float4 cUp : register(c7);
float4 cAccent : register(c8);
float4 cMisc : register(c9);       // time, alpha, proj33, proj43
float4 cBack : register(c14);      // background of the interface
float4 cFade : register(c18);      // distances where markers start and finish to dissolve
struct V { float3 p : POSITION; float4 a : TEXCOORD0; float4 b : TEXCOORD1; float4 c : COLOR0; };
float4 Project(float3 p)
{
    // A little towards the eye: markers lie on the geometry
    float3 d = cEye.xyz - p;
    return mul(cViewProj, float4(p + d * (0.012 / max(length(d), 0.05) + 0.0006), 1));
}
)";

// Softly compares with the depth of the scene: 1 - before it, 0 - behind
const char Occlusion[] = R"(
sampler2D sDepth : register(s1);
float4 cScreen : register(c4);
float4 cMisc : register(c9);
float4 cFade : register(c18);      // start, end of distances, depth is available
float SceneDistance(float2 ndc)
{
    float z = tex2Dlod(sDepth, float4(ndc * float2(0.5, -0.5) + 0.5 + cScreen.xy * 0.25, 0, 0)).r;
    return z < 1 ? cMisc.w / (z - cMisc.z) : 1e6;
}
float Visible(float2 ndc, float w, float bias, float soft)
{
    return cFade.z > 0.5 ? saturate((SceneDistance(ndc) - w + bias) / soft + 0.5) : 1;
}
float Far(float w) { return 1 - smoothstep(cFade.x, cFade.y, w); }
)";

const char LineVS[] = R"(
struct O { float4 p : POSITION; float4 c : COLOR0; float2 s : TEXCOORD0; float4 q : TEXCOORD1; };
O main(V i)
{
    // a: other end, side; b: end index, width
    float4 p = Project(i.p), q = Project(i.a.xyz);
    const float w = 0.05;
    if (p.w < w) p = lerp(p, q, saturate((w - p.w) / max(q.w - p.w, 1e-4)));
    if (q.w < w) q = lerp(q, p, saturate((w - q.w) / max(p.w - q.w, 1e-4)));
    float2 d = (q.xy / max(q.w, 1e-4) - p.xy / max(p.w, 1e-4)) * cScreen.zw;
    d = normalize(d + float2(1e-5, 0)) * (i.b.x > 0.5 ? -1 : 1);
    float width = i.b.y * cEye.w, half_ = width * 0.5 + 1;
    O o;
    o.p = p;
    o.p.xy += float2(-d.y, d.x) * i.a.w * half_ * cScreen.xy * p.w;
    o.s = float2(i.a.w * half_, width * 0.5);
    o.q = o.p;
    o.c = i.c;
    return o;
}
)";
const char LinePS[] = R"(
float4 main(float4 c : COLOR0, float2 s : TEXCOORD0, float4 q : TEXCOORD1) : COLOR
{
    float seen = Visible(q.xy / q.w, q.w, 0.06 + q.w * 0.004, 0.25 + q.w * 0.02);
    c.a *= saturate(s.y + 0.5 - abs(s.x)) * lerp(0.07, 1, seen) * Far(q.w);
    return c;
}
)";

const char IconVS[] = R"(
struct O { float4 p : POSITION; float4 c : COLOR0; float4 t : TEXCOORD0; float4 u : TEXCOORD1; float4 q : TEXCOORD2; };
O main(V i)
{
    // a: corner, world radius, selected; b: cell of the atlas, pixel limit scale
    float4 p = Project(i.p);
    float r = i.a.z * cRight.w / max(p.w, 0.05);
    float s = cEye.w;
    r = clamp(r, 3.6 * s, 18.0 * s * i.b.z);
    r *= 1 + 0.18 * i.a.w;
    float quad = r * 1.55 + 3 * s;
    O o;
    o.p = p;
    o.p.xy += i.a.xy * float2(1, -1) * quad * cScreen.xy * p.w;
    o.t = float4(i.a.xy * quad / r, r, i.a.w);
    // Icons dissolve at a distance and right before the eye
    o.u = float4(i.b.xy, (1 - smoothstep(cFade.x, cFade.y, p.w)) * smoothstep(0.25, 1.1, p.w), s);
    o.q = float4(p.xy / max(p.w, 1e-3), p.w, r);
    o.c = i.c;
    return o;
}
)";
const char IconPS[] = R"(
sampler2D sAtlas : register(s0);
float4 cAccent : register(c8);
float4 cBack : register(c14);
float4 main(float4 c : COLOR0, float4 t : TEXCOORD0, float4 u : TEXCOORD1, float4 q : TEXCOORD2) : COLOR
{
    // The icon is hidden as a whole: the depth is taken around its middle
    float seen = Visible(q.xy, q.z, 0.3, 0.6) * 2;
    const float2 around[8] = { float2(1, 0), float2(-1, 0), float2(0, 1), float2(0, -1), float2(0.7, 0.7), float2(-0.7, 0.7), float2(0.7, -0.7), float2(-0.7, -0.7) };
    for (int k = 0; k < 8; ++k)
        seen += Visible(q.xy + around[k] * q.w * 1.6 * cScreen.xy, q.z, 0.3, 0.6);
    seen /= 10;
    // Behind walls only the nearest ones stay as ghosts
    float ghost = 0.20 * smoothstep(60, 12, q.z);
    float shown = lerp(ghost, 1, smoothstep(0, 1, seen));
    float r = t.z, d = length(t.xy), px = 1 / r;
    float detail = smoothstep(5.5, 8.5, r / u.w);
    // Disc of the interface with a colored rim, at a distance it becomes a dot
    float disc = saturate((1 - d) * r + 0.5);
    float rim = saturate((1 - abs(d - 0.93) / 0.075) * 0.075 * r + 0.5);
    float3 back = lerp(lerp(cBack.rgb, c.rgb, 0.16), c.rgb * 0.8, t.w);
    float3 color = lerp(c.rgb, back, detail);
    color = lerp(color, c.rgb, rim * detail);
    float alpha = disc * lerp(0.95, 0.88, detail);
    // Signed distance of the glyph
    float2 g = t.xy / 0.62;
    float inside = all(abs(g) < 1) ? 1 : 0;
    float2 uv = u.xy + (g * 0.5 + 0.5) * float2(1.0 / 8, 1.0 / 4);
    float dist = tex2Dlod(sAtlas, float4(uv, 0, 0)).r;
    float edge = max(fwidth(dist), 0.004) * 0.8;
    float glyph = smoothstep(0.5 - edge, 0.5 + edge, dist) * detail * inside;
    color = lerp(color, lerp(lerp(c.rgb, 1, 0.55), 1, t.w), glyph);
    // Halo: dark under usual icons, accent under selected ones
    float halo = exp(-max(d - 1, 0) * 4.5) * (1 - disc);
    float3 glow = lerp(float3(0, 0, 0), cAccent.rgb, t.w);
    float haloAlpha = halo * lerp(0.35, 0.85, t.w);
    float a = alpha + haloAlpha * (1 - alpha);
    color = (color * alpha + glow * haloAlpha * (1 - alpha)) / max(a, 1e-3);
    return float4(color, a * u.z * shown * c.a);
}
)";

const char VolumeVS[] = R"(
float4x3 cWorld : register(c10);
struct O { float4 p : POSITION; float3 w : TEXCOORD0; float3 n : TEXCOORD1; float3 l : TEXCOORD2; float4 s : TEXCOORD3; };
O main(V i)
{
    O o;
    o.w = mul(float4(i.p, 1), cWorld);
    o.n = normalize(mul(float4(i.a.xyz, 0), cWorld));
    o.l = i.p;
    o.p = mul(cViewProj, float4(o.w, 1));
    o.s = o.p;
    return o;
}
)";
const char VolumePS[] = R"(
float4 cEye : register(c5);
float4 cColor : register(c15);   // rgb, selected
float4 cSize : register(c16);    // size of the box, 1 - sphere
float4 cDepth : register(c17);   // visibility, side
float Grid(float2 p, float width)
{
    float2 w = max(fwidth(p), 1e-4);
    float2 g = abs(frac(p - 0.5) - 0.5) / w;
    float far_ = saturate(1.4 - max(w.x, w.y) * 5);
    return saturate(width + 0.5 - min(g.x, g.y)) * far_;
}
float4 main(float3 w : TEXCOORD0, float3 n : TEXCOORD1, float3 l : TEXCOORD2, float4 s : TEXCOORD3) : COLOR
{
    float3 toEye = cEye.xyz - w;
    float dist = length(toEye);
    toEye /= max(dist, 1e-3);
    n = normalize(n);
    float facing = abs(dot(n, toEye));
    float sel = cColor.a, front = cDepth.y;
    float light = 0, fill = 0;
    if (cSize.w > 0.5)
    {
        // Sphere: bright silhouette, thin meridians
        float rim = pow(1 - facing, 3);
        light = rim * 0.75;
        fill = 0.035 + rim * 0.10;
        float2 angles = float2(atan2(l.z, l.x), asin(clamp(l.y, -1, 1))) * (12 / 3.14159265);
        light += Grid(angles, 0.4) * 0.26 * saturate(1 - abs(l.y) * 0.9);
        float equator = abs(l.y) / max(fwidth(l.y), 1e-5);
        light += saturate(1.5 - equator) * 0.5;
    }
    else
    {
        // Box: bright edges with a soft inner glow, faint meters
        float3 size = cSize.xyz, m = abs(l);
        float2 p, e;
        if (m.x > m.y && m.x > m.z) { p = l.zy * size.zy; e = (0.5 - m.zy) * size.zy; }
        else if (m.y > m.z) { p = l.xz * size.xz; e = (0.5 - m.xz) * size.xz; }
        else { p = l.xy * size.xy; e = (0.5 - m.xy) * size.xy; }
        float edge = min(e.x, e.y);
        float px = max(fwidth(edge), 1e-4);
        light = saturate(1.8 - edge / px) * 0.95;
        float soft = min(size.x, min(size.y, size.z)) * 0.18 + 0.05;
        fill = 0.045 + 0.13 * exp(-edge / soft);
        light += Grid(p, 0.35) * 0.13;
    }
    // Light where the volume crosses the scene
    float cross_ = 0, seen = 1;
    if (cFade.z > 0.5)
    {
        float scene = SceneDistance(s.xy / s.w);
        float gap = abs(scene - s.w);
        float reach = 0.12 + s.w * 0.012;
        cross_ = pow(saturate(1 - gap / reach), 2);
        // The part behind the geometry is a faint shadow with a soft border
        seen = saturate((scene - s.w) / (0.2 + s.w * 0.02) + 0.5);
    }
    light += cross_ * 0.9;
    float fade = (1 - 0.45 * smoothstep(60, 250, dist)) * Far(dist) * cDepth.x * lerp(0.13, 1, seen);
    // The wall right before the eye does not cover the view
    float near_ = saturate(dist / 3 - 0.1);
    float pulse = 1 + sel * (0.25 + 0.2 * sin(cMisc.x * 3));
    float a = saturate((fill * (1 + sel) * near_ + light * lerp(0.75, 1, sel)) * fade * pulse);
    a *= lerp(0.42, 1, front);
    float3 color = lerp(cColor.rgb, 1, saturate(light * 0.35 + cross_ * 0.3));
    return float4(color, a);
}
)";

const char CellVS[] = R"(
struct O { float4 p : POSITION; float4 c : COLOR0; float4 t : TEXCOORD0; float4 d : TEXCOORD1; };
O main(V i)
{
    // a: corner -1..1, links left+2*forward, right+2*back; b: fade
    O o;
    o.p = Project(i.p);
    o.t = i.a;
    o.d = float4(o.p.xyw, i.b.x);
    o.c = i.c;
    return o;
}
)";
const char CellPS[] = R"(
float Box(float2 p, float2 b, float r) { float2 q = abs(p) - b + r; return length(max(q, 0)) + min(max(q.x, q.y), 0) - r; }
float4 main(float4 c : COLOR0, float4 t : TEXCOORD0, float4 d : TEXCOORD1) : COLOR
{
    float2 p = t.xy;
    float px = max(fwidth(p.x), fwidth(p.y));
    float left = fmod(t.z, 2) > 0.5 ? 1 : 0, forward_ = t.z > 1.5 ? 1 : 0;
    float right = fmod(t.w, 2) > 0.5 ? 1 : 0, back = t.w > 1.5 ? 1 : 0;
    // Rounded tile
    float tile = Box(p, 0.86, 0.26);
    float inside = saturate(0.5 - tile / px);
    float border = saturate(1.2 - abs(tile + 0.05) / max(px, 0.035));
    // Bridges to linked neighbours
    float link = 0;
    link = max(link, left * saturate(0.5 - Box(p - float2(-0.93, 0), float2(0.12, 0.2), 0.02) / px));
    link = max(link, right * saturate(0.5 - Box(p - float2(0.93, 0), float2(0.12, 0.2), 0.02) / px));
    link = max(link, forward_ * saturate(0.5 - Box(p - float2(0, 0.93), float2(0.2, 0.12), 0.02) / px));
    link = max(link, back * saturate(0.5 - Box(p - float2(0, -0.93), float2(0.2, 0.12), 0.02) / px));
    // Sides without a link are the border of the walkable area
    float wall = 0;
    wall = max(wall, (1 - left) * smoothstep(-0.45, -0.95, p.x));
    wall = max(wall, (1 - right) * smoothstep(0.45, 0.95, p.x));
    wall = max(wall, (1 - forward_) * smoothstep(0.45, 0.95, p.y));
    wall = max(wall, (1 - back) * smoothstep(-0.45, -0.95, p.y));
    float3 warm = float3(1.0, 0.56, 0.20);
    float3 color = lerp(c.rgb, warm, wall);
    float far_ = smoothstep(0.35, 0.9, px);
    float a = inside * (0.16 + 0.34 * c.a + wall * 0.34) + border * inside * (0.34 + wall * 0.4) + link * (1 - inside) * 0.5;
    // At a distance a cell is a flat spot
    a = lerp(a, 0.24 + 0.3 * c.a + (left + right + forward_ + back < 3.5 ? 0.2 : 0), far_);
    return float4(lerp(color, 1, border * 0.15 * (1 - far_)), saturate(a) * d.w * lerp(0.05, 1, Visible(d.xy / d.z, d.z, 0.08 + d.z * 0.004, 0.16 + d.z * 0.008)));
}
)";

const char FlatVS[] = R"(
struct O { float4 p : POSITION; float4 c : COLOR0; float4 q : TEXCOORD0; };
O main(V i) { O o; o.p = o.q = Project(i.p); o.c = i.c; return o; }
)";
const char FlatPS[] = R"(
float4 main(float4 c : COLOR0, float4 q : TEXCOORD0) : COLOR
{
    c.a *= lerp(0.08, 1, Visible(q.xy / q.w, q.w, 0.05 + q.w * 0.004, 0.2 + q.w * 0.015)) * Far(q.w);
    return c;
}
)";

typedef xr_vector<DWORD> ShaderCode;
const ShaderCode *Compile(LPCSTR name, const char *common, const char *source, LPCSTR profile)
{
    // Compiled once per run: instances are recreated together with the device
    static xr_map<xr_string, ShaderCode> cache;
    auto cached = cache.find(name);
    if (cached != cache.end())
        return &cached->second;
    xr_string text = common;
    text += source;
    ID3DXBuffer *code = nullptr, *errors = nullptr;
    const HRESULT result = D3DXCompileShader(text.c_str(), UINT(text.size()), nullptr, nullptr, "main", profile, 0, &code, &errors, nullptr);
    if (FAILED(result))
        Msg("! Editor markers: shader '%s' failed (0x%08X): %s", name, u32(result), errors ? (LPCSTR)errors->GetBufferPointer() : "");
    _RELEASE(errors);
    if (FAILED(result) || !code)
        return nullptr;
    ShaderCode &binary = cache[name];
    binary.resize(code->GetBufferSize() / sizeof(DWORD));
    CopyMemory(&binary.front(), code->GetBufferPointer(), binary.size() * sizeof(DWORD));
    _RELEASE(code);
    return &binary;
}

// Glyphs are the vector icons of the interface
const char *GlyphNames[CEditorMarkers::icCount] = {
    "cls_object", "Star", "cls_spawn", "marker_monster", "cls_glow", "marker_item", "marker_weapon", "marker_physics", "cls_light", "marker_zone", "Exit", "Home",
    "marker_vehicle", "marker_box", "cls_aimap", "cls_light", "cls_sound_src", "Sun", "Pin", "cls_fog", "marker_flag", "cls_ps", "cls_ps", "marker_cover"};

const char *GlyphPath(const char *name)
{
    static const struct { const char *name, *path; } own[] = {
        {"marker_monster", "O 12 14 5 O 5 8 2 O 10 5 2 O 15 5 2 O 19 8 2"},
        {"marker_item", "M 5 8 L 19 8 L 20 21 L 4 21 Z M 8 8 L 9 4 L 15 4 L 16 8"},
        {"marker_weapon", "M 2 8 L 21 8 L 21 12 L 12 12 L 10 16 L 7 16 L 8 12 L 5 12 L 4 18 L 2 18 Z"},
        {"marker_physics", "O 8 16 5 M 12 4 L 20 4 L 20 12 L 12 12 Z"},
        {"marker_zone", "M 4 8 L 4 4 L 8 4 M 16 4 L 20 4 L 20 8 M 20 16 L 20 20 L 16 20 M 8 20 L 4 20 L 4 16 M 9 12 L 15 12 M 12 9 L 12 15"},
        {"marker_vehicle", "M 2 16 L 2 12 L 6 11 L 9 6 L 16 6 L 19 11 L 22 12 L 22 16 Z O 7 17 2 O 17 17 2"},
        {"marker_box", "M 3 7 L 21 7 L 21 20 L 3 20 Z M 3 12 L 21 12 M 10 10 L 14 10 L 14 14 L 10 14 Z"},
        {"marker_flag", "M 6 22 L 6 3 L 19 5 L 15 9 L 19 13 L 6 13"},
        {"marker_cover", "M 12 2 L 20 5 L 20 12 L 17 18 L 12 22 L 7 18 L 4 12 L 4 5 Z"}};
    for (const auto &icon : own)
        if (!strcmp(icon.name, name))
            return icon.path;
    return ModernUI::IconPath(name);
}

struct SSegment
{
    float ax, ay, bx, by;
};

void ParsePath(const char *path, xr_vector<SSegment> &segments, xr_vector<Fvector> &circles)
{
    float x = 0, y = 0, sx = 0, sy = 0;
    while (path && *path)
    {
        const char command = *path++;
        char *end = nullptr;
        if (command == 'Z')
            segments.push_back({x, y, sx, sy});
        if (command != 'M' && command != 'L' && command != 'O')
            continue;
        const float nx = strtof(path, &end);
        path = end;
        const float ny = strtof(path, &end);
        path = end;
        if (command == 'O')
        {
            circles.push_back(Fvector().set(nx, ny, strtof(path, &end)));
            path = end;
            continue;
        }
        if (command == 'L')
            segments.push_back({x, y, nx, ny});
        else
        {
            sx = nx;
            sy = ny;
        }
        x = nx;
        y = ny;
    }
}

float SegmentDistance(const SSegment &s, float x, float y)
{
    const float dx = s.bx - s.ax, dy = s.by - s.ay, length = dx * dx + dy * dy;
    float t = length > 0.f ? ((x - s.ax) * dx + (y - s.ay) * dy) / length : 0.f;
    clamp(t, 0.f, 1.f);
    return _sqrt(_sqr(x - s.ax - dx * t) + _sqr(y - s.ay - dy * t));
}

// Colors of old drawing often have no alpha
u32 Opaque(u32 color)
{
    return color_get_A(color) ? color : color | 0xFF000000;
}

void ToFloat(u32 color, float *out)
{
    out[0] = float(color_get_R(color)) / 255.f;
    out[1] = float(color_get_G(color)) / 255.f;
    out[2] = float(color_get_B(color)) / 255.f;
    out[3] = float(color_get_A(color)) / 255.f;
}
}

CEditorMarkers::CEditorMarkers()
    : m_Declaration(nullptr), m_States(nullptr), m_Mesh(nullptr), m_Atlas(nullptr), m_Depth(nullptr), m_Width(1), m_Height(1), m_Accent(0xFFD12932), m_Scale(1.f), m_Alpha(1.f), m_Owner(nullptr), m_Blocked(nullptr), m_BlockedTime(0), m_Highlight(nullptr), m_HighlightPhase(0.f), m_Clicked(false), m_EmptyClick(false), m_Active(false), m_Failed(false)
{
    ZeroMemory(&m_Hovered, sizeof(m_Hovered));
    m_ViewMin.set(0, 0);
    m_ViewMax.set(1, 1);
    ZeroMemory(m_VS, sizeof(m_VS));
    ZeroMemory(m_PS, sizeof(m_PS));
}

CEditorMarkers::~CEditorMarkers()
{
}

void CEditorMarkers::DestroyDevice()
{
    for (u32 i = 0; i < eShaderCount; ++i)
    {
        _RELEASE(m_VS[i]);
        _RELEASE(m_PS[i]);
    }
    _RELEASE(m_Declaration);
    _RELEASE(m_States);
    _RELEASE(m_Atlas);
    _RELEASE(m_Mesh);
    m_Depth = nullptr;
    m_Active = false;
    m_Failed = false;
}

bool CEditorMarkers::CreateAtlas()
{
    if (m_Atlas)
        return true;
    if (FAILED(HW.pDevice->CreateTexture(CellSize * AtlasColumns, CellSize * AtlasRows, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &m_Atlas, nullptr)))
        return false;
    D3DLOCKED_RECT lock;
    if (FAILED(m_Atlas->LockRect(0, &lock, nullptr, 0)))
        return false;
    for (u32 icon = 0; icon < AtlasColumns * AtlasRows; ++icon)
    {
        xr_vector<SSegment> segments;
        xr_vector<Fvector> circles;
        if (icon < icCount)
            ParsePath(GlyphPath(GlyphNames[icon]), segments, circles);
        for (u32 y = 0; y < CellSize; ++y)
        {
            u32 *row = (u32 *)((u8 *)lock.pBits + (icon / AtlasColumns * CellSize + y) * lock.Pitch) + icon % AtlasColumns * CellSize;
            for (u32 x = 0; x < CellSize; ++x)
            {
                // Glyphs occupy 24x24 units, there is a margin around them
                const float px = (float(x) + 0.5f) / CellSize * 28.f - 2.f, py = (float(y) + 0.5f) / CellSize * 28.f - 2.f;
                float distance = 100.f;
                for (const SSegment &s : segments)
                    distance = _min(distance, SegmentDistance(s, px, py));
                for (const Fvector &c : circles)
                    distance = _min(distance, _abs(_sqrt(_sqr(px - c.x) + _sqr(py - c.y)) - c.z));
                // Half of the stroke is at the middle of the range
                float value = 0.5f + (1.15f - distance) * 0.22f;
                clamp(value, 0.f, 1.f);
                const u32 v = u32(value * 255.f + 0.5f);
                row[x] = 0xFF000000 | v << 16 | v << 8 | v;
            }
        }
    }
    m_Atlas->UnlockRect(0);
    return true;
}

bool CEditorMarkers::CreateDevice()
{
    if (m_Failed)
        return false;
    if (m_VS[0])
        return true;
    m_Failed = true;
    static const char *names[] = {"line", "icon", "volume", "cell", "flat"};
    static const char *vertex[] = {LineVS, IconVS, VolumeVS, CellVS, FlatVS};
    static const char *pixel[] = {LinePS, IconPS, VolumePS, CellPS, FlatPS};
    for (u32 i = 0; i < eShaderCount; ++i)
    {
        const ShaderCode *vs = Compile((xr_string(names[i]) + ".vs").c_str(), Common, vertex[i], "vs_3_0");
        const ShaderCode *ps = Compile((xr_string(names[i]) + ".ps").c_str(), Occlusion, pixel[i], "ps_3_0");
        if (!vs || !ps || FAILED(HW.pDevice->CreateVertexShader(&vs->front(), &m_VS[i])) || FAILED(HW.pDevice->CreatePixelShader(&ps->front(), &m_PS[i])))
            return false;
    }
    static const D3DVERTEXELEMENT9 elements[] = {
        {0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
        {0, 12, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
        {0, 28, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 1},
        {0, 44, D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0},
        D3DDECL_END()};
    if (FAILED(HW.pDevice->CreateVertexDeclaration(elements, &m_Declaration)) || FAILED(HW.pDevice->CreateStateBlock(D3DSBT_ALL, &m_States)) || !CreateAtlas())
        return false;

    m_SphereMesh.clear();
    m_BoxMesh.clear();
    const auto push = [](xr_vector<SVertex> &mesh, const Fvector &p, const Fvector &n) {
        SVertex v = {};
        v.p = p;
        v.a[0] = n.x;
        v.a[1] = n.y;
        v.a[2] = n.z;
        mesh.push_back(v);
    };
    const int segments = 40, rings = 20;
    const auto point = [=](int s, int r) {
        const float a = float(s) / segments * PI_MUL_2, b = float(r) / rings * PI - PI_DIV_2;
        return Fvector().set(_cos(a) * _cos(b), _sin(b), _sin(a) * _cos(b));
    };
    for (int r = 0; r < rings; ++r)
        for (int s = 0; s < segments; ++s)
        {
            const Fvector a = point(s, r), b = point(s + 1, r), c = point(s + 1, r + 1), d = point(s, r + 1);
            for (const Fvector &p : {a, d, c, a, c, b})
                push(m_SphereMesh, p, p);
        }
    for (int axis = 0; axis < 3; ++axis)
        for (int side = -1; side <= 1; side += 2)
        {
            Fvector n = {0, 0, 0}, u = {0, 0, 0}, v;
            (&n.x)[axis] = float(side);
            (&u.x)[(axis + 1) % 3] = 1.f;
            v.crossproduct(n, u);
            const auto corner = [&](float x, float y) { return Fvector().set(n.x + u.x * x + v.x * y, n.y + u.y * x + v.y * y, n.z + u.z * x + v.z * y).mul(0.5f); };
            for (const Fvector &p : {corner(-1, -1), corner(-1, 1), corner(1, 1), corner(-1, -1), corner(1, 1), corner(1, -1)})
                push(m_BoxMesh, p, n);
        }
    const u32 bytes = u32(m_SphereMesh.size() + m_BoxMesh.size()) * sizeof(SVertex);
    u8 *data = nullptr;
    if (FAILED(HW.pDevice->CreateVertexBuffer(bytes, D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &m_Mesh, nullptr)) || FAILED(m_Mesh->Lock(0, 0, (void **)&data, 0)))
        return false;
    CopyMemory(data, &m_SphereMesh.front(), m_SphereMesh.size() * sizeof(SVertex));
    CopyMemory(data + m_SphereMesh.size() * sizeof(SVertex), &m_BoxMesh.front(), m_BoxMesh.size() * sizeof(SVertex));
    m_Mesh->Unlock();
    m_Failed = false;
    return true;
}

void CEditorMarkers::Begin(IDirect3DTexture9 *depth, u32 width, u32 height)
{
    m_Texts.clear();
    m_Alpha = 1.f;
    m_Owner = nullptr;
    m_Active = CreateDevice();
    if (strstr(GetCommandLineA(), "-old_markers")) m_Active = false; //DBG
    if (!m_Active)
        return;
    m_Lines.clear();
    m_Icons.clear();
    m_Picks.clear();
    m_Cells.clear();
    m_Flat.clear();
    m_Volumes.clear();
    m_Depth = nullptr;
    if (depth)
    {
        D3DSURFACE_DESC desc;
        if (SUCCEEDED(depth->GetLevelDesc(0, &desc)) && desc.Format == (D3DFORMAT)MAKEFOURCC('I', 'N', 'T', 'Z'))
            m_Depth = depth;
    }
    m_Width = _max(width, 1u);
    m_Height = _max(height, 1u);
    m_Scale = _max(0.5f, EDevice.m_ScreenQuality);
    if (ImGui::GetCurrentContext())
    {
        const ImVec4 accent = ImGui::GetStyle().Colors[ImGuiCol_CheckMark];
        m_Accent = color_rgba(u32(accent.x * 255.f), u32(accent.y * 255.f), u32(accent.z * 255.f), 255);
    }
}

u32 CEditorMarkers::Faded(u32 color) const
{
    return m_Alpha >= 1.f ? color : subst_alpha(color, u32(color_get_A(color) * clampr(m_Alpha, 0.f, 1.f)));
}

void CEditorMarkers::Icon(const Fvector &position, EIcon icon, u32 color, bool selected, float leg, float size)
{
    color = Opaque(color);
    const float distance = EDevice.vCameraPosition.distance_to(position);
    Fvector top = position;
    top.y += leg;
    if (leg > 0.05f && distance < 160.f)
    {
        const u32 alpha = u32(170.f * (1.f - distance / 160.f));
        Line(position, top, subst_alpha(color, alpha), 1.4f);
    }
    float highlight = selected ? 1.f : 0.f;
    if (m_Owner)
    {
        m_Picks.push_back({m_Owner, top, size, m_Alpha, 0.f});
        if (m_Owner == m_Highlight)
            highlight = _max(highlight, m_HighlightPhase * 0.75f);
    }
    static const float corners[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}};
    for (const auto &corner : corners)
    {
        SVertex v;
        v.p = top;
        v.a[0] = corner[0];
        v.a[1] = corner[1];
        v.a[2] = 0.38f * size;
        v.a[3] = highlight;
        v.b[0] = float(icon % AtlasColumns) / AtlasColumns;
        v.b[1] = float(icon / AtlasColumns) / AtlasRows;
        v.b[2] = size;
        v.b[3] = 0.f;
        v.color = Faded(selected ? m_Accent : color);
        m_Icons.push_back(v);
    }
}

bool CEditorMarkers::UpdateHover(const Fvector2 &min, const Fvector2 &max, const Fvector2 &mouse, bool enabled, bool clicked)
{
    m_ViewMin = min;
    m_ViewMax = max;
    const float dt = ImGui::GetIO().DeltaTime;
    const void *previous = m_Hovered.owner;
    m_Hovered.owner = nullptr;
    if (enabled)
    {
        const Fmatrix &m = EDevice.mFullTransform;
        const float width = max.x - min.x, height = max.y - min.y, scale = EDevice.mProject._22 * height * 0.5f;
        float nearest = flt_max;
        for (const SPick &pick : m_Picks)
        {
            if (pick.alpha < 0.3f || (pick.owner == m_Blocked && ::GetTickCount() - m_BlockedTime < 350))
                continue;
            const Fvector &p = pick.position;
            const float w = p.x * m._14 + p.y * m._24 + p.z * m._34 + m._44;
            // Far dots and those right before the eye are dissolved
            if (w < 0.6f || w > EDevice.RadiusRender * 0.8f || w >= nearest)
                continue;
            const float x = min.x + ((p.x * m._11 + p.y * m._21 + p.z * m._31 + m._41) / w * 0.5f + 0.5f) * width;
            const float y = min.y + (0.5f - (p.x * m._12 + p.y * m._22 + p.z * m._32 + m._42) / w * 0.5f) * height;
            float radius = 0.38f * pick.size * scale / w;
            clamp(radius, 3.6f, 18.f * pick.size);
            // Small dots are easier to hit, the hovered one does not slip away
            const float reach = _max(radius, 7.f) + (pick.owner == previous ? 3.f : 1.f);
            if (_sqr(mouse.x - x) + _sqr(mouse.y - y) > reach * reach)
                continue;
            nearest = w;
            m_Hovered = pick;
            m_Hovered.pixels = radius * 1.2f;
        }
    }
    if (m_Hovered.owner && m_Hovered.owner != m_Highlight)
    {
        m_Highlight = m_Hovered.owner;
        m_HighlightPhase = 0.f;
    }
    const float phase = ModernUI::Step(m_HighlightPhase, m_Hovered.owner ? 1.f : 0.f, 16.f);
    if (phase != m_HighlightPhase)
    {
        m_HighlightPhase = phase;
        UI->RedrawScene();
    }
    (void)dt;
    if (clicked && enabled)
    {
        m_Clicked = m_Hovered.owner != nullptr;
        m_EmptyClick = !m_Clicked;
    }
    return m_Hovered.owner != nullptr;
}

void CEditorMarkers::Block(const void *owner)
{
    m_Blocked = owner;
    m_BlockedTime = ::GetTickCount();
    m_Hovered.owner = nullptr;
    m_Clicked = false;
}

bool CEditorMarkers::TakeClick(bool &empty)
{
    const bool clicked = m_Clicked;
    empty = m_EmptyClick;
    m_Clicked = m_EmptyClick = false;
    return clicked;
}

void CEditorMarkers::Line(const Fvector &a, const Fvector &b, u32 color, float width)
{
    color = Faded(Opaque(color));
    static const float corners[6][2] = {{0, -1}, {0, 1}, {1, 1}, {0, -1}, {1, 1}, {1, -1}};
    for (const auto &corner : corners)
    {
        const bool end = corner[0] > 0.5f;
        SVertex v;
        v.p = end ? b : a;
        const Fvector &other = end ? a : b;
        v.a[0] = other.x;
        v.a[1] = other.y;
        v.a[2] = other.z;
        v.a[3] = corner[1];
        v.b[0] = corner[0];
        v.b[1] = width;
        v.b[2] = v.b[3] = 0.f;
        v.color = color;
        m_Lines.push_back(v);
    }
}

void CEditorMarkers::Arrow(const Fvector &a, const Fvector &b, float head, u32 color, float width)
{
    Fvector d, side, up;
    d.sub(b, a);
    const float length = d.magnitude();
    if (length < EPS_L)
        return;
    d.div(length);
    head = _min(head, length * 0.4f);
    Fvector base;
    base.mad(b, d, -head);
    Line(a, base, color, width);
    // A filled cone of four faces
    Fvector helper = {0, 1, 0};
    if (_abs(d.y) > 0.95f)
        helper.set(1, 0, 0);
    side.crossproduct(helper, d).normalize();
    up.crossproduct(d, side);
    Fvector ring[4];
    for (int i = 0; i < 4; ++i)
    {
        ring[i].mad(base, side, (i == 0 ? 1.f : i == 2 ? -1.f : 0.f) * head * 0.36f);
        ring[i].mad(up, (i == 1 ? 1.f : i == 3 ? -1.f : 0.f) * head * 0.36f);
    }
    for (int i = 0; i < 4; ++i)
    {
        const Fvector triangle[3] = {b, ring[i], ring[(i + 1) % 4]};
        Triangles(triangle, 3, Opaque(color));
    }
}

void CEditorMarkers::Circle(const Fvector &center, const Fvector &normal, float radius, u32 color, float width)
{
    Fvector u, v, helper = {0, 1, 0};
    if (_abs(normal.y) > 0.95f)
        helper.set(1, 0, 0);
    u.crossproduct(helper, normal).normalize();
    v.crossproduct(normal, u);
    const int segments = 48;
    Fvector previous;
    for (int i = 0; i <= segments; ++i)
    {
        const float a = float(i) / segments * PI_MUL_2;
        Fvector p;
        p.mad(center, u, _cos(a) * radius);
        p.mad(v, _sin(a) * radius);
        if (i)
            Line(previous, p, color, width);
        previous = p;
    }
}

void CEditorMarkers::Brackets(const Fmatrix &world, const Fvector &center, const Fvector &size, u32 color)
{
    for (int corner = 0; corner < 8; ++corner)
    {
        const Fvector sign = {corner & 1 ? 1.f : -1.f, corner & 2 ? 1.f : -1.f, corner & 4 ? 1.f : -1.f};
        Fvector p = {center.x + sign.x * size.x * 0.5f, center.y + sign.y * size.y * 0.5f, center.z + sign.z * size.z * 0.5f}, from;
        world.transform_tiny(from, p);
        for (int axis = 0; axis < 3; ++axis)
        {
            Fvector q = p, to;
            const float side = (&size.x)[axis];
            if (side < EPS_L)
                continue;
            // Corners of big boxes are not longer than those of houses
            const float scale = Fvector().set(world.m[axis][0], world.m[axis][1], world.m[axis][2]).magnitude();
            (&q.x)[axis] -= (&sign.x)[axis] * _min(side * 0.24f, 2.5f / _max(scale, EPS_L));
            world.transform_tiny(to, q);
            Line(from, to, color, 2.2f);
        }
    }
}

void CEditorMarkers::Volume(const Fmatrix &world, bool sphere, u32 color, bool selected)
{
    SVolume volume;
    volume.world = world;
    volume.color = color;
    volume.sphere = sphere;
    volume.selected = selected;
    volume.alpha = m_Alpha;
    volume.distance = EDevice.vCameraPosition.distance_to_sqr(world.c);
    m_Volumes.push_back(volume);
}

void CEditorMarkers::Triangles(const Fvector *vertices, u32 count, u32 color)
{
    for (u32 i = 0; i < count; ++i)
    {
        SVertex v = {};
        v.p = vertices[i];
        v.color = Faded(color);
        m_Flat.push_back(v);
    }
}

void CEditorMarkers::Cell(const Fvector &p00, const Fvector &p10, const Fvector &p11, const Fvector &p01, u32 links, u32 color, float fade)
{
    const Fvector *points[6] = {&p11, &p10, &p00, &p00, &p01, &p11};
    static const float corners[6][2] = {{1, 1}, {1, -1}, {-1, -1}, {-1, -1}, {-1, 1}, {1, 1}};
    for (int i = 0; i < 6; ++i)
    {
        SVertex v;
        v.p = *points[i];
        v.a[0] = corners[i][0];
        v.a[1] = corners[i][1];
        v.a[2] = float((links & 1 ? 1 : 0) + (links & 2 ? 2 : 0));
        v.a[3] = float((links & 4 ? 1 : 0) + (links & 8 ? 2 : 0));
        v.b[0] = fade * m_Alpha;
        v.b[1] = v.b[2] = v.b[3] = 0.f;
        v.color = color;
        m_Cells.push_back(v);
    }
}

void CEditorMarkers::Text(const Fvector &position, LPCSTR text, u32 color)
{
    if (!text || !text[0] || m_Alpha < 0.05f)
        return;
    SText item;
    item.position = position;
    item.text = text;
    item.color = Faded(Opaque(color));
    item.distance = EDevice.vCameraPosition.distance_to(position);
    if (m_Texts.size() < MaxTexts * 4)
        m_Texts.push_back(item);
}

void CEditorMarkers::Shader(EShader shader)
{
    HW.pDevice->SetVertexShader(m_VS[shader]);
    HW.pDevice->SetPixelShader(m_PS[shader]);
}

void CEditorMarkers::SetConstants()
{
    float c[19][4] = {};
    const auto set = [&c](u32 i, float x, float y, float z, float w) { c[i][0] = x; c[i][1] = y; c[i][2] = z; c[i][3] = w; };
    const Fmatrix &m = EDevice.mFullTransform, &p = EDevice.mProject;
    // float4x4 in registers is stored by columns
    set(0, m._11, m._12, m._13, m._14);
    set(1, m._21, m._22, m._23, m._24);
    set(2, m._31, m._32, m._33, m._34);
    set(3, m._41, m._42, m._43, m._44);
    set(4, 2.f / m_Width, 2.f / m_Height, float(m_Width), float(m_Height));
    const Fvector &eye = EDevice.vCameraPosition, &right = EDevice.vCameraRight, &up = EDevice.vCameraTop;
    set(5, eye.x, eye.y, eye.z, m_Scale);
    set(6, right.x, right.y, right.z, p._22 * float(m_Height) * 0.5f);
    set(7, up.x, up.y, up.z, 0);
    ToFloat(m_Accent, c[8]);
    set(9, EDevice.fTimeGlobal, 1.f, p._33, p._43);
    set(14, 0.05f, 0.05f, 0.06f, 1.f);
    if (ImGui::GetCurrentContext())
    {
        const ImVec4 back = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
        set(14, back.x, back.y, back.z, 1.f);
    }
    set(18, EDevice.RadiusRender * 0.5f, EDevice.RadiusRender * 0.92f, m_Depth ? 1.f : 0.f, 0);
    HW.pDevice->SetVertexShaderConstantF(0, c[0], 19);
    HW.pDevice->SetPixelShaderConstantF(0, c[0], 19);
}

void CEditorMarkers::Draw(const xr_vector<SVertex> &vertices)
{
    const u32 batch = 3 * 10000;
    for (u32 first = 0; first < vertices.size(); first += batch)
    {
        const u32 count = _min(batch, u32(vertices.size()) - first);
        HW.pDevice->DrawPrimitiveUP(D3DPT_TRIANGLELIST, count / 3, &vertices[first], sizeof(SVertex));
    }
}

void CEditorMarkers::DrawVolumes()
{
    if (m_Volumes.empty())
        return;
    std::sort(m_Volumes.begin(), m_Volumes.end(), [](const SVolume &a, const SVolume &b) { return a.distance > b.distance; });
    IDirect3DDevice9 *device = HW.pDevice;
    Shader(eVolume);
    device->SetStreamSource(0, m_Mesh, 0, sizeof(SVertex));
    for (const SVolume &volume : m_Volumes)
    {
        const Fmatrix &m = volume.world;
        const float world[3][4] = {{m._11, m._21, m._31, m._41}, {m._12, m._22, m._32, m._42}, {m._13, m._23, m._33, m._43}};
        device->SetVertexShaderConstantF(10, world[0], 3);
        float pixel[3][4];
        ToFloat(volume.selected ? m_Accent : volume.color, pixel[0]);
        // Dark colors of configs are raised: the fill is thin
        const float peak = _max(0.05f, _max(pixel[0][0], _max(pixel[0][1], pixel[0][2])));
        // and pure ones are softened to the tones of the interface
        const float raise = _max(1.f, 0.9f / peak), grey = (pixel[0][0] * 0.3f + pixel[0][1] * 0.59f + pixel[0][2] * 0.11f) * raise;
        for (int i = 0; i < 3; ++i)
            pixel[0][i] = _min(1.f, (grey + (pixel[0][i] * raise - grey) * 0.68f) * 0.86f + 0.12f);
        pixel[0][3] = volume.selected ? 1.f : 0.f;
        pixel[1][0] = m.i.magnitude();
        pixel[1][1] = m.j.magnitude();
        pixel[1][2] = m.k.magnitude();
        pixel[1][3] = volume.sphere ? 1.f : 0.f;
        pixel[2][0] = volume.alpha;
        pixel[2][2] = pixel[2][3] = 0.f;
        const xr_vector<SVertex> &mesh = volume.sphere ? m_SphereMesh : m_BoxMesh;
        // Far walls first. Mirrored matrices turn the sides over.
        const bool mirrored = m.i.dotproduct(Fvector().crossproduct(m.j, m.k)) < 0.f;
        for (int side = 0; side < 2; ++side)
        {
            pixel[2][1] = float(side);
            device->SetPixelShaderConstantF(15, pixel[0], 3);
            device->SetRenderState(D3DRS_CULLMODE, (side == 0) != mirrored ? D3DCULL_CW : D3DCULL_CCW);
            device->DrawPrimitive(D3DPT_TRIANGLELIST, volume.sphere ? 0 : u32(m_SphereMesh.size()), u32(mesh.size()) / 3);
        }
    }
    device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
}

void CEditorMarkers::Flush()
{
    if (!m_Active)
        return;
    m_Active = false;
    if (m_Texts.size() > MaxTexts)
    {
        std::nth_element(m_Texts.begin(), m_Texts.begin() + MaxTexts, m_Texts.end(), [](const SText &a, const SText &b) { return a.distance < b.distance; });
        m_Texts.resize(MaxTexts);
    }
    if (m_Lines.empty() && m_Icons.empty() && m_Cells.empty() && m_Flat.empty() && m_Volumes.empty())
        return;
    IDirect3DDevice9 *device = HW.pDevice;
    m_States->Capture();
    device->SetVertexDeclaration(m_Declaration);
    const struct
    {
        D3DRENDERSTATETYPE state;
        DWORD value;
    } states[] = {
        {D3DRS_ZENABLE, D3DZB_TRUE}, {D3DRS_ZWRITEENABLE, FALSE}, {D3DRS_ZFUNC, D3DCMP_LESSEQUAL}, {D3DRS_ALPHABLENDENABLE, TRUE}, {D3DRS_SRCBLEND, D3DBLEND_SRCALPHA},
        {D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA}, {D3DRS_BLENDOP, D3DBLENDOP_ADD}, {D3DRS_SEPARATEALPHABLENDENABLE, FALSE}, {D3DRS_ALPHATESTENABLE, FALSE},
        {D3DRS_STENCILENABLE, FALSE}, {D3DRS_SCISSORTESTENABLE, FALSE}, {D3DRS_FOGENABLE, FALSE}, {D3DRS_CLIPPLANEENABLE, 0}, {D3DRS_SRGBWRITEENABLE, FALSE},
        {D3DRS_CULLMODE, D3DCULL_NONE}, {D3DRS_FILLMODE, D3DFILL_SOLID}, {D3DRS_COLORWRITEENABLE, 0x7}, {D3DRS_DEPTHBIAS, 0}, {D3DRS_SLOPESCALEDEPTHBIAS, 0}};
    for (const auto &state : states)
        device->SetRenderState(state.state, state.value);
    for (const D3DSAMPLERSTATETYPE state : {D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV})
        device->SetSamplerState(0, state, D3DTADDRESS_CLAMP);
    device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    device->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, 0);
    for (const D3DSAMPLERSTATETYPE state : {D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV})
        device->SetSamplerState(1, state, D3DTADDRESS_CLAMP);
    for (const D3DSAMPLERSTATETYPE state : {D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER})
        device->SetSamplerState(1, state, D3DTEXF_POINT);
    device->SetSamplerState(1, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    device->SetSamplerState(1, D3DSAMP_SRGBTEXTURE, 0);
    // The scene depth is compared softly by the shaders
    device->SetTexture(1, m_Depth);
    if (m_Depth)
        device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
    SetConstants();

    if (!m_Cells.empty())
    {
        Shader(eCell);
        Draw(m_Cells);
    }
    DrawVolumes();
    if (!m_Flat.empty())
    {
        Shader(eFlat);
        Draw(m_Flat);
    }
    if (!m_Lines.empty())
    {
        Shader(eLine);
        Draw(m_Lines);
    }
    if (!m_Icons.empty())
    {
        Shader(eIcon);
        device->SetTexture(0, m_Atlas);
        for (const D3DSAMPLERSTATETYPE state : {D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER})
            device->SetSamplerState(0, state, D3DTEXF_LINEAR);
        // Nearer icons cover the others
        struct SOrder
        {
            float distance;
            u32 first;
        };
        static xr_vector<SOrder> order;
        static xr_vector<SVertex> sorted;
        order.clear();
        for (u32 i = 0; i < m_Icons.size(); i += 6)
            order.push_back({EDevice.vCameraPosition.distance_to_sqr(m_Icons[i].p), i});
        std::sort(order.begin(), order.end(), [](const SOrder &a, const SOrder &b) { return a.distance > b.distance; });
        sorted.resize(m_Icons.size());
        for (u32 i = 0; i < order.size(); ++i)
            CopyMemory(&sorted[i * 6], &m_Icons[order[i].first], sizeof(SVertex) * 6);
        Draw(sorted);
        device->SetTexture(0, nullptr);
    }
    device->SetTexture(1, nullptr);
    m_States->Apply();
}
