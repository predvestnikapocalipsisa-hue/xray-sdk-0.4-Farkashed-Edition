#ifdef XR_IMGUI_STANDALONE
#include <windows.h>
#include <d3d9.h>
#include "imgui.h"
#else
#include "stdafx.h"
#endif
#include "SDKMessageBox.h"
#include "SDKBackdrop.h"
#include "SDKLoading.h"
#include "ModernUI.h"
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#include "imgui_impl_dx9.h"
#include "imgui_impl_win32.h"
#include "../../LauncherAssets/ResourceIds.h"
#include <mmsystem.h>
#include <commdlg.h>
#include <cmath>
#pragma comment(lib, "comdlg32.lib")
#include <algorithm>
#include <string>
#include <vector>
#include <mutex>
#include <deque>
#include <cstdint>
#include <memory>
#pragma comment(lib, "winmm.lib")

extern LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace
{
    constexpr UINT dialogMessage = WM_APP + 0x3A1;
    HWND editorOwner = nullptr;
    bool soundEnabled = true;
    float soundVolume = 1.f;
    std::string customSoundPath; // UTF-8, including paths outside the SDK directory
    std::string soundSettingsError;
    std::wstring WideUTF8(const std::string& text)
    {
        if (text.empty()) return {};
        const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.c_str(), -1, nullptr, 0);
        if (!count) return {};
        std::vector<wchar_t> result(count);
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.c_str(), -1, result.data(), count);
        return result.data();
    }
    struct Request
    {
        HWND owner;
        const char* text;
        const char* title;
        UINT flags;
        const char* const* captions;
        bool utf8 = false;
        bool fourChoice = false;
    };
    struct Notification { std::string text, title; UINT flags; };
    std::mutex notificationsMutex;
    std::deque<Notification> notifications;
    struct Dialog
    {
        ImGuiContext* context = nullptr;
        int result = 0;
        int closeResult = IDCANCEL;
        int dragHeight = 28;
        int closeLeft = 460;
        bool closing = false;
        float opacity = 0.0f;
        float closeOpacity = 0.0f;
        ULONGLONG transitionStart = 0;

        void Close(int answer)
        {
            if (closing) return;
            result = answer;
            closing = true;
            closeOpacity = opacity;
            transitionStart = GetTickCount64();
        }
    };
    std::string UTF8(const char* text)
    {
        if (!text || !*text) return {};
        const int length = MultiByteToWideChar(1251, 0, text, -1, nullptr, 0);
        std::vector<wchar_t> wide(length);
        MultiByteToWideChar(1251, 0, text, -1, wide.data(), length);
        const int count = WideCharToMultiByte(CP_UTF8, 0, wide.data(), -1, nullptr, 0, nullptr, nullptr);
        std::vector<char> result(count);
        WideCharToMultiByte(CP_UTF8, 0, wide.data(), -1, result.data(), count, nullptr, nullptr);
        return result.data();
    }
    std::string UTF8(const wchar_t* text)
    {
        if (!text || !*text) return {};
        const int count = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
        std::vector<char> result(count);
        WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), count, nullptr, nullptr);
        return result.data();
    }
    LRESULT CALLBACK DialogProc(HWND window, UINT message, WPARAM w, LPARAM l)
    {
        auto* dialog = reinterpret_cast<Dialog*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE)
        {
            dialog = static_cast<Dialog*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(dialog));
        }
        if (dialog && message == WM_CLOSE)
        {
            dialog->Close(dialog->closeResult);
            return 0;
        }
        if (message == WM_ERASEBKGND) return 1;
        // Activating an unfocused dialog must preserve the same mouse click.
        // The first click should reach ImGui, rather than only focus the HWND.
        if (dialog && message == WM_MOUSEACTIVATE)
        {
            SetFocus(window);
            return MA_ACTIVATE;
        }
        if (dialog && dialog->context)
        {
            ImGuiContext* saved = ImGui::GetCurrentContext();
            ImGui::SetCurrentContext(dialog->context);
            // The window can open under a cursor which does not move: a click brings its own position
            if (message == WM_LBUTTONDOWN || message == WM_LBUTTONUP || message == WM_LBUTTONDBLCLK)
                ImGui::GetIO().AddMousePosEvent(float(static_cast<short>(LOWORD(l))), float(static_cast<short>(HIWORD(l))));
            const LRESULT handled = ImGui_ImplWin32_WndProcHandler(window, message, w, l);
            ImGui::SetCurrentContext(saved);
            if (handled) return handled;
        }
        // The ImGui title bar can be dragged like an ordinary separate window.
        if (message == WM_NCHITTEST)
        {
            POINT point{ static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l)) };
            ScreenToClient(window, &point);
            if (dialog && point.y >= 0 && point.y < dialog->dragHeight && point.x < dialog->closeLeft)
                return HTCAPTION;
        }
        return DefWindowProcW(window, message, w, l);
    }
    struct Sound
    {
        HMODULE assets = nullptr;
        wchar_t path[MAX_PATH]{};
        std::wstring alias;
        bool Open(const wchar_t* filename)
        {
            if (!filename || !*filename) return false;
            const std::wstring candidate = L"xr_dialog_" + std::to_wstring(reinterpret_cast<uintptr_t>(this));
            const std::wstring command = L"open \"" + std::wstring(filename) + L"\" type mpegvideo alias " + candidate;
            if (mciSendStringW(command.c_str(), nullptr, 0, nullptr)) return false;
            alias = candidate;
            return true;
        }
        // flags: of the message box, they choose the sound
        void Prepare(UINT flags = MB_ICONERROR)
        {
            wchar_t modulePath[MAX_PATH]{};
            GetModuleFileNameW(nullptr, modulePath, MAX_PATH);
            wchar_t* separator = wcsrchr(modulePath, L'\\');
            if (!separator) return;
            *(separator + 1) = 0;
            const std::wstring dll = std::wstring(modulePath) + L"LauncherAssets.dll";
            assets = LoadLibraryExW(dll.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
            // Assets also contain the dialog font, so load them even when muted
            // or using custom audio. Custom audio does not require this DLL.
            if (!soundEnabled) return;
            if (!customSoundPath.empty())
            {
                const auto filename = WideUTF8(customSoundPath);
                Open(filename.c_str());
                return; // Missing/unplayable custom files stay silent.
            }
            if (!assets) return;
            const UINT icon = flags & MB_ICONMASK, type = flags & MB_TYPEMASK;
            // "Save the changes?" before closing has its own sound
            const int id = icon == MB_ICONERROR ? IDR_SFX_ERROR
                : icon == MB_ICONWARNING ? (type == MB_YESNOCANCEL && !(flags & SDKDialogs::FourChoice) ? IDR_SFX_CLOSE_WARNING : IDR_SFX_WARNING)
                : icon == MB_ICONINFORMATION ? IDR_SFX_INFO : IDR_SFX_DRAW;
            HRSRC resource = FindResourceW(assets, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));
            // an older asset library has only one sound
            if (!resource) resource = FindResourceW(assets, MAKEINTRESOURCEW(IDR_SDK_ERROR_SOUND), MAKEINTRESOURCEW(10));
            HGLOBAL data = resource ? LoadResource(assets, resource) : nullptr;
            const DWORD size = resource ? SizeofResource(assets, resource) : 0;
            const void* bytes = data ? LockResource(data) : nullptr;
            wchar_t directory[MAX_PATH]{};
            if (!bytes || !size || !GetTempPathW(MAX_PATH, directory) ||
                !GetTempFileNameW(directory, L"xrs", 0, path)) return;
            HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                FILE_ATTRIBUTE_TEMPORARY, nullptr);
            if (file == INVALID_HANDLE_VALUE) return;
            DWORD written = 0;
            const bool success = WriteFile(file, bytes, size, &written, nullptr) && written == size;
            CloseHandle(file);
            if (!success) return;
            Open(path);
        }
        void Play()
        {
            if (!alias.empty())
            {
                const std::wstring volume = L"setaudio " + alias + L" volume to " + std::to_wstring(int(soundVolume * 1000.f));
                mciSendStringW(volume.c_str(), nullptr, 0, nullptr);
                if (soundVolume > 0.f) mciSendStringW((L"play " + alias + L" from 0").c_str(), nullptr, 0, nullptr);
            }
        }
        ~Sound()
        {
            if (!alias.empty()) mciSendStringW((L"close " + alias).c_str(), nullptr, 0, nullptr);
            if (path[0]) DeleteFileW(path);
            if (assets) FreeLibrary(assets);
        }
    };
    std::unique_ptr<Sound> soundPreview;

    // Everything after the opaque panel keeps the alpha of the window
    void OpaquePart(const ImDrawList*, const ImDrawCmd* command)
    {
        static_cast<IDirect3DDevice9*>(command->UserCallbackData)->SetRenderState(D3DRS_COLORWRITEENABLE,
            D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
    }

    int ShowDialog(const Request& request)
    {
        ImGuiContext* saved = ImGui::GetCurrentContext();
        // Each popup has its own device/context: calling from inside an editor frame
        // must not end that frame or overwrite its renderer resources.
        ImGuiStyle style;
        float fontSize = 16.0f;
        if (saved) { style = ImGui::GetStyle(); fontSize = (std::max)(14.0f, ImGui::GetFontSize()); }
        else ImGui::StyleColorsDark(&style);
        const float scale = (std::max)(1.0f, fontSize / 16.0f);
        const std::string text = request.utf8 ? request.text : UTF8(request.text);
        const std::string title = request.utf8 ? request.title : UTF8(request.title);
        std::vector<int> buttons;
        if (request.fourChoice)
            buttons = { IDYES, IDNO, SDKDialogs::YesToAll, SDKDialogs::NoToAll };
        else switch (request.flags & MB_TYPEMASK)
        {
        case MB_OKCANCEL: buttons = { IDOK, IDCANCEL }; break;
        case MB_YESNO: buttons = { IDYES, IDNO }; break;
        case MB_YESNOCANCEL: buttons = { IDYES, IDNO, IDCANCEL }; break;
        case MB_ABORTRETRYIGNORE: buttons = { IDABORT, IDRETRY, IDIGNORE }; break;
        case MB_RETRYCANCEL: buttons = { IDRETRY, IDCANCEL }; break;
        default: buttons = { IDOK }; break;
        }
        std::vector<std::string> captions;
        for (const int id : buttons)
        {
            const char* caption = id == IDYES ? "Yes" : id == IDNO ? "No" :
                id == IDCANCEL ? "Cancel" : id == IDABORT ? "Abort" :
                id == IDRETRY ? "Retry" : id == IDIGNORE ? "Ignore" :
                id == SDKDialogs::YesToAll ? "Yes to all" : id == SDKDialogs::NoToAll ? "No to all" : "OK";
            const int custom = id == IDYES ? 0 : id == IDNO ? 1 : id == IDCANCEL ? 2 :
                id == SDKDialogs::YesToAll ? 3 : id == SDKDialogs::NoToAll ? 4 : -1;
            if (custom >= 0 && request.captions && request.captions[custom])
                caption = request.captions[custom];
            captions.push_back(UTF8(caption));
        }
        Dialog dialog;
        dialog.closeResult = (request.flags & MB_TYPEMASK) == MB_ABORTRETRYIGNORE ? IDABORT : buttons.back();
        int defaultButton = static_cast<int>((request.flags & MB_DEFMASK) >> 8);
        defaultButton = (std::min)(defaultButton, static_cast<int>(buttons.size())-1);
        SDKLoading::Suspend(true);
        struct Resume { ~Resume() { SDKLoading::Suspend(false); } } resume;

        // Fonts come first: the size of the window depends on the text
        dialog.context = ImGui::CreateContext();
        ImGui::SetCurrentContext(dialog.context);
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        ImFontGlyphRangesBuilder glyphBuilder;
        glyphBuilder.AddText(text.c_str());
        glyphBuilder.AddText(title.c_str());
        for (const auto& caption : captions) glyphBuilder.AddText(caption.c_str());
        ImVector<ImWchar> requestedGlyphs;
        glyphBuilder.BuildRanges(&requestedGlyphs);
        glyphBuilder.AddRanges(io.Fonts->GetGlyphRangesCyrillic());
        ImVector<ImWchar> glyphRanges;
        glyphBuilder.BuildRanges(&glyphRanges);
        // Keys are handled below: ImGui navigation would switch off the mouse until it moves
        Sound sound;
        // The supplied MP3 and the same SDK font come from the portable asset DLL.
        sound.Prepare(request.flags);
        HRSRC fontResource = sound.assets ? FindResourceW(sound.assets,
            MAKEINTRESOURCEW(IDR_LAUNCHER_FONT), MAKEINTRESOURCEW(10)) : nullptr;
        HGLOBAL fontData = fontResource ? LoadResource(sound.assets, fontResource) : nullptr;
        if (fontData)
        {
            ImFontConfig config;
            config.FontDataOwnedByAtlas = false;
            config.OversampleH = 2;
            io.Fonts->AddFontFromMemoryTTF(LockResource(fontData),
                static_cast<int>(SizeofResource(sound.assets, fontResource)), 16.f * scale,
                &config, glyphRanges.Data);
        }
        else io.Fonts->AddFontDefault();
        io.Fonts->Build();
        // Merge the requested characters from Windows fallback fonts. Keep the
        // SDK face for existing glyphs and avoid baking entire CJK alphabets.
        wchar_t windowsDirectory[MAX_PATH];
        const UINT windowsLength = GetWindowsDirectoryW(windowsDirectory, MAX_PATH);
        if (windowsLength && windowsLength < MAX_PATH)
        {
            for (const auto* name : {L"segoeui.ttf", L"malgun.ttf", L"meiryo.ttc", L"msyh.ttc"})
            {
                bool missing = false;
                for (int range = 0; requestedGlyphs[range]; range += 2)
                    for (unsigned code = requestedGlyphs[range]; code <= requestedGlyphs[range + 1]; ++code)
                        if (code >= 32 && !io.Fonts->Fonts[0]->FindGlyphNoFallback(static_cast<ImWchar>(code)))
                            missing = true;
                if (!missing) break;
                const std::wstring path = std::wstring(windowsDirectory) + L"\\Fonts\\" + name;
                if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
                ImFontConfig config;
                config.MergeMode = true;
                config.OversampleH = 2;
                if (io.Fonts->AddFontFromFileTTF(UTF8(path.c_str()).c_str(), 16.f * scale,
                    &config, glyphRanges.Data)) io.Fonts->Build();
            }
        }
        ImFont* font = io.Fonts->Fonts[0];
        const float size = font->FontSize, margin = 26.f * scale, padding = 24.f * scale, plate = 44.f * scale;
        const float textLeft = padding + plate + 16.f * scale;
        const auto measure = [&](const std::string& value, float wrap) { return font->CalcTextSizeA(size, FLT_MAX, wrap, value.c_str()); };
        float buttonsWidth = 0.f;
        std::vector<float> buttonWidths;
        for (const std::string& caption : captions)
        {
            buttonWidths.push_back((std::max)(92.f * scale, measure(caption, 0.f).x + 34.f * scale));
            buttonsWidth += buttonWidths.back() + 8.f * scale;
        }
        const float headerWidth = textLeft + measure(title, 0.f).x * 1.2f + 110.f * scale;
        float panelWidth = (std::max)(textLeft + padding + measure(text, 0.f).x + 14.f * scale, (std::max)(headerWidth, buttonsWidth + padding * 2.f));
        panelWidth = std::floor((std::max)(420.f * scale, (std::min)(panelWidth, 720.f * scale)));
        panelWidth = (std::max)(panelWidth, std::floor(buttonsWidth + padding * 2.f));
        const float header = 78.f * scale, footer = 62.f * scale;
        const float textWidth = panelWidth - textLeft - padding;
        const float textHeight = measure(text, textWidth - 12.f * scale).y + 10.f * scale;

        RECT work{};
        MONITORINFO monitor{ sizeof(monitor) };
        GetMonitorInfoW(MonitorFromWindow(request.owner, MONITOR_DEFAULTTONEAREST), &monitor);
        work = monitor.rcWork;
        const float bodyLimit = (std::min)(380.f * scale, (work.bottom - work.top) * .9f - header - footer - margin * 2.f);
        const float body = std::floor((std::max)(44.f * scale, (std::min)(textHeight, bodyLimit)) + 12.f * scale);
        const float panelHeight = header + body + footer;
        const int width = static_cast<int>(panelWidth + margin * 2.f), height = static_cast<int>(panelHeight + margin * 2.f);
        RECT area = work;
        if (request.owner && !IsIconic(request.owner) && IsWindowVisible(request.owner)) GetWindowRect(request.owner, &area);
        const int left = (std::max)(int(work.left), (std::min)(int(area.left + (area.right - area.left - width) / 2), int(work.right) - width));
        const int topY = (std::max)(int(work.top), (std::min)(int(area.top + (area.bottom - area.top - height) / 2), int(work.bottom) - height));
        dialog.dragHeight = static_cast<int>(margin + header * .8f);
        dialog.closeLeft = static_cast<int>(width - margin - 84.f * scale);
        WNDCLASSW cls{};
        cls.lpfnWndProc = DialogProc;
        // Launcher and SDKRuntime each link ImGui; their window procedures must
        // remain associated with their own module/backend instance.
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&DialogProc), &cls.hInstance);
        cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
        cls.lpszClassName = L"XRaySDKImGuiMessage";
        RegisterClassW(&cls);
        ImGuiContext* own = dialog.context;
        dialog.context = nullptr; // no messages for ImGui until its backends are ready
        HWND window = CreateWindowExW(0, cls.lpszClassName, L"X-Ray SDK", WS_POPUP, left, topY, width, height,
            request.owner, nullptr, cls.hInstance, &dialog);
        // Rounded corners and the shadow are composed by DWM from the alpha of the back buffer
        if (window)
        {
            const MARGINS glass = { -1, -1, -1, -1 };
            DwmExtendFrameIntoClientArea(window, &glass);
            DWM_BLURBEHIND blur{};
            blur.dwFlags = DWM_BB_ENABLE | DWM_BB_BLURREGION;
            blur.fEnable = TRUE;
            blur.hRgnBlur = CreateRectRgn(0, 0, -1, -1);
            DwmEnableBlurBehindWindow(window, &blur);
            DeleteObject(blur.hRgnBlur);
        }
        IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
        IDirect3DDevice9* device = nullptr;
        D3DPRESENT_PARAMETERS parameters{};
        parameters.Windowed = TRUE;
        parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
        parameters.BackBufferFormat = D3DFMT_A8R8G8B8;
        parameters.BackBufferWidth = width;
        parameters.BackBufferHeight = height;
        parameters.hDeviceWindow = window;
        parameters.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
        if (!window || !d3d || FAILED(d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL,
            window, D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &parameters, &device)))
        {
            if (device) device->Release();
            if (d3d) d3d->Release();
            if (window) DestroyWindow(window);
            UnregisterClassW(cls.lpszClassName, cls.hInstance);
            ImGui::DestroyContext(own);
            ImGui::SetCurrentContext(saved);
            if (!request.utf8)
                return MessageBoxA(request.owner, request.text, request.title,
                    request.fourChoice ? (request.flags & ~SDKDialogs::FourChoice) : request.flags);
            const auto wide = [](const char* value)
            {
                const int count = MultiByteToWideChar(CP_UTF8, 0, value, -1, nullptr, 0);
                std::vector<wchar_t> result(count);
                MultiByteToWideChar(CP_UTF8, 0, value, -1, result.data(), count);
                return std::wstring(result.data());
            };
            return MessageBoxW(request.owner, wide(request.text).c_str(), wide(request.title).c_str(),
                request.fourChoice ? (request.flags & ~SDKDialogs::FourChoice) : request.flags);
        }
        dialog.context = own;
        ImGui::SetCurrentContext(own);
        ImGuiStyle& look = ImGui::GetStyle();
        look = style;
        look.Alpha = 1.f;
        look.WindowBorderSize = look.ChildBorderSize = 0.f;
        look.WindowMinSize = ImVec2(1.f, 1.f);
        look.ItemSpacing = ImVec2(8.f * scale, 4.f * scale);
        look.FramePadding = ImVec2(10.f * scale, 6.f * scale);
        look.FrameRounding = (std::min)(look.FrameRounding, 9.f * scale);
        ImGui_ImplWin32_Init(window);
        ImGui_ImplDX9_Init(device);
        const bool enabled = request.owner && IsWindowEnabled(request.owner);
        if (enabled) EnableWindow(request.owner, FALSE);
        dialog.transitionStart = GetTickCount64();
        bool first = true;
        bool quitting = false;
        SDKBackdrop::Embers embers;
        const UINT icon = request.flags & MB_ICONMASK;
        const char* kind = icon == MB_ICONERROR ? "Error" : icon == MB_ICONWARNING ? "Warning" :
            icon == MB_ICONINFORMATION ? "Information" : "Confirmation";
        const char* kindIcon = icon == MB_ICONERROR ? "Error" : icon == MB_ICONWARNING ? "Warning" : icon == MB_ICONINFORMATION ? "Info" : "Success";
        const ImVec4 themeAccent = look.Colors[ImGuiCol_CheckMark];
        const ImVec4 accent = icon == MB_ICONERROR ? ImVec4(.95f, .29f, .32f, 1) : icon == MB_ICONWARNING ? ImVec4(1, .70f, .22f, 1) : themeAccent;
        float copied = 0.f;
        int chosen = -1, held = -1; // button chosen with keys, button under the pressed mouse
        while (true)
        {
            MSG message;
            // Pump this window only; the suspended editor frame must not reenter.
            while (PeekMessageW(&message, window, 0, 0, PM_REMOVE))
            {
                if (message.message == WM_QUIT)
                {
                    PostQuitMessage(static_cast<int>(message.wParam));
                    dialog.result = dialog.closeResult;
                    quitting = true;
                    break;
                }
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            if (quitting) break;
            const float duration = dialog.closing ? 140.0f : 220.0f;
            const float progress = (std::min)(1.0f,
                static_cast<float>(GetTickCount64() - dialog.transitionStart) / duration);
            const float eased = progress * progress * (3.0f - 2.0f * progress);
            dialog.opacity = dialog.closing ? dialog.closeOpacity * (1.0f - eased) : eased;
            // Preserve the selected answer, but keep rendering until the fade finishes.
            if (dialog.closing && progress >= 1.0f) break;
            const HRESULT status = device->TestCooperativeLevel();
            if (status == D3DERR_DEVICELOST) { Sleep(16); continue; }
            if (status == D3DERR_DEVICENOTRESET)
            {
                ImGui_ImplDX9_InvalidateDeviceObjects();
                if (FAILED(device->Reset(&parameters))) { Sleep(16); continue; }
            }
            ImGui_ImplDX9_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();
            const float time = float(ImGui::GetTime()), dt = (std::min)(io.DeltaTime, .05f);
            const bool motion = look.MotionSpeed > 0.f;
            ImGui::SetNextWindowPos(ImVec2(0, 0));
            ImGui::SetNextWindowSize(io.DisplaySize);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
            ImGui::Begin("##SDKMessage", nullptr, ImGuiWindowFlags_NoDecoration |
                ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse);
            ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, 1.0f);
            ImGui::BeginDisabled(dialog.closing);
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const ImVec2 min(margin, margin), max(margin + panelWidth, margin + panelHeight);
            const float rounding = 14.f * scale;
            const ImVec4 background = look.Colors[ImGuiCol_WindowBg], ink = look.Colors[ImGuiCol_Text];
            SDKBackdrop::Shadow(draw, min, max, rounding, margin * .9f, 1.f);
            ImVec4 base = SDKBackdrop::Mix(background, ink, .02f);
            base.w = 1.f;
            draw->AddRectFilled(min, max, SDKBackdrop::Color(base), rounding);
            // ---- live background
            const SDKBackdrop::Shape shape = { min, max, rounding };
            draw->AddCallback(&OpaquePart, device);
            const float breath = motion ? .5f + .5f * std::sin(time * 1.7f) : .5f;
            const ImVec2 center(min.x + padding + plate * .5f, min.y + 20.f * scale + plate * .5f);
            SDKBackdrop::Glow(draw, center, (150.f + 24.f * breath) * scale, accent, .20f + .06f * breath, &shape);
            if (motion) embers.Draw(draw, min, max, time, dt, scale, accent, .55f, 20, rounding);
            // ---- header
            if (motion)
            {
                const float ring = std::fmod(time * .55f, 1.f);
                draw->AddRect(ImVec2(center.x - plate * (.5f + ring * .28f), center.y - plate * (.5f + ring * .28f)), ImVec2(center.x + plate * (.5f + ring * .28f), center.y + plate * (.5f + ring * .28f)),
                    SDKBackdrop::Color(accent, (1.f - ring) * .35f), (12.f + ring * 8.f) * scale, 0, 1.5f * scale);
            }
            draw->AddRectFilled(ImVec2(center.x - plate * .5f, center.y - plate * .5f), ImVec2(center.x + plate * .5f, center.y + plate * .5f), SDKBackdrop::Color(accent, .22f), 12.f * scale);
            const float glyph = 24.f * scale;
            ModernUI::DrawPath(ModernUI::IconPath(kindIcon), ImVec2(center.x - glyph * .5f, center.y - glyph * .5f), glyph, SDKBackdrop::Color(accent), draw);
            draw->AddText(font, size * .85f, ImVec2(min.x + textLeft, min.y + 21.f * scale), SDKBackdrop::Color(accent), kind);
            draw->PushClipRect(min, ImVec2(max.x - 84.f * scale, max.y), true);
            draw->AddText(font, size * 1.2f, ImVec2(min.x + textLeft, min.y + 22.f * scale + size * .95f), SDKBackdrop::Color(ink), title.c_str());
            draw->PopClipRect();
            const float tool = 28.f * scale;
            ImGui::SetCursorScreenPos(ImVec2(max.x - 16.f * scale - tool, min.y + 16.f * scale));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.f * scale, 6.f * scale));
            if (ModernUI::IconButton("close", "Close", tool)) dialog.Close(dialog.closeResult);
            ImGui::SetCursorScreenPos(ImVec2(max.x - 20.f * scale - tool * 2.f, min.y + 16.f * scale));
            copied = (std::max)(0.f, copied - dt);
            const bool shortcut = io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false);
            if (ModernUI::IconButton("copy", copied > 0.f ? "Check" : "Copy", tool, copied > 0.f ? "Copied" : "Copy the text", copied > 0.f) || shortcut)
            {
                ImGui::SetClipboardText((title + "\r\n" + text).c_str());
                copied = 1.6f;
            }
            ImGui::PopStyleVar();
            // ---- text
            ImGui::SetCursorScreenPos(ImVec2(min.x + textLeft, min.y + header));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
            ImGui::BeginChild("Message", ImVec2(textWidth + padding * .5f, body - 12.f * scale), false);
            ImGui::PushTextWrapPos(textWidth - 4.f * scale);
            ImGui::TextUnformatted(text.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndChild();
            ImGui::PopStyleColor();
            // ---- footer
            const float footerY = max.y - footer;
            draw->AddRectFilled(ImVec2(min.x, footerY), max, SDKBackdrop::Color(ImVec4(0, 0, 0, 1), .18f), rounding, ImDrawFlags_RoundCornersBottom);
            draw->AddLine(ImVec2(min.x, footerY), ImVec2(max.x, footerY), SDKBackdrop::Color(ink, .08f));
            const float buttonHeight = 34.f * scale;
            float x = max.x - padding + 8.f * scale - buttonsWidth;
            const int count = static_cast<int>(buttons.size());
            if (!dialog.closing)
            {
                const bool back = ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Tab));
                const bool forward = ImGui::IsKeyPressed(ImGuiKey_RightArrow) || (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Tab));
                if (back || forward)
                    chosen = chosen < 0 ? defaultButton : (chosen + (forward ? 1 : count - 1)) % count;
                if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))
                    dialog.Close(buttons[chosen < 0 ? defaultButton : chosen]);
                if (chosen >= 0 && ImGui::IsKeyPressed(ImGuiKey_Space, false))
                    dialog.Close(buttons[chosen]);
            }
            for (size_t i = 0; i < buttons.size(); ++i)
            {
                const int id = buttons[i];
                const bool primary = static_cast<int>(i) == defaultButton;
                ImGui::PushID(id);
                const ImVec2 p(x, footerY + (footer - buttonHeight) * .5f), end(p.x + buttonWidths[i], p.y + buttonHeight);
                const bool hovered = io.MousePos.x >= p.x && io.MousePos.y >= p.y && io.MousePos.x < end.x && io.MousePos.y < end.y;
                bool clicked = false;
                if (ImGui::IsMouseClicked(0) && hovered) held = static_cast<int>(i);
                if (ImGui::IsMouseReleased(0) && held == static_cast<int>(i))
                {
                    clicked = hovered;
                    held = -1;
                }
                ImGuiStorage* storage = ImGui::GetStateStorage();
                const float over = ModernUI::AnimateState(storage, ImGui::GetID("over"), hovered);
                const float down = ModernUI::AnimateState(storage, ImGui::GetID("down"), held == static_cast<int>(i), 26.f);
                const float ring = ModernUI::AnimateState(storage, ImGui::GetID("ring"), chosen == static_cast<int>(i), 14.f);
                const float sink = down * scale, corner = 9.f * scale;
                const ImVec2 a(p.x + sink, p.y + sink), b(end.x - sink, end.y - sink);
                ImVec4 fill = SDKBackdrop::Mix(base, ink, .09f + .08f * over), caption = ink;
                if (primary)
                {
                    fill = SDKBackdrop::Mix(SDKBackdrop::Mix(themeAccent, ImVec4(1, 1, 1, 1), over * .13f), ImVec4(0, 0, 0, 1), down * .18f);
                    fill.w = 1.f;
                    caption = SDKBackdrop::Contrast(themeAccent);
                    if (over > 0.f) SDKBackdrop::Shadow(draw, a, b, corner, 8.f * scale, over);
                }
                draw->AddRectFilled(a, b, SDKBackdrop::Color(fill), corner);
                if (!primary) draw->AddRect(a, b, SDKBackdrop::Color(SDKBackdrop::Mix(ink, themeAccent, over), .14f + .4f * over), corner);
                if (ring > 0.f)
                    draw->AddRect(ImVec2(p.x - 3.f * scale, p.y - 3.f * scale), ImVec2(end.x + 3.f * scale, end.y + 3.f * scale), SDKBackdrop::Color(themeAccent, ring * .55f), corner + 3.f * scale, 0, 1.5f * scale);
                const ImVec2 captionSize = font->CalcTextSizeA(size, FLT_MAX, 0.f, captions[i].c_str());
                draw->AddText(font, size, ImVec2(std::floor((p.x + end.x - captionSize.x) * .5f), std::floor((p.y + end.y - captionSize.y) * .5f)), SDKBackdrop::Color(caption), captions[i].c_str());
                if (clicked && !dialog.closing) dialog.Close(id);
                ImGui::PopID();
                x += buttonWidths[i] + 8.f * scale;
            }
            draw->AddRect(ImVec2(min.x + .5f, min.y + .5f), ImVec2(max.x - .5f, max.y - .5f), SDKBackdrop::Color(accent, .5f + .15f * breath), rounding, 0, 1.3f * scale);
            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) dialog.Close(dialog.closeResult);
            ImGui::EndDisabled();
            ImGui::PopStyleVar();
            ImGui::End();
            ImGui::PopStyleVar(2);
            ImGui::Render();
            // The window grows from its middle, an error shakes it once
            ImDrawData* data = ImGui::GetDrawData();
            const float grow = !motion ? 1.f : dialog.closing ? 1.f - .04f * eased : .92f + .08f * ModernUI::EaseBack(progress);
            const float shake = motion && icon == MB_ICONERROR && !dialog.closing && time < .5f ? std::sin(time * 44.f) * (1.f - time / .5f) * 7.f * scale : 0.f;
            const ImVec2 middle(width * .5f, height * .5f);
            for (int n = 0; n < data->CmdListsCount; ++n)
            {
                ImDrawList* list = data->CmdLists[n];
                for (ImDrawVert& vertex : list->VtxBuffer)
                {
                    const ImU32 alpha = (vertex.col & IM_COL32_A_MASK) >> IM_COL32_A_SHIFT;
                    vertex.col = (vertex.col & ~IM_COL32_A_MASK) | (ImU32(alpha * dialog.opacity) << IM_COL32_A_SHIFT);
                    vertex.pos = ImVec2(middle.x + (vertex.pos.x - middle.x) * grow + shake, middle.y + (vertex.pos.y - middle.y) * grow);
                }
                for (ImDrawCmd& command : list->CmdBuffer)
                {
                    ImVec4& clip = command.ClipRect;
                    clip = ImVec4(middle.x + (clip.x - middle.x) * grow + shake, middle.y + (clip.y - middle.y) * grow,
                        middle.x + (clip.z - middle.x) * grow + shake, middle.y + (clip.w - middle.y) * grow);
                }
            }
            device->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.0f, 0);
            if (SUCCEEDED(device->BeginScene()))
            {
                device->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
                ImGui_ImplDX9_RenderDrawData(data);
                device->EndScene();
            }
            device->Present(nullptr, nullptr, nullptr, nullptr);
            if (first)
            {
                ShowWindow(window, SW_SHOW);
                SetForegroundWindow(window);
                SetFocus(window);
                sound.Play();
                dialog.transitionStart = GetTickCount64();
            }
            first = false;
        }
        ImGui_ImplDX9_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext(dialog.context);
        dialog.context = nullptr;
        ImGui::SetCurrentContext(saved);
        device->Release();
        d3d->Release();
        if (enabled) EnableWindow(request.owner, TRUE);
        DestroyWindow(window);
        UnregisterClassW(cls.lpszClassName, cls.hInstance);
        if (enabled) SetForegroundWindow(request.owner);
        return dialog.result;
    }
}

