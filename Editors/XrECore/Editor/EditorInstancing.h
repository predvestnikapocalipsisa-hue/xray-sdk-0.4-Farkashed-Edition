#pragma once

namespace EditorInstancing
{
constexpr u32 BatchCapacity = 1024;
// Save device state once around an entire instanced render priority.
class ECORE_API BatchScope
{
    IDirect3DStateBlock9* block = nullptr;
public:
    BatchScope();
    ~BatchScope();
    BatchScope(const BatchScope&) = delete;
    BatchScope& operator=(const BatchScope&) = delete;
    bool Ready() const { return block != nullptr; }
};
ECORE_API bool Supported();
ECORE_API bool Compatible(Shader* shader);
ECORE_API bool OcclusionCompatible(Shader* shader, bool occluder = false);
ECORE_API bool Upload(const Fmatrix* transforms, u32 count);
// Upload/Draw are used within a BatchScope, shared across meshes and objects.
ECORE_API bool Draw(SGeometry* geometry, Shader* shader, u32 vertices, u32 count);
ECORE_API void SetDeviceResetCallback(void (*callback)());
ECORE_API void BeforeDeviceReset();
ECORE_API void Destroy();
// Consecutive fixed-function LODs only; never reorder transparent objects.
ECORE_API void BeginLODBatch();
ECORE_API void FlushLODBatch();
ECORE_API void EndLODBatch();
ECORE_API bool QueueLOD(const ref_shader& shader, const FVF::LIT* vertices, const Fmatrix& world);
}
