#pragma once

struct IDirect3D9;

namespace XRayDxvk
{
// Creates the Direct3D 9 interface from the DXVK copy linked into SDKRuntime.
// System d3d9.dll is not involved. Adapters are Vulkan devices sorted by DXVK,
// so the preferred (discrete) GPU is always adapter 0. Returns nullptr when the
// machine has no usable Vulkan driver. logDirectory may be null.
IDirect3D9* CreateD3D9(const char* logDirectory);
}
