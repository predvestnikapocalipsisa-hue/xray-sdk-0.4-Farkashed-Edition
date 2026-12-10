#pragma once

namespace EditorInstancing
{
ECORE_API bool Supported();
ECORE_API bool Compatible(Shader* shader);
ECORE_API bool OcclusionCompatible(Shader* shader);
ECORE_API bool Draw(SGeometry* geometry, Shader* shader, u32 vertices, const Fmatrix* transforms, u32 count);
ECORE_API void SetDeviceResetCallback(void (*callback)());
ECORE_API void BeforeDeviceReset();
ECORE_API void Destroy();
}