float SDKDialogs::SoundVolume() { return soundVolume; }
void SDKDialogs::SetSoundVolume(float volume)
{
    soundVolume = std::isfinite(volume) ? (std::max)(0.f, (std::min)(1.f, volume)) : 1.f;
    if (soundPreview && !soundPreview->alias.empty())
    {
        const auto command = L"setaudio " + soundPreview->alias + L" volume to " + std::to_wstring(int(soundVolume * 1000.f));
        mciSendStringW(command.c_str(), nullptr, 0, nullptr);
    }
}
bool SDKDialogs::SoundEnabled() { return soundEnabled; }
const char* SDKDialogs::CustomSoundPath() { return customSoundPath.c_str(); }
void SDKDialogs::SetSoundSettings(bool enabled, const char* customPath)
{
    const std::string path = customPath ? customPath : "";
    soundPreview.reset();
    soundEnabled = enabled;
    customSoundPath = path;
    soundSettingsError.clear();
}
bool SDKDialogs::DrawSoundSettings()
{
    bool changed = false;
    if (ImGui::Checkbox("Enable message box sound", &soundEnabled))
    {
        soundPreview.reset();
        changed = true;
    }
    float percent = soundVolume * 100.f;
    if (ImGui::SliderFloat("Volume", &percent, 0.f, 100.f, "%.0f%%"))
    {
        SetSoundVolume(percent / 100.f);
        changed = true;
    }
    ImGui::TextUnformatted(customSoundPath.empty() ? "Sound: Default" : "Sound: Custom");
    if (!customSoundPath.empty())
    {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 350.f);
        ImGui::TextUnformatted(customSoundPath.c_str());
        ImGui::PopTextWrapPos();
    }
    if (ImGui::Button("Choose audio file..."))
    {
        wchar_t filename[32768]{};
        OPENFILENAMEW dialog{sizeof(dialog)};
        dialog.hwndOwner = editorOwner;
        dialog.lpstrFilter = L"Audio files (*.wav;*.mp3)\0*.wav;*.mp3\0All files\0*.*\0\0";
        dialog.lpstrFile = filename;
        dialog.nMaxFile = DWORD(sizeof(filename)/sizeof(filename[0]));
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
        if (GetOpenFileNameW(&dialog))
        {
            soundPreview.reset();
            Sound candidate;
            const auto chosen = UTF8(filename);
            if (chosen.size() >= 4000)
                soundSettingsError = "The selected path is too long to save. Choose a file with a shorter path.";
            else if (candidate.Open(filename))
            {
                customSoundPath = chosen;
                soundSettingsError.clear();
                changed = true;
            }
            else soundSettingsError = "Cannot open this audio file. Choose a playable WAV or MP3 file.";
        }
        else if (CommDlgExtendedError()) soundSettingsError = "Cannot open the audio file picker.";
    }
    if (ImGui::Button("Use default sound"))
    {
        soundPreview.reset();
        customSoundPath.clear();
        soundSettingsError.clear();
        changed = true;
    }
    ImGui::BeginDisabled(!soundEnabled);
    if (ImGui::Button("Test sound"))
    {
        soundPreview.reset(new Sound);
        soundPreview->Prepare();
        if (soundPreview->alias.empty()) soundSettingsError = "Cannot play the selected sound. Check that the file still exists and is supported.";
        else { soundSettingsError.clear(); soundPreview->Play(); }
    }
    ImGui::EndDisabled();
    if (ImGui::Button("Stop preview")) soundPreview.reset();
    if (!soundSettingsError.empty())
    {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 350.f);
        ImGui::TextUnformatted(soundSettingsError.c_str());
        ImGui::PopTextWrapPos();
    }
    return changed;
}

