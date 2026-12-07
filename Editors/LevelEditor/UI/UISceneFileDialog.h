#pragma once

#include <functional>

namespace UISceneFileDialog
{
    void Open(bool save, const xr_string& path);
    bool IsOpen();
    void OnComplete(std::function<void(bool)> action);
    void Draw();
    void Update();
    void Shutdown();
}
