# Editor crash reports

The Level Editor writes an exception report before attempting emergency scene
serialization. The shared runtime also reports unhandled exceptions, including
exceptions on worker threads. Reports use Win32 file operations independently
of the SDK log, filesystem, allocator and renderer.

Reports are local files under `crashes/` beside `Launcher.exe` (normally
`SDK/bins/crashes/`). If that directory cannot be created, the fallback is
`%TEMP%/XRaySDK-crashes/`. Nothing is uploaded. Each report has a `.txt` with
the exception code, address, module, module offset, process and thread IDs, and
a `.dmp` with thread contexts and module information. Preserve the matching
build's DLLs and PDBs to resolve the fault to source lines.

When investigating a report from a user, collect the matching `.txt` and `.dmp`,
the SDK version, and the last action if known. These files supplement the normal
SDK log. Reporting does not resume an editor after a hardware exception.
Forced termination and fail-fast exceptions can bypass in-process handlers;
stack overflows are left to Windows rather than writing on an exhausted stack.

## Regression checks

### Minimize/restore with multiple monitors

Build `tests/window_message_wait_tests.vcxproj` (`Release|x64`) and run
`output/stability-tests/window_message_wait_tests.exe`. No SDK assets or Vulkan
device are required. The test creates a hidden Win32 window and simulates a WSI
worker blocked in `SendMessage` while the window thread waits for completion.
It checks both CPU fence types and condition-variable waits, verifies that the
wait mutex is released during dispatch, and preserves posted events and WM_QUIT.

After building SDKRuntime, test the real editor with at least two monitors:
minimize/restore repeatedly on each display, move the restored window between
displays, and repeat while maximized and while a scene is loaded. Include
displays with different refresh rates/DPI if available. Verify that the viewport
resumes drawing, input and close work, and resizing still works after restore.
The automated test covers the message deadlock; physical multi-monitor WSI
recovery still needs this hardware check.

### Object instancing performance and rendering

After building, compare Object Instancing on/off with the same scene, fixed
camera, viewport size, effects and frame limit. Disable Occlusion Culling for
the first comparison to isolate instancing, then repeat with it enabled. Allow
shader/pipeline compilation to settle before recording FPS and frame time.
No FPS measurements have been made for these source changes yet.

Use repeated static reference objects with multiple meshes and materials.
Check groups of 1, 2, 3, 4, 1024, 1025 and 2049 visible copies: groups below
four use ordinary drawing; larger groups share one transform upload per chunk
of at most 1024. The final one-instance chunk must render as well. Compare
images with instancing disabled, including fog, multiple render priorities,
selected objects, surface overrides, blended materials and LOD fallback.
Repeat after editing a reference object and resetting/resizing the viewport.

The CPU path builds and sorts groups once per scene render. Compatibility
checks inspect compiled pass states without binding shaders or capturing device
state; one state snapshot covers the entire instanced priority, and transforms
are reused by every mesh and material within each reference-object chunk.

### Occlusion culling

Frustum culling is always part of editor object visibility. Occlusion Culling
adds asynchronous bounding-box queries after trusted, stationary, solid
priority-0 geometry has drawn, before dynamic models, alpha-tested objects,
tools and transparent passes. Early static geometry is marked as drawn so it
is not submitted again in the ordinary traversal. This path also works with
Object Instancing disabled. Animated alpha cutouts may be query targets but
never supply occluder depth. Moving group children are excluded.

The visibility cache is invalidated by camera changes and static scene edits.
Dynamic models, spawn visuals and particles no longer disable it globally.
Queries start after two stationary camera frames; while navigating, objects
remain visible unless frustum/distance culling rejects them. Completed queries
are recycled through a pool of at most 256 GPU resources, with up to 128 new
tests per frame. The result cache is per object and has no 2048-object limit.
Polling never flushes or waits for GPU completion, including queries whose
objects have since left the frustum. A settled view with no new work avoids
the query state snapshot and bounding-box draw calls.

After building, place static objects entirely behind an opaque wall, keep the
camera fixed, and hover Occlusion Culling in the viewport menu. Hidden objects
should become nonzero after GPU results arrive. Compare triangle/draw-call
counts with the option off. Repeat with Object Instancing both on and off,
then add an animated spawn model and playing particles: they must not prevent
the objects behind the wall from being culled. Move the dynamic model across
an otherwise unobstructed object: the model must not cause cached hiding.

Also test more than 2048 eligible objects, real-time rendering off, selected
objects, groups with motion, alpha-tested foliage, switching scene tabs, and
device reset. Delete/move the wall and rotate the camera: objects must reappear
without waiting for an old visibility result. With real-time rendering off,
query polling should drain and stop requesting redraws. These rendering and
performance checks have not been run for the source changes.

### Other checks

Build the SDK first, then build `tests/editor_lifetime_tests.vcxproj` with
MSBuild (`Release|x64`). Run `output/stability-tests/editor_lifetime_tests.exe`
with the built SDK directory on `PATH`. This exercises 2000 list replacements,
missing selection paths, and a selected item that becomes a folder.

For the real model-cache check, run the same executable from a configured SDK
root with an existing object name as its single argument, for example
`editor\camera`. It performs 1000 load/discard cycles with deferred GPU and
collision buffers, leaving the object asset unchanged.

Compile `tests/crash_report_tests.cpp` with MSVC (`/EHsc /std:c++14`) and run
it separately. It raises a test exception inside an explicit handler and checks
that a report and an `MDMP` dump are produced in a temporary test directory,
without initializing the SDK or displaying a crash dialog.