namespace { void StopLoading(); }
void SDKDialogs::Initialize(HWND owner)
{
    editorOwner = owner;
}
void SDKDialogs::Shutdown()
{
    soundPreview.reset();
    EndProgress();
    StopLoading();
    editorOwner = nullptr;
    std::lock_guard<std::mutex> lock(notificationsMutex);
    notifications.clear();
}
bool SDKDialogs::HandleMessage(UINT message, LPARAM parameter, LRESULT& result)
{
    if (message != dialogMessage) return false;
    result = ShowDialog(*reinterpret_cast<Request*>(parameter));
    return true;
}
int SDKDialogs::Show(HWND owner, const char* text, const char* title, UINT flags,
    const char* const* captions)
{
    Request request{ owner ? owner : editorOwner, text, title, flags & ~SDKDialogs::FourChoice, captions, false,
        (flags & SDKDialogs::FourChoice) != 0 };
    if (editorOwner && GetWindowThreadProcessId(editorOwner, nullptr) != GetCurrentThreadId())
        return static_cast<int>(SendMessageW(editorOwner, dialogMessage, 0, reinterpret_cast<LPARAM>(&request)));
    return ShowDialog(request);
}
int SDKDialogs::ShowWide(HWND owner, const wchar_t* text, const wchar_t* title, UINT flags)
{
    const std::string message = UTF8(text), caption = UTF8(title);
    Request request{ owner ? owner : editorOwner, message.c_str(), caption.c_str(), flags, nullptr, true, false };
    if (editorOwner && GetWindowThreadProcessId(editorOwner, nullptr) != GetCurrentThreadId())
        return static_cast<int>(SendMessageW(editorOwner, dialogMessage, 0, reinterpret_cast<LPARAM>(&request)));
    return ShowDialog(request);
}
void SDKDialogs::Notify(const char* text, const char* title, UINT flags)
{
    std::lock_guard<std::mutex> lock(notificationsMutex);
    notifications.push_back({ text ? text : "", title ? title : "", flags });
}
void SDKDialogs::Pump()
{
    Notification notification;
    {
        std::lock_guard<std::mutex> lock(notificationsMutex);
        if (notifications.empty()) return;
        notification = std::move(notifications.front());
        notifications.pop_front();
    }
    Show(editorOwner, notification.text.c_str(), notification.title.c_str(), notification.flags);
}

