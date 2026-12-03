#ifdef XR_IMGUI_STANDALONE
#include <windows.h>
#include <d3d9.h>
#include "imgui.h"
#else
#include "stdafx.h"
#endif
#include "imgui_internal.h"
#include "SDKLoading.h"
#include "SDKBackdrop.h"
#include "ModernUI.h"
#include "../../LauncherAssets/ResourceIds.h"
// The DirectX SDK of the project has an older dxgitype.h, wincodec.h needs only these names
#define __dxgitype_h__
struct DXGI_JPEG_AC_HUFFMAN_TABLE;
struct DXGI_JPEG_DC_HUFFMAN_TABLE;
struct DXGI_JPEG_QUANTIZATION_TABLE;
#include <wincodec.h>
#include <dwmapi.h>
#include <atomic>
#include <cfloat>
#include <mutex>
#include <process.h>
#include <vector>
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

// ImGui keeps its current context in a global variable and the editor owns it, so nothing here
// touches a context: ImDrawList and ImFontAtlas are used directly with a small renderer.
namespace
{
    std::atomic<int> suspended{0};
    const float panelWidth = 640.f, panelHeight = 340.f, margin = 26.f;

    template<class T> void Free(T*& object)
    {
        if (object) object->Release();
        object = nullptr;
    }

    struct Vertex { float x, y, z; DWORD color; float u, v; };
    const DWORD vertexFormat = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;

    // Marks the part of the picture over the opaque panel, it does not change the alpha of the window
    void OpaquePart(const ImDrawList*, const ImDrawCmd*) {}

    LRESULT CALLBACK LoadingProc(HWND window, UINT message, WPARAM w, LPARAM l)
    {
        if (message == WM_ERASEBKGND) return 1;
        if (message == WM_CLOSE) return 0;
        if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        return DefWindowProcW(window, message, w, l);
    }

    // Picture of the launcher, resized once and kept: straight alpha, BGRA
    struct Picture { UINT width = 0, height = 0; std::vector<BYTE> pixels; };
    Picture LoadLogo(HMODULE assets, UINT width)
    {
        Picture result;
        HRSRC resource = assets ? FindResourceW(assets, MAKEINTRESOURCEW(IDR_LAUNCHER_LOGO), MAKEINTRESOURCEW(10)) : nullptr;
        HGLOBAL loaded = resource ? LoadResource(assets, resource) : nullptr;
        BYTE* bytes = loaded ? static_cast<BYTE*>(LockResource(loaded)) : nullptr;
        if (!bytes) return result;
        IWICImagingFactory* factory = nullptr;
        IWICStream* stream = nullptr;
        IWICBitmapDecoder* decoder = nullptr;
        IWICBitmapFrameDecode* frame = nullptr;
        IWICFormatConverter *premultiplied = nullptr, *straight = nullptr;
        IWICBitmapScaler* scaler = nullptr;
        UINT sourceWidth = 0, sourceHeight = 0;
        HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
        if (SUCCEEDED(hr)) hr = factory->CreateStream(&stream);
        if (SUCCEEDED(hr)) hr = stream->InitializeFromMemory(bytes, SizeofResource(assets, resource));
        if (SUCCEEDED(hr)) hr = factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
        if (SUCCEEDED(hr)) hr = decoder->GetFrame(0, &frame);
        if (SUCCEEDED(hr)) hr = frame->GetSize(&sourceWidth, &sourceHeight);
        if (SUCCEEDED(hr)) hr = factory->CreateFormatConverter(&premultiplied);
        if (SUCCEEDED(hr)) hr = premultiplied->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0., WICBitmapPaletteTypeCustom);
        if (SUCCEEDED(hr)) hr = factory->CreateBitmapScaler(&scaler);
        const UINT height = sourceWidth ? UINT(UINT64(width) * sourceHeight / sourceWidth) : 0;
        if (SUCCEEDED(hr)) hr = height ? scaler->Initialize(premultiplied, width, height, WICBitmapInterpolationModeFant) : E_FAIL;
        if (SUCCEEDED(hr)) hr = factory->CreateFormatConverter(&straight);
        if (SUCCEEDED(hr)) hr = straight->Initialize(scaler, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0., WICBitmapPaletteTypeCustom);
        if (SUCCEEDED(hr))
        {
            result.pixels.resize(size_t(width) * height * 4);
            hr = straight->CopyPixels(nullptr, width * 4, UINT(result.pixels.size()), result.pixels.data());
            result.width = width;
            result.height = height;
        }
        if (FAILED(hr)) result = Picture();
        Free(straight); Free(scaler); Free(premultiplied); Free(frame); Free(decoder); Free(stream); Free(factory);
        return result;
    }
}

