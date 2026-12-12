#include "stdafx.h"
#include "EditorInstancing.h"
#include "device.h"
#include "D3DUtils.h"
#include <cstring>

namespace EditorInstancing
{
namespace
{
IDirect3DVertexShader9* vertexShader = nullptr;
IDirect3DVertexDeclaration9* declaration = nullptr;
IDirect3DVertexBuffer9* instanceBuffer = nullptr;
IDirect3DIndexBuffer9* indices = nullptr;
bool failed = false;
void (*resetCallback)() = nullptr;
constexpr u32 capacity = BatchCapacity;
struct Instance { float column[3][4]; };
bool lodBatchActive = false;
ref_shader lodBatchShader;
xr_vector<FVF::LIT> lodBatchVertices;
float lodBatchFade = 1.f;

const char* source = R"hlsl(
row_major float4x4 vp : register(c0);
float4 viewX : register(c4), viewY : register(c5), viewZ : register(c6);
float4 fog : register(c7); // start, end, density, mode
float4 fogRange : register(c8);
struct Input { float3 p:POSITION0; float3 n:NORMAL0; float2 uv:TEXCOORD0;
    float4 x:TEXCOORD1; float4 y:TEXCOORD2; float4 z:TEXCOORD3; };
struct Output { float4 p:POSITION0; float4 color:COLOR0; float2 uv:TEXCOORD0; float fog:FOG; };
Output main(Input input) {
    Output o;
    float4 p = float4(input.p,1);
    float4 world = float4(dot(p,input.x),dot(p,input.y),dot(p,input.z),1);
    o.p = mul(world,vp); o.color = 1; o.uv = input.uv;
    float3 view = float3(dot(world,viewX),dot(world,viewY),dot(world,viewZ));
    float z = fogRange.x > 0 ? length(view) : abs(view.z);
    o.fog = 1;
    if (fog.w == 1) o.fog = saturate((fog.y-z)/max(fog.y-fog.x,0.000001));
    if (fog.w == 2) o.fog = saturate(exp(-fog.z*z));
    if (fog.w == 3) o.fog = saturate(exp(-fog.z*fog.z*z*z));
    return o;
})hlsl";

bool Create()
{
    if (vertexShader) return true;
    if (failed || !HW.pDevice) return false;
    D3DCAPS9 caps = {};
    if (FAILED(HW.pDevice->GetDeviceCaps(&caps)) || caps.VertexShaderVersion < D3DVS_VERSION(3,0) || caps.MaxStreams < 2)
        return false;
    ID3DXBuffer *code = nullptr, *errors = nullptr;
    const HRESULT compiled = D3DXCompileShader(source, UINT(strlen(source)), nullptr, nullptr, "main", "vs_3_0",
        D3DXSHADER_OPTIMIZATION_LEVEL3, &code, &errors, nullptr);
    if (FAILED(compiled))
    {
        Msg("! Editor instancing shader unavailable: %s", errors ? (const char*)errors->GetBufferPointer() : "compile failed");
        _RELEASE(errors); _RELEASE(code); failed = true; return false;
    }
    _RELEASE(errors);
    HRESULT result = HW.pDevice->CreateVertexShader((DWORD*)code->GetBufferPointer(), &vertexShader);
    _RELEASE(code);
    const D3DVERTEXELEMENT9 elements[] = {
        {0,0,D3DDECLTYPE_FLOAT3,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_POSITION,0},
        {0,12,D3DDECLTYPE_FLOAT3,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_NORMAL,0},
        {0,24,D3DDECLTYPE_FLOAT2,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_TEXCOORD,0},
        {1,0,D3DDECLTYPE_FLOAT4,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_TEXCOORD,1},
        {1,16,D3DDECLTYPE_FLOAT4,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_TEXCOORD,2},
        {1,32,D3DDECLTYPE_FLOAT4,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_TEXCOORD,3}, D3DDECL_END()
    };
    if (SUCCEEDED(result)) result = HW.pDevice->CreateVertexDeclaration(elements, &declaration);
    if (SUCCEEDED(result)) result = HW.pDevice->CreateVertexBuffer(capacity*sizeof(Instance),
        D3DUSAGE_DYNAMIC|D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &instanceBuffer, nullptr);
    if (SUCCEEDED(result)) result = HW.pDevice->CreateIndexBuffer(65535*sizeof(u16),
        D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_MANAGED, &indices, nullptr);
    if (SUCCEEDED(result))
    {
        u16* data = nullptr;
        result = indices->Lock(0,0,(void**)&data,0);
        if (SUCCEEDED(result)) { for (u32 i=0; i<65535; ++i) data[i]=u16(i); indices->Unlock(); }
    }
    if (FAILED(result)) { Destroy(); failed = true; return false; }
    return true;
}

u32 PassRenderState(const SPass& pass, D3DRENDERSTATETYPE name)
{
    u32 value = 0;
    if (!pass.state || !pass.state->state_code.get_RS(name, value))
    {
        DWORD current = 0;
        HW.pDevice->GetRenderState(name, &current);
        value = current;
    }
    return value;
}

u32 PassTextureState(const SPass& pass, u32 stage, D3DTEXTURESTAGESTATETYPE name)
{
    u32 value = 0;
    if (!pass.state || !pass.state->state_code.get_TSS(stage, name, value))
    {
        DWORD current = 0;
        HW.pDevice->GetTextureStageState(stage, name, &current);
        value = current;
    }
    return value;
}

float StateFloat(D3DRENDERSTATETYPE state)
{
    DWORD bits = 0; HW.pDevice->GetRenderState(state,&bits);
    float value; std::memcpy(&value,&bits,sizeof(value)); return value;
}
}

