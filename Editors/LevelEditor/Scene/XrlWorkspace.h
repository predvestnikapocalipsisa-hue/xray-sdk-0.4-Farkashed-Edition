#pragma once

namespace Xrl
{
    bool IsContainer(const char* path);
    bool IsIsolated();
    bool HasPreparedScene(const char* path);
    bool ConsumePreparedScene(const char* path, xr_string& sceneFile);
    // Run immediately after Core.InitCore, before any resource libraries are loaded.
    bool PrepareStartup();
    void CleanupWorkspace();
    bool OpenInNewSession(const char* path);
    bool ChooseSceneFile(HWND window, bool save, xr_string& path);
    bool SaveLocation(const char* path, const void* scene, size_t bytes);
    bool ReadScene(const char* path, CMemoryWriter& scene);
}
