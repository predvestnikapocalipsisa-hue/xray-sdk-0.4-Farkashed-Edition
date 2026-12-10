#pragma once

struct STextureParams;
using TextureCompressionProgress = void (*)(float fraction, void* context);

#if defined(XRDXT_EXPORTS) || defined(XR_SDK_RUNTIME_BUILD)
#define DXT_PROGRESS_API __declspec(dllexport)
#else
#define DXT_PROGRESS_API __declspec(dllimport)
#endif

extern "C" DXT_PROGRESS_API int DXTCompressWithProgress(const char* out_name,
    unsigned char* raw_data, unsigned char* normal_map, unsigned w, unsigned h,
    unsigned pitch, STextureParams* options, unsigned depth,
    TextureCompressionProgress progress, void* context);