BatchScope::BatchScope()
{
    // CreateStateBlock already captures the current state, including in DXVK.
    if (HW.pDevice)
        HW.pDevice->CreateStateBlock(D3DSBT_ALL, &block);
}

BatchScope::~BatchScope()
{
    if (!block) return;
    HW.pDevice->SetStreamSourceFreq(0, 1);
    HW.pDevice->SetStreamSourceFreq(1, 1);
    HW.pDevice->SetStreamSource(1, nullptr, 0, 0);
    block->Apply();
    block->Release();
    RCache.InvalidateEditorState();
}

bool Supported() { return !psDeviceFlags.is(rsLighting) && EDevice.dwFillMode == D3DFILL_SOLID &&
    EDevice.dwShadeMode == D3DSHADE_GOURAUD && !psDeviceFlags.is(rsEdgedFaces) && !HW.Caps.bForceGPU_SW && Create(); }

bool Compatible(Shader* shader)
{
    if (!shader || !shader->E[0] || !Supported()) return false;
    if (shader->E[0]->flags.bStrictB2F) return false;
    for (u32 p=0; p<shader->E[0]->passes.size(); ++p)
    {
        auto& pass = shader->E[0]->passes[p];
        if ((pass->vs && pass->vs->vs) || (pass->ps && pass->ps->ps)) return false;
        const u32 lighting = PassRenderState(*pass, D3DRS_LIGHTING);
        const u32 blend = PassRenderState(*pass, D3DRS_ALPHABLENDENABLE);
        const u32 write = PassRenderState(*pass, D3DRS_ZWRITEENABLE);
        const u32 transform = PassTextureState(*pass, 0, D3DTSS_TEXTURETRANSFORMFLAGS);
        const u32 coord = PassTextureState(*pass, 0, D3DTSS_TEXCOORDINDEX);
        const u32 stage = PassTextureState(*pass, 1, D3DTSS_COLOROP);
        if (lighting)
        {
            const u32 ambient = PassRenderState(*pass, D3DRS_AMBIENT);
            D3DMATERIAL9 material = {};
            HW.pDevice->GetMaterial(&material);
            // The unlit editor uses white ambient and the default white material.
            if ((ambient & 0xFFFFFF) != 0xFFFFFF || material.Ambient.r != 1.f || material.Ambient.g != 1.f ||
                material.Ambient.b != 1.f || material.Diffuse.a != 1.f || material.Emissive.r != 0.f ||
                material.Emissive.g != 0.f || material.Emissive.b != 0.f) return false;
        }
        if (blend || !write || transform != D3DTTFF_DISABLE || coord != 0 || stage != D3DTOP_DISABLE) return false;
    }
    return true;
}

