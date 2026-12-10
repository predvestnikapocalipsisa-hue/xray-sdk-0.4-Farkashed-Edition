#include "stdafx.h"
#include "EditorInstancing.h"
#include "device.h"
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
constexpr u32 capacity = 1024;
struct Instance { float column[3][4]; };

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

struct SavedState
{
    IDirect3DStateBlock9* block = nullptr;
    SavedState() { if (SUCCEEDED(HW.pDevice->CreateStateBlock(D3DSBT_ALL,&block))) block->Capture(); }
    ~SavedState()
    {
        HW.pDevice->SetStreamSourceFreq(0,1); HW.pDevice->SetStreamSourceFreq(1,1);
        HW.pDevice->SetStreamSource(1,nullptr,0,0);
        if (block) { block->Apply(); block->Release(); }
        RCache.InvalidateEditorState();
    }
};

float StateFloat(D3DRENDERSTATETYPE state)
{
    DWORD bits = 0; HW.pDevice->GetRenderState(state,&bits);
    float value; std::memcpy(&value,&bits,sizeof(value)); return value;
}
}

bool Supported() { return !psDeviceFlags.is(rsLighting) && EDevice.dwFillMode == D3DFILL_SOLID &&
    EDevice.dwShadeMode == D3DSHADE_GOURAUD && !psDeviceFlags.is(rsEdgedFaces) && !HW.Caps.bForceGPU_SW && Create(); }

bool Compatible(Shader* shader)
{
    if (!shader || !shader->E[0] || !Supported()) return false;
    if (shader->E[0]->flags.bStrictB2F) return false;
    SavedState saved;
    if (!saved.block) return false;
    for (u32 p=0; p<shader->E[0]->passes.size(); ++p)
    {
        auto& pass = shader->E[0]->passes[p];
        if ((pass->vs && pass->vs->vs) || (pass->ps && pass->ps->ps)) return false;
        RCache.set_Shader(shader,p);
        DWORD lighting=0, blend=0, write=0, transform=0, coord=0, stage=0;
        HW.pDevice->GetRenderState(D3DRS_LIGHTING,&lighting);
        HW.pDevice->GetRenderState(D3DRS_ALPHABLENDENABLE,&blend);
        HW.pDevice->GetRenderState(D3DRS_ZWRITEENABLE,&write);
        HW.pDevice->GetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,&transform);
        HW.pDevice->GetTextureStageState(0,D3DTSS_TEXCOORDINDEX,&coord);
        HW.pDevice->GetTextureStageState(1,D3DTSS_COLOROP,&stage);
        if (lighting)
        {
            DWORD ambient = 0; D3DMATERIAL9 material = {};
            HW.pDevice->GetRenderState(D3DRS_AMBIENT, &ambient); HW.pDevice->GetMaterial(&material);
            // The unlit editor uses white ambient and the default white material.
            if ((ambient & 0xFFFFFF) != 0xFFFFFF || material.Ambient.r != 1.f || material.Ambient.g != 1.f ||
                material.Ambient.b != 1.f || material.Diffuse.a != 1.f || material.Emissive.r != 0.f ||
                material.Emissive.g != 0.f || material.Emissive.b != 0.f) return false;
        }
        if (blend || !write || transform != D3DTTFF_DISABLE || coord != 0 || stage != D3DTOP_DISABLE) return false;
    }
    return true;
}

bool OcclusionCompatible(Shader* shader)
{
    if (!shader || !shader->E[0] || shader->E[0]->flags.bStrictB2F) return false;
    SavedState saved;
    if (!saved.block) return false;
    for (u32 p=0; p<shader->E[0]->passes.size(); ++p)
    {
        auto& pass = shader->E[0]->passes[p];
        // Deforming/custom shaders may leave the mesh bounds.
        if ((pass->vs && pass->vs->vs) || (pass->ps && pass->ps->ps)) return false;
        RCache.set_Shader(shader,p);
        DWORD depth=0, function=0, blend=0;
        HW.pDevice->GetRenderState(D3DRS_ZENABLE,&depth);
        HW.pDevice->GetRenderState(D3DRS_ZFUNC,&function);
        HW.pDevice->GetRenderState(D3DRS_ALPHABLENDENABLE,&blend);
        if (!depth || blend || (function != D3DCMP_LESS && function != D3DCMP_LESSEQUAL)) return false;
    }
    return true;
}

bool Draw(SGeometry* geometry, Shader* shader, u32 vertices, const Fmatrix* transforms, u32 count)
{
    if (!geometry || geometry->vb_stride != 32 || !vertices || vertices > 65535 || count < 2 || !Create()) return false;
    SavedState saved;
    if (!saved.block) return false;
    auto* device = HW.pDevice;
    for (u32 start=0; start<count; start+=capacity)
    {
        const u32 batch = (std::min)(capacity,count-start);
        Instance* data = nullptr;
        if (FAILED(instanceBuffer->Lock(0,batch*sizeof(Instance),(void**)&data,D3DLOCK_DISCARD))) return false;
        for (u32 i=0; i<batch; ++i)
        {
            const Fmatrix& m = transforms[start+i];
            const float columns[3][4] = {{m._11,m._21,m._31,m._41},{m._12,m._22,m._32,m._42},{m._13,m._23,m._33,m._43}};
            std::memcpy(data[i].column,columns,sizeof(columns));
        }
        instanceBuffer->Unlock();
        for (u32 pass=0; pass<shader->E[0]->passes.size(); ++pass)
        {
            RCache.set_Shader(shader,pass);
            const Fmatrix& vp = RCache.xforms.m_vp;
            const Fmatrix& v = RCache.xforms.m_v;
            const float view[3][4] = {{v._11,v._21,v._31,v._41},{v._12,v._22,v._32,v._42},{v._13,v._23,v._33,v._43}};
            DWORD fogEnabled=0, mode=0, range=0;
            device->GetRenderState(D3DRS_FOGENABLE,&fogEnabled);
            device->GetRenderState(D3DRS_FOGTABLEMODE,&mode);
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
            device->SetStreamSourceFreq(0,D3DSTREAMSOURCE_INDEXEDDATA|batch);
            device->SetStreamSourceFreq(1,D3DSTREAMSOURCE_INSTANCEDATA|1);
            if (FAILED(device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,vertices,0,vertices/3))) return false;
            ++RCache.stat.calls; RCache.stat.verts += vertices*batch; RCache.stat.polys += vertices/3*batch;
        }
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
    _RELEASE(instanceBuffer); _RELEASE(indices); _RELEASE(declaration); _RELEASE(vertexShader); failed = false;
}
}
