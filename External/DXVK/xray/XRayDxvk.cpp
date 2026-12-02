// Replaces DXVK's d3d9_main.cpp: instead of exporting d3d9.dll entry points,
// the interface is created directly by the editor renderer.
#include "XRayDxvk.h"

#include "../src/dxvk/dxvk_instance.h"
#include "../src/d3d9/d3d9_interface.h"
#include "../src/d3d9/d3d9_annotation.h"

#include <cstdlib>
#include <exception>

namespace dxvk
{
Logger Logger::s_instance("dxvk.log");
D3D9GlobalAnnotationList D3D9GlobalAnnotationList::s_instance;
}

namespace XRayDxvk
{
IDirect3D9* CreateD3D9(const char* logDirectory)
{
    // Explicit user settings win over the editor log directory.
    const char* configured = std::getenv("DXVK_LOG_PATH");
    const bool redirect = logDirectory && *logDirectory && (!configured || !*configured);
    if (redirect)
        _putenv_s("DXVK_LOG_PATH", logDirectory);

    // Anisotropic filtering of all mipmapped textures, whatever filter a material asks for.
    const char* config = std::getenv("DXVK_CONFIG");
    const bool configure = !config || !*config;
    if (configure)
        _putenv_s("DXVK_CONFIG", "d3d9.samplerAnisotropy = 16");

    IDirect3D9* result = nullptr;
    try
    {
        dxvk::Logger::info("DXVK: statically linked into SDKRuntime"); // Opens the log file.
        dxvk::Com<dxvk::D3D9InterfaceEx> d3d9 = new dxvk::D3D9InterfaceEx(false, nullptr, 0);
        if (d3d9->GetAdapterCount())
            result = d3d9.ref();
        else
            dxvk::Logger::err("No Vulkan adapter satisfies DXVK requirements");
    }
    catch (const dxvk::DxvkError& error)
    {
        dxvk::Logger::err(error.message());
    }
    catch (const std::exception& error)
    {
        dxvk::Logger::err(error.what());
    }

    // Do not leak into child processes.
    if (redirect)
        _putenv_s("DXVK_LOG_PATH", "");
    if (configure)
        _putenv_s("DXVK_CONFIG", "");
    return result;
}
}