struct SDKLoading::State
{
    Look look;
    HWND owner = nullptr;
    RECT ownerRect = {};
    HANDLE thread = nullptr;
    std::atomic<bool> stop{false};
    std::mutex mutex;
    std::string text;
    float fraction = 0.f, completed = 0.f, total = 0.f;

    ~State() { if (thread) CloseHandle(thread); }

    void Run()
    {
        // Short operations do not need a window
        for (int i = 0; i < 12; ++i)
        {
            if (stop) return;
            Sleep(15);
        }
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        HMODULE module = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&LoadingProc), &module);
        WNDCLASSW cls{};
        cls.lpfnWndProc = LoadingProc;
        cls.hInstance = module;
        cls.hCursor = LoadCursor(nullptr, IDC_APPSTARTING);
        cls.lpszClassName = L"XRaySDKLoading";
        RegisterClassW(&cls); // stays registered for the next loading
        const float scale = look.scale;
        const int width = int((panelWidth + margin * 2.f) * scale), height = int((panelHeight + margin * 2.f) * scale);
        MONITORINFO monitor{sizeof(monitor)};
        GetMonitorInfoW(MonitorFromRect(&ownerRect, MONITOR_DEFAULTTONEAREST), &monitor);
        const RECT work = monitor.rcWork;
        RECT area = ownerRect;
        if (area.right - area.left < 200 || area.bottom - area.top < 200 || area.left < -20000) area = work;
        const int x = (std::max)(int(work.left), (std::min)(int(area.left + (area.right - area.left - width) / 2), int(work.right) - width));
        const int y = (std::max)(int(work.top), (std::min)(int(area.top + (area.bottom - area.top - height) / 2), int(work.bottom) - height));
        // No owner: it belongs to another thread which does not answer while it loads
        HWND window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls.lpszClassName, L"X-Ray SDK - Loading",
            WS_POPUP, x, y, width, height, nullptr, nullptr, module, nullptr);
        IDirect3D9* d3d = window ? Direct3DCreate9(D3D_SDK_VERSION) : nullptr;
        IDirect3DDevice9* device = nullptr;
        D3DPRESENT_PARAMETERS parameters{};
        parameters.Windowed = TRUE;
        parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
        parameters.BackBufferFormat = D3DFMT_A8R8G8B8;
        parameters.BackBufferWidth = width;
        parameters.BackBufferHeight = height;
        parameters.hDeviceWindow = window;
        parameters.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
        if (d3d && SUCCEEDED(d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
            D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &parameters, &device)))
            Loop(window, device, parameters, width, height);
        Free(device);
        Free(d3d);
        if (window) DestroyWindow(window);
        if (SUCCEEDED(com)) CoUninitialize();
    }

    void Loop(HWND window, IDirect3DDevice9* device, D3DPRESENT_PARAMETERS& parameters, int width, int height)
    {
        const float scale = look.scale;
        // Transparent corners and a soft shadow: the alpha of the back buffer is composed by DWM
        const MARGINS glass = { -1, -1, -1, -1 };
        DwmExtendFrameIntoClientArea(window, &glass);
        DWM_BLURBEHIND blur{};
        blur.dwFlags = DWM_BB_ENABLE | DWM_BB_BLURREGION;
        blur.fEnable = TRUE;
        blur.hRgnBlur = CreateRectRgn(0, 0, -1, -1);
        DwmEnableBlurBehindWindow(window, &blur);
        DeleteObject(blur.hRgnBlur);

        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        HMODULE assets = nullptr;
        if (wchar_t* separator = wcsrchr(path, L'\\'))
        {
            separator[1] = 0;
            assets = LoadLibraryExW((std::wstring(path) + L"LauncherAssets.dll").c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
        }
        {
            ImFontAtlas atlas;
            HRSRC resource = assets ? FindResourceW(assets, MAKEINTRESOURCEW(IDR_LAUNCHER_FONT), MAKEINTRESOURCEW(10)) : nullptr;
            HGLOBAL data = resource ? LoadResource(assets, resource) : nullptr;
            ImFont *font = nullptr, *large = nullptr;
            if (data)
            {
                static const ImWchar digits[] = { 0x20, 0x7F, 0 };
                ImFontConfig config;
                config.FontDataOwnedByAtlas = false;
                config.OversampleH = 2;
                font = atlas.AddFontFromMemoryTTF(LockResource(data), int(SizeofResource(assets, resource)), 16.f * scale, &config, atlas.GetGlyphRangesCyrillic());
                large = atlas.AddFontFromMemoryTTF(LockResource(data), int(SizeofResource(assets, resource)), 34.f * scale, &config, digits);
            }
            if (!font) font = atlas.AddFontDefault();
            if (!large) large = font;
            atlas.Build();
            unsigned char* pixels = nullptr;
            int atlasWidth = 0, atlasHeight = 0;
            atlas.GetTexDataAsRGBA32(&pixels, &atlasWidth, &atlasHeight);
            for (int i = 0; i < atlasWidth * atlasHeight; ++i) std::swap(pixels[i * 4], pixels[i * 4 + 2]);
            IDirect3DTexture9* fontTexture = Upload(device, pixels, atlasWidth, atlasHeight);
            const Picture picture = LoadLogo(assets, UINT(360.f * scale));
            IDirect3DTexture9* logo = picture.width ? Upload(device, picture.pixels.data(), picture.width, picture.height) : nullptr;

            ImDrawListSharedData shared;
            shared.TexUvWhitePixel = atlas.TexUvWhitePixel;
            shared.Font = font;
            shared.FontSize = font->FontSize;
            shared.CurveTessellationTol = 1.25f;
            shared.SetCircleTessellationMaxError(.3f);
            shared.ClipRectFullscreen = ImVec4(0, 0, float(width), float(height));
            shared.InitialFlags = ImDrawListFlags_AntiAliasedLines | ImDrawListFlags_AntiAliasedFill;
            shared.TexUvLines = atlas.TexUvLines;
            {
                ImDrawList draw(&shared);
                SDKBackdrop::Embers embers;
                LARGE_INTEGER frequency, start, last;
                QueryPerformanceFrequency(&frequency);
                QueryPerformanceCounter(&start);
                last = start;
                float opacity = 0.f, shown = 0.f;
                bool visible = false, topmost = false;
                while (true)
                {
                    MSG message;
                    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
                    {
                        TranslateMessage(&message);
                        DispatchMessageW(&message);
                    }
                    LARGE_INTEGER now;
                    QueryPerformanceCounter(&now);
                    const float dt = (std::min)(.05f, float(now.QuadPart - last.QuadPart) / frequency.QuadPart);
                    const float time = float(now.QuadPart - start.QuadPart) / frequency.QuadPart;
                    last = now;
                    const bool closing = stop;
                    const bool hide = suspended > 0;
                    opacity += dt / (closing || hide ? -.16f : .24f);
                    opacity = opacity > 1.f ? 1.f : opacity < 0.f ? 0.f : opacity;
                    if (closing && opacity <= 0.f) break;
                    if (hide && opacity <= 0.f)
                    {
                        if (visible) ShowWindow(window, SW_HIDE);
                        visible = topmost = false;
                        Sleep(15);
                        continue;
                    }
                    std::string line;
                    float value, done, all;
                    {
                        std::lock_guard<std::mutex> lock(mutex);
                        line = text;
                        value = fraction;
                        done = completed;
                        all = total;
                    }
                    shown += (value - shown) * (look.motion ? 1.f - std::exp(-9.f * dt) : 1.f);
                    // Over the editor, but never over other programs
                    DWORD process = 0;
                    GetWindowThreadProcessId(GetForegroundWindow(), &process);
                    const bool ours = process == GetCurrentProcessId();
                    if (visible && ours != topmost)
                    {
                        topmost = ours;
                        SetWindowPos(window, topmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                        if (!topmost) SetWindowPos(window, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                    }
                    const HRESULT status = device->TestCooperativeLevel();
                    if (status == D3DERR_DEVICELOST || (status == D3DERR_DEVICENOTRESET && FAILED(device->Reset(&parameters))))
                    {
                        if (closing) break;
                        Sleep(20);
                        continue;
                    }
                    draw._ResetForNewFrame();
                    draw.PushClipRect(ImVec2(0, 0), ImVec2(float(width), float(height)));
                    draw.PushTextureID(reinterpret_cast<ImTextureID>(fontTexture));
                    Compose(draw, embers, font, large, reinterpret_cast<ImTextureID>(logo), picture, line, shown, done, all, time, dt, opacity);
                    draw.PopTextureID();
                    draw.PopClipRect();
                    Render(device, draw, width, height, opacity, closing);
                    device->Present(nullptr, nullptr, nullptr, nullptr);
                    if (!visible)
                    {
                        visible = true;
                        ShowWindow(window, SW_SHOWNOACTIVATE);
                    }
                }
            }
            ShowWindow(window, SW_HIDE);
            Free(logo);
            Free(fontTexture);
        }
        if (assets) FreeLibrary(assets);
    }

    static IDirect3DTexture9* Upload(IDirect3DDevice9* device, const BYTE* pixels, int width, int height)
    {
        IDirect3DTexture9* texture = nullptr;
        D3DLOCKED_RECT lock;
        if (FAILED(device->CreateTexture(width, height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr)) || FAILED(texture->LockRect(0, &lock, nullptr, 0)))
        {
            Free(texture);
            return nullptr;
        }
        for (int y = 0; y < height; ++y)
            memcpy(static_cast<BYTE*>(lock.pBits) + size_t(y) * lock.Pitch, pixels + size_t(y) * width * 4, size_t(width) * 4);
        texture->UnlockRect(0);
        return texture;
    }

    void Compose(ImDrawList& draw, SDKBackdrop::Embers& embers, ImFont* font, ImFont* large, ImTextureID logo, const Picture& picture,
        const std::string& line, float value, float done, float all, float time, float dt, float opacity)
    {
        using SDKBackdrop::Color;
        const float s = look.scale;
        const ImVec4 bg = look.background, accent = look.accent, text = look.text;
        const ImVec2 min(margin * s, margin * s), max((margin + panelWidth) * s, (margin + panelHeight) * s);
        const float rounding = 14.f * s, w = max.x - min.x;
        const float t = look.motion ? time : 0.f;
        SDKBackdrop::Shadow(&draw, min, max, rounding, margin * s * .9f, 1.f);
        ImVec4 base = bg;
        base.w = 1.f;
        draw.AddRectFilled(min, max, Color(base), rounding);
        draw.AddCallback(&OpaquePart, nullptr);
        // Light moving slowly behind the logo
        const SDKBackdrop::Shape shape = { min, max, rounding };
        const ImVec2 light(min.x + w * (.5f + .18f * std::sin(t * .5f)), min.y + (120.f + 22.f * std::cos(t * .37f)) * s);
        SDKBackdrop::Glow(&draw, light, 250.f * s, accent, .22f, &shape);
        SDKBackdrop::Horizon(&draw, shape, min.y + panelHeight * s * .45f, accent, .16f);
        if (look.motion) embers.Draw(&draw, min, max, time, dt, s, accent, 1.f, 54, rounding);

        // Caption
        const float angle = t * 1.6f;
        SDKBackdrop::Badge(&draw, ImVec2(min.x + 26.f * s, min.y + 24.f * s), 9.f * s, angle, Color(accent));
        draw.AddText(font, 15.f * s, ImVec2(min.x + 44.f * s, min.y + 16.f * s), Color(text), "X-RAY SDK");
        draw.AddText(font, 15.f * s, ImVec2(min.x + 128.f * s, min.y + 16.f * s), Color(text, .5f), "Loading");
        char clock[32];
        sprintf_s(clock, "%d:%02d", int(time) / 60, int(time) % 60);
        const float clockWidth = font->CalcTextSizeA(14.f * s, FLT_MAX, 0.f, clock).x;
        draw.AddText(font, 14.f * s, ImVec2(max.x - 20.f * s - clockWidth, min.y + 17.f * s), Color(text, .45f), clock);

        // Logo
        if (logo)
        {
            const float appear = time < .6f ? 1.f - std::pow(1.f - time / .6f, 3.f) : 1.f;
            const ImVec2 p(std::floor(min.x + (w - picture.width) * .5f), min.y + 42.f * s + std::sin(t * 1.3f) * 2.f * s + (1.f - appear) * 14.f * s);
            draw.AddImage(logo, p, ImVec2(p.x + picture.width, p.y + picture.height), ImVec2(0, 0), ImVec2(1, 1), Color(ImVec4(1, 1, 1, 1), appear));
        }

        // Stage
        const float left = min.x + 28.f * s, right = max.x - 28.f * s, barY = max.y - 46.f * s;
        char percent[16];
        sprintf_s(percent, "%d%%", int(value * 100.f + .5f));
        const ImVec2 percentSize = large->CalcTextSizeA(34.f * s, FLT_MAX, 0.f, percent);
        draw.AddText(large, 34.f * s, ImVec2(right - percentSize.x, barY - 44.f * s), Color(text), percent);
        std::string stage = line;
        const float limit = right - left - 110.f * s;
        bool cut = false;
        while (!stage.empty() && font->CalcTextSizeA(16.f * s, FLT_MAX, 0.f, stage.c_str()).x > limit)
        {
            size_t end = stage.size() - 1;
            while (end && (static_cast<unsigned char>(stage[end]) & 0xC0) == 0x80) --end;
            stage.resize(end);
            cut = true;
        }
        if (cut) stage += "...";
        draw.AddText(font, 16.f * s, ImVec2(left, barY - 28.f * s), Color(text, .85f), stage.c_str());

        // Bar with a running highlight
        const float h = 8.f * s, length = right - left;
        draw.AddRectFilled(ImVec2(left, barY), ImVec2(right, barY + h), Color(SDKBackdrop::Mix(bg, text, .13f)), h * .5f);
        const float end = left + (std::max)(h, length * (value < 0.f ? 0.f : value > 1.f ? 1.f : value));
        SDKBackdrop::Glow(&draw, ImVec2(end, barY + h * .5f), 22.f * s, accent, .5f);
        draw.AddRectFilled(ImVec2(left, barY), ImVec2(end, barY + h), Color(accent), h * .5f);
        if (look.motion && end - left > h * 2.f)
        {
            const float run = std::fmod(time * .7f, 1.f) * 1.5f - .25f, center = left + (end - left) * run, half = 46.f * s;
            draw.PushClipRect(ImVec2(left + h * .5f, barY), ImVec2(end - h * .5f, barY + h), true);
            const ImU32 none = Color(ImVec4(1, 1, 1, 1), 0.f), bright = Color(ImVec4(1, 1, 1, 1), .38f);
            draw.AddRectFilledMultiColor(ImVec2(center - half, barY), ImVec2(center, barY + h), none, bright, bright, none);
            draw.AddRectFilledMultiColor(ImVec2(center, barY), ImVec2(center + half, barY + h), bright, none, none, bright);
            draw.PopClipRect();
        }
        if (all > 0.f)
        {
            char counter[64];
            sprintf_s(counter, "%.0f of %.0f", done, all);
            draw.AddText(font, 13.f * s, ImVec2(left, barY + h + 7.f * s), Color(text, .45f), counter);
        }
        draw.AddRect(ImVec2(min.x + .5f, min.y + .5f), ImVec2(max.x - .5f, max.y - .5f), Color(accent, .7f), rounding, 0, 1.4f * s);
        (void)opacity;
    }

    void Render(IDirect3DDevice9* device, const ImDrawList& draw, int width, int height, float opacity, bool closing)
    {
        device->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.f, 0);
        if (FAILED(device->BeginScene())) return;
        // The whole picture fades and grows a little
        const float alpha = opacity < 0.f ? 0.f : opacity * opacity * (3.f - 2.f * opacity);
        const float grow = look.motion ? (closing ? .97f + .03f * alpha : .94f + .06f * alpha) : 1.f;
        const ImVec2 center(width * .5f, height * .5f);
        static thread_local std::vector<Vertex> vertices;
        vertices.resize(draw.VtxBuffer.Size);
        for (int i = 0; i < draw.VtxBuffer.Size; ++i)
        {
            const ImDrawVert& v = draw.VtxBuffer[i];
            const DWORD a = DWORD((v.col >> IM_COL32_A_SHIFT & 0xFF) * alpha);
            vertices[i] = { center.x + (v.pos.x - center.x) * grow, center.y + (v.pos.y - center.y) * grow, 0.f,
                D3DCOLOR_ARGB(a, v.col >> IM_COL32_R_SHIFT & 0xFF, v.col >> IM_COL32_G_SHIFT & 0xFF, v.col >> IM_COL32_B_SHIFT & 0xFF), v.uv.x, v.uv.y };
        }
        device->SetPixelShader(nullptr);
        device->SetVertexShader(nullptr);
        device->SetFVF(vertexFormat);
        const struct { D3DRENDERSTATETYPE state; DWORD value; } states[] = {
            {D3DRS_ZENABLE, FALSE}, {D3DRS_ZWRITEENABLE, FALSE}, {D3DRS_CULLMODE, D3DCULL_NONE}, {D3DRS_LIGHTING, FALSE}, {D3DRS_FOGENABLE, FALSE},
            {D3DRS_ALPHATESTENABLE, FALSE}, {D3DRS_ALPHABLENDENABLE, TRUE}, {D3DRS_BLENDOP, D3DBLENDOP_ADD}, {D3DRS_SRCBLEND, D3DBLEND_SRCALPHA},
            {D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA}, {D3DRS_SEPARATEALPHABLENDENABLE, TRUE}, {D3DRS_BLENDOPALPHA, D3DBLENDOP_ADD},
            {D3DRS_SRCBLENDALPHA, D3DBLEND_ONE}, {D3DRS_DESTBLENDALPHA, D3DBLEND_INVSRCALPHA}, {D3DRS_SCISSORTESTENABLE, TRUE}};
        for (const auto& state : states) device->SetRenderState(state.state, state.value);
        device->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
        device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        device->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
        device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        device->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
        device->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
        device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
        const float l = .5f, r = width + .5f, top = .5f, bottom = height + .5f;
        const D3DMATRIX identity = { { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } } };
        const D3DMATRIX projection = { { { 2.f / (r - l), 0, 0, 0, 0, 2.f / (top - bottom), 0, 0, 0, 0, .5f, 0,
            (l + r) / (l - r), (top + bottom) / (bottom - top), .5f, 1.f } } };
        device->SetTransform(D3DTS_WORLD, &identity);
        device->SetTransform(D3DTS_VIEW, &identity);
        device->SetTransform(D3DTS_PROJECTION, &projection);
        for (const ImDrawCmd& command : draw.CmdBuffer)
        {
            if (command.UserCallback)
            {
                device->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
                continue;
            }
            // The liquid glass id is a marker of imgui_impl_dx9, this renderer has no backdrop for it
            if (!command.ElemCount || ModernUI::IsGlassTexture(command.TextureId)) continue;
            const RECT clip = { LONG(center.x + (command.ClipRect.x - center.x) * grow), LONG(center.y + (command.ClipRect.y - center.y) * grow),
                LONG(center.x + (command.ClipRect.z - center.x) * grow + 1.f), LONG(center.y + (command.ClipRect.w - center.y) * grow + 1.f) };
            if (clip.right <= clip.left || clip.bottom <= clip.top) continue;
            device->SetScissorRect(&clip);
            device->SetTexture(0, reinterpret_cast<IDirect3DBaseTexture9*>(command.TextureId));
            device->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, UINT(vertices.size()), command.ElemCount / 3,
                draw.IdxBuffer.Data + command.IdxOffset, sizeof(ImDrawIdx) == 2 ? D3DFMT_INDEX16 : D3DFMT_INDEX32, vertices.data(), sizeof(Vertex));
        }
        device->EndScene();
    }

    static unsigned __stdcall Main(void* argument)
    {
        // The state outlives the object which started it
        std::unique_ptr<std::shared_ptr<State>> state(static_cast<std::shared_ptr<State>*>(argument));
        (*state)->Run();
        return 0;
    }
};

void SDKLoading::Suspend(bool suspend) { suspended += suspend ? 1 : -1; }
SDKLoading::SDKLoading() {}
SDKLoading::~SDKLoading() { Stop(true); }

bool SDKLoading::Start(HWND owner, const Look& look)
{
    Stop(false);
    // The main window is not replaced by its gray copy while the editor works
    DisableProcessWindowsGhosting();
    state = std::make_shared<State>();
    state->look = look;
    state->owner = owner;
    if (owner) GetWindowRect(owner, &state->ownerRect);
    auto* argument = new std::shared_ptr<State>(state);
    state->thread = reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, &State::Main, argument, 0, nullptr));
    if (!state->thread)
    {
        delete argument;
        state.reset();
        return false;
    }
    return true;
}

void SDKLoading::Update(const std::string& text, float fraction, float completed, float total)
{
    if (!state) return;
    std::lock_guard<std::mutex> lock(state->mutex);
    state->text = text;
    state->fraction = fraction;
    state->completed = completed;
    state->total = total;
}

void SDKLoading::Stop(bool wait)
{
    if (!state) return;
    state->stop = true;
    if (wait && state->thread) WaitForSingleObject(state->thread, 3000);
    if (wait) state.reset();
}