bool OcclusionCompatible(Shader* shader, bool occluder)
{
    if (!shader || !shader->E[0] || shader->E[0]->flags.bStrictB2F) return false;
    for (u32 p=0; p<shader->E[0]->passes.size(); ++p)
    {
        auto& pass = shader->E[0]->passes[p];
        // Deforming/custom shaders may leave the mesh bounds.
        if ((pass->vs && pass->vs->vs) || (pass->ps && pass->ps->ps)) return false;
        const u32 depth = PassRenderState(*pass, D3DRS_ZENABLE);
        const u32 function = PassRenderState(*pass, D3DRS_ZFUNC);
        const u32 blend = PassRenderState(*pass, D3DRS_ALPHABLENDENABLE);
        if (!depth || blend || (function != D3DCMP_LESS && function != D3DCMP_LESSEQUAL)) return false;
        // Animated alpha cutouts can reveal pixels without moving the object.
        // They may be culled behind solid walls, but must not supply cached
        // occluder depth themselves. Require every occluder pass to write depth.
        if (occluder && (PassRenderState(*pass, D3DRS_ALPHATESTENABLE) ||
            !PassRenderState(*pass, D3DRS_ZWRITEENABLE))) return false;
    }
    return true;
}

bool Upload(const Fmatrix* transforms, u32 count)
{
    if (!transforms || !count || count > capacity || !Create()) return false;
    Instance* data = nullptr;
    if (FAILED(instanceBuffer->Lock(0, count*sizeof(Instance), (void**)&data, D3DLOCK_DISCARD))) return false;
    for (u32 i=0; i<count; ++i)
    {
        const Fmatrix& m = transforms[i];
        const float columns[3][4] = {{m._11,m._21,m._31,m._41},{m._12,m._22,m._32,m._42},{m._13,m._23,m._33,m._43}};
        std::memcpy(data[i].column,columns,sizeof(columns));
    }
    return SUCCEEDED(instanceBuffer->Unlock());
}

bool Draw(SGeometry* geometry, Shader* shader, u32 vertices, u32 count)
{
    if (!geometry || geometry->vb_stride != 32 || !vertices || vertices > 65535 ||
        !count || count > capacity || !vertexShader) return false;
    auto* device = HW.pDevice;
    for (u32 pass=0; pass<shader->E[0]->passes.size(); ++pass)
    {
        RCache.set_Shader(shader,pass);
        const Fmatrix& vp = RCache.xforms.m_vp;
        const Fmatrix& v = RCache.xforms.m_v;
        const float view[3][4] = {{v._11,v._21,v._31,v._41},{v._12,v._22,v._32,v._42},{v._13,v._23,v._33,v._43}};
        DWORD fogEnabled=0, mode=0, range=0;
        device->GetRenderState(D3DRS_FOGENABLE,&fogEnabled);
        device->GetRenderState(D3DRS_FOGTABLEMODE,&mode);
        const DWORD tableMode = mode;
        if (mode == D3DFOG_NONE) device->GetRenderState(D3DRS_FOGVERTEXMODE,&mode);
        device->GetRenderState(D3DRS_RANGEFOGENABLE,&range);
        const float fog[4] = {StateFloat(D3DRS_FOGSTART),StateFloat(D3DRS_FOGEND),StateFloat(D3DRS_FOGDENSITY),
            !fogEnabled ? 0.f : mode == D3DFOG_LINEAR ? 1.f : mode == D3DFOG_EXP ? 2.f : mode == D3DFOG_EXP2 ? 3.f : 0.f};
        const float rangeValue[4] = {float(range),0,0,0};
        device->SetVertexShader(vertexShader); device->SetVertexDeclaration(declaration);
        device->SetVertexShaderConstantF(0,(const float*)&vp,4);
        device->SetVertexShaderConstantF(4,&view[0][0],3);
        device->SetVertexShaderConstantF(7,fog,1); device->SetVertexShaderConstantF(8,rangeValue,1);
        device->SetRenderState(D3DRS_FOGTABLEMODE,D3DFOG_NONE);
        device->SetStreamSource(0,geometry->vb,0,32); device->SetStreamSource(1,instanceBuffer,0,sizeof(Instance));
        device->SetIndices(indices);
        device->SetStreamSourceFreq(0,D3DSTREAMSOURCE_INDEXEDDATA|count);
        device->SetStreamSourceFreq(1,D3DSTREAMSOURCE_INSTANCEDATA|1);
        const HRESULT result = device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,vertices,0,vertices/3);
        // The next mesh/pass must see the original fog mode, not the
        // temporary override used by the instancing vertex shader.
        device->SetRenderState(D3DRS_FOGTABLEMODE, tableMode);
        if (FAILED(result)) return false;
        ++RCache.stat.calls; RCache.stat.verts += vertices*count; RCache.stat.polys += vertices/3*count;
    }
    return true;
}

