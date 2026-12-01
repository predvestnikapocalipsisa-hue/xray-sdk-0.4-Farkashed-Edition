# DXVK v3.2 (static)

Trimmed copy of https://github.com/doitsujin/dxvk, tag `v3.2`: only the D3D9 front end
and its dependencies (Vulkan-Headers, SPIRV-Headers, dxbc-spirv, libdisplay-info). Licenses are kept
next to the corresponding code.

- `DXVK.vcxproj` builds `DXVK.lib`, which is linked into `SDKRuntime.dll`.
- `xray/` replaces `src/d3d9/d3d9_main.cpp`: no `d3d9.dll` exports, `CHW::CreateD3D` calls
  `XRayDxvk::CreateD3D9` directly.
- `generated/` holds SPIR-V headers and build info produced by upstream's meson build, so building the SDK
  needs neither meson nor glslang. After changing a GLSL file regenerate its header with
  `glslang --quiet --target-env vulkan1.3 --vn <name> <name>.<stage> -o generated/<name>.h`.

Upstream sources are not modified.