namespace
{
    // Loading can run inside an ImGui menu callback with the editor's D3D
    // BeginScene still active: the window lives in its own thread and shares nothing with it.
    struct ProgressWindow
    {
        SDKLoading loading;
        HWND owner = nullptr;
        bool ownerEnabled = false;
        float fraction = 0.f;

        bool Create(HWND parent)
        {
            owner = parent;
            SDKLoading::Look look;
            ImGuiStyle style;
            float fontSize = 16.f;
            if (ImGui::GetCurrentContext()) { style = ImGui::GetStyle(); fontSize = (std::max)(14.f, 16.f * ImGui::GetIO().FontGlobalScale); }
            else ImGui::StyleColorsDark(&style);
            look.background = style.Colors[ImGuiCol_WindowBg];
            look.accent = style.Colors[ImGuiCol_CheckMark];
            look.text = style.Colors[ImGuiCol_Text];
            look.scale = (std::max)(1.f, fontSize / 16.f);
            look.motion = style.MotionSpeed > 0.f;
            if (!loading.Start(owner, look)) return false;
            ownerEnabled = owner && IsWindowEnabled(owner);
            if (ownerEnabled) EnableWindow(owner, FALSE);
            return true;
        }
        void Close()
        {
            loading.Stop(false);
            if (ownerEnabled && IsWindow(owner)) EnableWindow(owner, TRUE);
            ownerEnabled = false;
        }
    };
    std::unique_ptr<ProgressWindow> progressWindow;
    bool progressActive = false;
    void StopLoading() { if (progressWindow) progressWindow->loading.Stop(true); }
}

bool SDKDialogs::BeginProgress(HWND owner)
{
    if (progressActive) return true;
    if (!progressWindow) progressWindow.reset(new ProgressWindow);
    progressWindow->fraction = 0.f;
    progressActive = progressWindow->Create(owner ? owner : editorOwner);
    return progressActive;
}

void SDKDialogs::UpdateProgress(const char* text, float completed, float total, float overall, bool)
{
    if (!progressActive) return;
    total = (std::max)(0.f, total);
    completed = (std::max)(0.f, (std::min)(completed, total));
    progressWindow->fraction = overall >= 0.f ?
        (std::max)(progressWindow->fraction, (std::min)(overall, 1.f)) :
        (total > 0.f ? completed / total : 0.f);
    progressWindow->loading.Update(UTF8(text), progressWindow->fraction, completed, total);
    // The thread keeps answering to the system: no message is removed, editor commands must not run now
    MSG message;
    PeekMessageW(&message, nullptr, WM_NULL, WM_NULL, PM_NOREMOVE);
}

void SDKDialogs::EndProgress()
{
    if (!progressActive) return;
    progressActive = false;
    progressWindow->Close();
}