void SetDeviceResetCallback(void (*callback)()) { resetCallback = callback; }
void BeforeDeviceReset()
{
    if (resetCallback) resetCallback();
    Destroy();
}

void Destroy()
{
    lodBatchActive = false;
    lodBatchVertices.clear(); lodBatchShader.destroy();
    _RELEASE(instanceBuffer); _RELEASE(indices); _RELEASE(declaration); _RELEASE(vertexShader); failed = false;
}

void BeginLODBatch() { lodBatchActive = true; }

void FlushLODBatch()
{
    if (lodBatchVertices.empty()) return;
    u32 base = 0;
    const u32 count = u32(lodBatchVertices.size());
    auto* data = RCache.Vertex.Lock(count, sizeof(FVF::LIT), base);
    CopyMemory(data, lodBatchVertices.data(), count * sizeof(FVF::LIT));
    RCache.Vertex.Unlock(count, sizeof(FVF::LIT));
    RCache.set_xform_world(Fidentity);
    const float fade = RCache.editor_fade;
    RCache.editor_fade = lodBatchFade;
    RCache.set_Shader(lodBatchShader);
    RCache.set_Geometry(DU_impl.vs_LIT);
    RCache.Render(D3DPT_TRIANGLELIST, base, count / 3);
    RCache.editor_fade = fade;
    lodBatchVertices.clear(); lodBatchShader.destroy();
}

void EndLODBatch() { FlushLODBatch(); lodBatchActive = false; }

bool QueueLOD(const ref_shader& shader, const FVF::LIT* vertices, const Fmatrix& world)
{
    if (!lodBatchActive || psDeviceFlags.is(rsLighting) || !shader ||
        !shader->E[0] || shader->E[0]->passes.size() != 1) return false;
    const auto& pass = shader->E[0]->passes[0];
    if ((pass->vs && pass->vs->vs) || (pass->ps && pass->ps->ps)) return false;
    if (PassTextureState(*pass, 0, D3DTSS_TEXCOORDINDEX) != 0 ||
        PassTextureState(*pass, 0, D3DTSS_TEXTURETRANSFORMFLAGS) != D3DTTFF_DISABLE) return false;
    if (lodBatchShader != shader || lodBatchFade != RCache.editor_fade || lodBatchVertices.size() >= 512 * 6)
        FlushLODBatch();
    lodBatchShader = shader;
    lodBatchFade = RCache.editor_fade;
    const u32 indices[6] = {0,1,2,0,2,3};
    for (u32 i : indices)
    {
        FVF::LIT vertex = vertices[i];
        world.transform_tiny(vertex.p);
        lodBatchVertices.push_back(vertex);
    }
    return true;
}
}
