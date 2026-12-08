#include "stdafx.h"
#include "SDKMessageBox.h"
#include "SDKLocalization.h"
#include "imgui_impl_dx9.h"
#include "imgui_impl_win32.h"
#include "imgui_internal.h"
#include "ModernUI.h"
#include "SDKPanel.h"
#include "MediaPlayer.h"
#include "../../Launcher/DiscordPresence.h"
#include "../../Launcher/UpdateBridge.h"
#include "../../LauncherAssets/ResourceIds.h"
#include <string>
#include <vector>
#include <dwmapi.h>
#include <cmath>
#include <cstring>
#include <memory>
#include <algorithm>
#include <sstream>
#include <d3dx9.h>
#include <shellapi.h>
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shell32.lib")

namespace
{
    FarkashedDiscord::Presence editorPresence;
    HMODULE editorFontAssets = nullptr;
    HWND editorWindow = nullptr;
    bool effectsDirty = true;
    bool customFrame = false;
    RECT mediaControlsRect = {};
    bool mediaPlayerVisible = true;
    float uiScale = 1.f, requestedUIScale = 1.f;
    bool aboutRequested = false;
    bool statusBarVisible = false;
    RECT titleMenuRect = {};
    ImVec4 themeTarget[ImGuiCol_COUNT];
    bool themeReady = false;

    void UpdateTheme()
    {
        if (!themeReady) return;
        ImVec4* colors = ImGui::GetStyle().Colors;
        const float motion = ImGui::GetStyle().MotionSpeed;
        const float t = motion <= 0.f ? 1.f : 1.f-std::exp(-9.f*motion*ImMin(ImGui::GetIO().DeltaTime,.1f));
        for (int i=0;i<ImGuiCol_COUNT;++i)
        {
            const ImVec4 target = themeTarget[i];
            ImVec4 next = ModernUI::Mix(colors[i],target,t);
            if (std::fabs(next.x-target.x)+std::fabs(next.y-target.y)+std::fabs(next.z-target.z)+std::fabs(next.w-target.w) < .006f) next = target;
            colors[i] = next;
        }
    }
    IDirect3DTexture9* aboutLogo = nullptr;
    IDirect3DDevice9* aboutDevice = nullptr;
    float aboutLogoAspect = 1.93f;
    bool aboutLogoAttempted = false;
    std::vector<unsigned char> aboutLogoPixels;
    unsigned aboutSourceWidth = 0, aboutSourceHeight = 0;
    unsigned aboutLogoWidth = 0, aboutLogoHeight = 0;

    void PrepareAboutLogo(unsigned targetWidth)
    {
        if (!aboutDevice) return;
        if (!aboutLogoAttempted)
        {
            aboutLogoAttempted = true;
            HRSRC resource = editorFontAssets ? FindResourceW(editorFontAssets,MAKEINTRESOURCEW(IDR_LAUNCHER_LOGO),MAKEINTRESOURCEW(10)) : nullptr;
            HGLOBAL loaded = resource ? LoadResource(editorFontAssets,resource) : nullptr;
            void* bytes = loaded ? LockResource(loaded) : nullptr;
            const DWORD size = resource ? SizeofResource(editorFontAssets,resource) : 0;
            D3DXIMAGE_INFO info = {};
            IDirect3DTexture9* source = nullptr;
            if (bytes && SUCCEEDED(D3DXGetImageInfoFromFileInMemory(bytes,size,&info)) && info.Height &&
                SUCCEEDED(D3DXCreateTextureFromFileInMemoryEx(aboutDevice,bytes,size,info.Width,info.Height,
                    1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,D3DX_FILTER_NONE,D3DX_FILTER_NONE,0,nullptr,nullptr,&source)))
            {
                D3DSURFACE_DESC description = {};
                D3DLOCKED_RECT locked = {};
                source->GetLevelDesc(0,&description);
                if (SUCCEEDED(source->LockRect(0,&locked,nullptr,D3DLOCK_READONLY)))
                {
                    aboutSourceWidth = description.Width; aboutSourceHeight = description.Height;
                    aboutLogoPixels.resize(size_t(aboutSourceWidth)*aboutSourceHeight*4);
                    for (unsigned y=0;y<aboutSourceHeight;++y)
                        std::memcpy(aboutLogoPixels.data()+size_t(y)*aboutSourceWidth*4,
                            static_cast<const unsigned char*>(locked.pBits)+size_t(y)*locked.Pitch,aboutSourceWidth*4);
                    source->UnlockRect(0);
                    aboutLogoAspect = float(info.Width)/info.Height;
                }
                source->Release();
            }
        }
        const unsigned targetHeight = ImMax(1u,unsigned(targetWidth/aboutLogoAspect+.5f));
        if (aboutLogoPixels.empty() || (aboutLogo && aboutLogoWidth == targetWidth && aboutLogoHeight == targetHeight)) return;
        IDirect3DTexture9* resized = nullptr;
        if (FAILED(aboutDevice->CreateTexture(targetWidth,targetHeight,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&resized,nullptr))) return;
        D3DLOCKED_RECT locked = {};
        if (FAILED(resized->LockRect(0,&locked,nullptr,0))) { resized->Release(); return; }
        // Integrate the full source footprint of every screen pixel. Weight RGB by
        // alpha while filtering so transparent pixels cannot create dark fringes.
        for (unsigned y=0;y<targetHeight;++y)
            for (unsigned x=0;x<targetWidth;++x)
            {
                const float x0 = float(x)*aboutSourceWidth/targetWidth, x1 = float(x+1)*aboutSourceWidth/targetWidth;
                const float y0 = float(y)*aboutSourceHeight/targetHeight, y1 = float(y+1)*aboutSourceHeight/targetHeight;
                float alpha = 0.f, area = 0.f, colors[3] = {};
                for (unsigned sy=unsigned(y0);sy<ImMin(aboutSourceHeight,unsigned(std::ceil(y1)));++sy)
                    for (unsigned sx=unsigned(x0);sx<ImMin(aboutSourceWidth,unsigned(std::ceil(x1)));++sx)
                    {
                        const float weight = (ImMin(x1,float(sx+1))-ImMax(x0,float(sx)))*(ImMin(y1,float(sy+1))-ImMax(y0,float(sy)));
                        const unsigned char* pixel = aboutLogoPixels.data()+(size_t(sy)*aboutSourceWidth+sx)*4;
                        const float weightedAlpha = weight*pixel[3];
                        area += weight; alpha += weightedAlpha;
                        for (unsigned c=0;c<3;++c) colors[c] += weightedAlpha*pixel[c];
                    }
                unsigned char* pixel = static_cast<unsigned char*>(locked.pBits)+size_t(y)*locked.Pitch+x*4;
                for (unsigned c=0;c<3;++c) pixel[c] = alpha > 0.f ? static_cast<unsigned char>(ImMin(255.f,colors[c]/alpha+.5f)) : 0;
                pixel[3] = area > 0.f ? static_cast<unsigned char>(ImMin(255.f,alpha/area+.5f)) : 0;
            }
        resized->UnlockRect(0);
        if (aboutLogo) aboutLogo->Release();
        aboutLogo = resized; aboutLogoWidth = targetWidth; aboutLogoHeight = targetHeight;
    }

    struct LauncherBuildInfo
    {
        std::string version = "unavailable", date = "unavailable", hash = "unknown", branch = "unknown";
        LauncherBuildInfo()
        {
            HMODULE launcher = GetModuleHandleW(nullptr);
            HRSRC resource = FindResourceW(launcher,MAKEINTRESOURCEW(IDR_SDK_BUILD_INFO),MAKEINTRESOURCEW(10));
            HGLOBAL loaded = resource ? LoadResource(launcher,resource) : nullptr;
            const char* bytes = loaded ? static_cast<const char*>(LockResource(loaded)) : nullptr;
            if (!bytes) return;
            std::istringstream stream(std::string(bytes,SizeofResource(launcher,resource)));
            std::string* fields[] = { &version,&date,&hash,&branch };
            for (std::string* field : fields)
            {
                std::string line;
                if (std::getline(stream,line) && !line.empty())
                {
                    if (line.back() == '\r') line.pop_back();
                    *field = line;
                }
            }
        }
    };

    // The look is shared with the launcher, dialogs and the loading window
    void DrawAbout()
    {
        using SDKBackdrop::Color;
        if (aboutRequested) { ImGui::OpenPopup("About X-Ray SDK"); aboutRequested = false; }
        // The height follows from the contents, the picture has wide transparent margins
        const float panelWidth = 580.f, padding = 28.f, logoWidth = 400.f, logoTop = 34.f;
        const float linkWidth = 172.f, linkHeight = 36.f, linkGap = 10.f, gap = 14.f, footer = 56.f;
        const float cardTop = std::floor(logoTop+logoWidth/aboutLogoAspect*.86f+gap);
        const float cardHeight = linkHeight*3.f+linkGap*2.f;
        static SDKUI::Panel panel;
        if (!panel.Begin("About X-Ray SDK",panelWidth,cardTop+cardHeight+20.f+footer,uiScale)) return;
        static const LauncherBuildInfo info;
        const float s = panel.s;
        const ImVec2 min = panel.min, max = panel.max;
        const ImVec4 ink = panel.ink, accent = panel.accent;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        panel.Background(accent,250.f,54);

        // ---- logo
        PrepareAboutLogo(ImMax(1u,unsigned(logoWidth*s+.5f)));
        const float logoAppear = panel.Appear(.05f);
        if (aboutLogo)
        {
            const ImVec2 p(std::floor(min.x+(panel.size.x-aboutLogoWidth)*.5f),min.y+logoTop*s+std::sin(panel.time*1.3f)*2.f*s+(1.f-logoAppear)*14.f*s);
            draw->AddImage(aboutLogo,p,ImVec2(p.x+aboutLogoWidth,p.y+aboutLogoHeight),ImVec2(0,0),ImVec2(1,1),Color(ImVec4(1,1,1,1),logoAppear));
        }
        else
        {
            const char* name = "X-RAY SDK / FARKASHED EDITION";
            SDKUI::Text(ImVec2((min.x+max.x-SDKUI::TextWidth(name,22.f*s))*.5f,min.y+120.f*s),22.f*s,ink,logoAppear,name);
        }

        // ---- build
        const float cardAppear = panel.Appear(.15f);
        const ImVec2 cardMin(min.x+padding*s-(1.f-cardAppear)*22.f*s,min.y+cardTop*s);
        const ImVec2 cardMax(cardMin.x+(panelWidth-padding*2.f-linkWidth-gap)*s,cardMin.y+cardHeight*s);
        draw->AddRectFilled(cardMin,cardMax,Color(SDKBackdrop::Mix(panel.base,ink,.04f),.72f*cardAppear),12.f*s);
        draw->AddRect(cardMin,cardMax,Color(ink,.10f*cardAppear),12.f*s);
        const char* labels[] = { "Version","Date","Hash","Branch" };
        const std::string* values[] = { &info.version,&info.date,&info.hash,&info.branch };
        const float rowHeight = (cardHeight-20.f)*s/4.f;
        const ImVec4 clip(cardMin.x,cardMin.y,cardMax.x-14.f*s,cardMax.y);
        for (int i=0;i<4;++i)
        {
            const float y = cardMin.y+10.f*s+rowHeight*i;
            SDKUI::Text(ImVec2(cardMin.x+16.f*s,y+(rowHeight-14.f*s)*.5f),14.f*s,ink,.5f*cardAppear,labels[i]);
            SDKUI::Text(ImVec2(cardMin.x+92.f*s,y+(rowHeight-15.f*s)*.5f),15.f*s,i ? ink : accent,cardAppear,values[i]->c_str(),&clip);
        }

        // ---- links
        const ImVec2 linkSize(linkWidth*s,linkHeight*s);
        const float linkX = max.x-(padding+linkWidth)*s, linkY = min.y+cardTop*s, linkStep = (linkHeight+linkGap)*s;
        if (panel.Button("Support","Support",ImVec2(linkX,linkY),linkSize,false,panel.Appear(.2f)))
            ShellExecuteW(nullptr,L"open",L"https://t.me/+nIwAehu-AX8xMjRi",nullptr,nullptr,SW_SHOWNORMAL);
        if (panel.Button("GitHub","GitHub",ImVec2(linkX,linkY+linkStep),linkSize,false,panel.Appear(.27f)))
            ShellExecuteW(nullptr,L"open",L"https://github.com/predvestnikapocalipsisa-hue/xray-sdk-0.4-Farkashed-Edition",nullptr,nullptr,SW_SHOWNORMAL);
        if (panel.Button("Check Updates","Refresh",ImVec2(linkX,linkY+linkStep*2.f),linkSize,false,panel.Appear(.34f)) && !SDKUpdates::Open(FarkashedLauncher::ModuleDirectory()))
            SDKDialogs::Notify("Cannot open SDK updater.", "SDK updates", MB_OK | MB_ICONERROR);

        // ---- footer
        const float footerY = panel.Footer(footer);
        SDKUI::Text(ImVec2(min.x+padding*s,footerY+(footer-14.f)*s*.5f),14.f*s,ink,.55f*panel.Appear(.3f),"Credits: TSMP, Red Panda, Lunar, Zarya");
        const ImVec2 closeSize(110.f*s,34.f*s);
        bool close = panel.Button("Close",nullptr,ImVec2(max.x-padding*s-closeSize.x,footerY+(footer*s-closeSize.y)*.5f),closeSize,true);
        close |= panel.Caption("About",true);
        if (close || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        panel.End(accent);
    }

    void ApplyUIScale()
    {
        if (uiScale == requestedUIScale) return;
        const float ratio = requestedUIScale/uiScale;
        ImGuiStyle& style = ImGui::GetStyle();
        // Float scaling avoids ScaleAllSizes' repeated floor rounding on slider drags.
        ImVec2* vectors[] = { &style.WindowPadding, &style.WindowMinSize, &style.FramePadding,
            &style.ItemSpacing, &style.ItemInnerSpacing, &style.CellPadding,
            &style.TouchExtraPadding, &style.DisplayWindowPadding, &style.DisplaySafeAreaPadding };
        for (ImVec2* value : vectors) { value->x *= ratio; value->y *= ratio; }
        float* sizes[] = { &style.WindowRounding, &style.ChildRounding, &style.PopupRounding,
            &style.FrameRounding, &style.IndentSpacing, &style.ColumnsMinSpacing,
            &style.ScrollbarSize, &style.ScrollbarRounding, &style.GrabMinSize, &style.GrabRounding,
            &style.LogSliderDeadzone, &style.TabRounding, &style.MouseCursorScale,
            &style.WindowBorderSize, &style.ChildBorderSize, &style.PopupBorderSize,
            &style.FrameBorderSize, &style.TabBorderSize };
        for (float* value : sizes) *value *= ratio;
        if (style.TabMinWidthForCloseButton != FLT_MAX) style.TabMinWidthForCloseButton *= ratio;
        uiScale = requestedUIScale;
        ImGui::GetIO().FontGlobalScale = uiScale;
    }

    struct WindowVisual
    {
        struct Layer { ImDrawList* draw; int order; };
        ImGuiID id;
        int lastFrame = -1;
        float phase = 0.f;
        ImVec2 pos, size;
        ImGuiWindowFlags flags = 0;
        std::vector<Layer> layers;
        std::vector<IDirect3DBaseTexture9*> textures;
        explicit WindowVisual(ImGuiID value) : id(value) {}
        void ClearLayers()
        {
            for (const Layer& layer : layers) IM_DELETE(layer.draw);
            layers.clear();
            for (auto* texture : textures) texture->Release();
            textures.clear();
        }
        ~WindowVisual() { ClearLayers(); }
        void Capture(ImDrawList* source, int order)
        {
            ImDrawList* copy = source->CloneOutput();
            for (ImDrawCmd& command : copy->CmdBuffer)
            {
                // Never replay callbacks belonging to controls that have already closed.
                if (command.UserCallback && command.UserCallback != ImDrawCallback_ResetRenderState)
                {
                    command.UserCallback = nullptr;
                    command.UserCallbackData = nullptr;
                    command.ElemCount = 0;
                }
                auto* texture = command.GetTexID();
                // The liquid glass id is a marker, not a texture: the renderer puts the backdrop in its place
                if (ModernUI::IsGlassTexture(texture)) continue;
                if (texture && std::find(textures.begin(),textures.end(),texture) == textures.end())
                {
                    texture->AddRef();
                    textures.push_back(texture);
                }
            }
            layers.push_back({copy,order});
        }
    };
    std::vector<std::unique_ptr<WindowVisual>> windowVisuals;

    ImGuiWindow* AnimatedRoot(ImGuiWindow* window)
    {
        while (window->ParentWindow && (window->Flags & ImGuiWindowFlags_ChildWindow) &&
            !(window->Flags & ImGuiWindowFlags_Popup)) window = window->ParentWindow;
        if (window->DockIsActive) return nullptr;
        if ((window->Flags & ImGuiWindowFlags_NoTitleBar) &&
            !(window->Flags & (ImGuiWindowFlags_Popup | ImGuiWindowFlags_Tooltip))) return nullptr;
        return window;
    }

    // Windows grow from the place they are opened at, menus and tooltips slide
    void TransformVisual(ImDrawList* draw, const WindowVisual& visual, float phase, bool closing)
    {
        const float eased = ModernUI::EaseOut(phase);
        const float alphaScale = closing ? phase*phase*(3.f-2.f*phase) : ImMin(1.f,phase*1.6f);
        float scale = 1.f;
        ImVec2 pivot(visual.pos.x+visual.size.x*.5f,visual.pos.y+visual.size.y*.5f), offset(0,0);
        if (visual.flags & ImGuiWindowFlags_Tooltip) offset.y = (1.f-eased)*5.f*uiScale;
        else if (visual.flags & ImGuiWindowFlags_ChildMenu)
        {
            if (visual.flags & ImGuiWindowFlags_ChildWindow) offset.x = -(1.f-eased)*8.f*uiScale;
            else offset.y = -(1.f-eased)*8.f*uiScale;
        }
        else if (visual.flags & ImGuiWindowFlags_Modal) scale = (closing ? .97f : .94f)+(closing ? .03f : .06f)*(closing ? eased : ModernUI::EaseBack(phase));
        else if (visual.flags & ImGuiWindowFlags_Popup)
        {
            pivot = visual.pos;
            scale = .96f+.04f*eased;
            offset.y = -(1.f-eased)*4.f*uiScale;
        }
        else scale = .97f+.03f*eased;
        for (ImDrawVert& vertex : draw->VtxBuffer)
        {
            const ImU32 alpha = (vertex.col & IM_COL32_A_MASK) >> IM_COL32_A_SHIFT;
            vertex.col = (vertex.col & ~IM_COL32_A_MASK) | (ImU32(alpha*alphaScale) << IM_COL32_A_SHIFT);
            vertex.pos.x = pivot.x+(vertex.pos.x-pivot.x)*scale+offset.x;
            vertex.pos.y = pivot.y+(vertex.pos.y-pivot.y)*scale+offset.y;
        }
        for (ImDrawCmd& command : draw->CmdBuffer)
        {
            ImVec4& clip = command.ClipRect;
            clip = ImVec4(pivot.x+(clip.x-pivot.x)*scale+offset.x,pivot.y+(clip.y-pivot.y)*scale+offset.y,
                pivot.x+(clip.z-pivot.x)*scale+offset.x,pivot.y+(clip.w-pivot.y)*scale+offset.y);
        }
    }

    // Contents of a docked panel appear when its tab is selected
    struct DockVisual { ImGuiID id; int lastFrame; float phase; };
    std::vector<DockVisual> dockVisuals;

    ImGuiWindow* DockedRoot(ImGuiWindow* window)
    {
        while (window && !window->DockIsActive && window->ParentWindow &&
            (window->Flags & ImGuiWindowFlags_ChildWindow) && !(window->Flags & ImGuiWindowFlags_Popup)) window = window->ParentWindow;
        return window && window->DockIsActive && window->DockTabIsVisible ? window : nullptr;
    }

    void RenderAnimatedWindows()
    {
        ImDrawData* original = ImGui::GetDrawData();
        if (!original || !original->Valid) return;
        ImGuiContext& context = *ImGui::GetCurrentContext();
        const float motion = ImGui::GetStyle().MotionSpeed;
        const float dt = motion <= 0.f ? 1.f : ImMin(.05f,ImMax(0.f,ImGui::GetIO().DeltaTime))*motion;
        struct RenderLayer { ImDrawList* draw; int order; bool closing; };
        std::vector<RenderLayer> layers;
        std::vector<ImDrawList*> temporary;
        for (int i=0;i<original->CmdListsCount;++i)
        {
            ImDrawList* draw = original->CmdLists[i];
            ImGuiWindow* root = nullptr;
            ImGuiWindow* docked = nullptr;
            for (ImGuiWindow* window : context.Windows)
                if (window->Active && !window->Hidden && window->DrawList == draw)
                { root = AnimatedRoot(window); docked = DockedRoot(window); break; }
            if (root)
            {
                WindowVisual* visual = nullptr;
                for (const auto& candidate : windowVisuals)
                    if (candidate->id == root->ID) { visual = candidate.get(); break; }
                if (!visual)
                {
                    windowVisuals.emplace_back(new WindowVisual(root->ID));
                    visual = windowVisuals.back().get();
                }
                if (visual->lastFrame != context.FrameCount)
                {
                    visual->ClearLayers();
                    visual->lastFrame = context.FrameCount;
                    visual->phase = ImMin(1.f,visual->phase+dt/.2f);
                    visual->pos = root->Pos;
                    visual->size = root->Size;
                    visual->flags = root->Flags;
                }
                // Capture before tinting: closing must fade from the current opacity,
                // and children/lists must share exactly the parent's timeline.
                visual->Capture(draw,i);
                if (visual->phase < 1.f) TransformVisual(draw,*visual,visual->phase,false);
            }
            layers.push_back({draw,i,false});
            if (!docked) continue;
            DockVisual* dock = nullptr;
            for (DockVisual& candidate : dockVisuals)
                if (candidate.id == docked->ID) { dock = &candidate; break; }
            if (!dock) { dockVisuals.push_back({docked->ID,-1,0.f}); dock = &dockVisuals.back(); }
            if (dock->lastFrame != context.FrameCount)
            {
                if (dock->lastFrame != context.FrameCount-1) dock->phase = 0.f;
                dock->lastFrame = context.FrameCount;
                dock->phase = ImMin(1.f,dock->phase+dt/.22f);
            }
            if (dock->phase < 1.f)
            {
                // A veil over every layer of the panel instead of its transparency: there is nothing behind it
                ImDrawList* veil = IM_NEW(ImDrawList)(ImGui::GetDrawListSharedData());
                veil->_ResetForNewFrame();
                veil->PushTextureID(ImGui::GetIO().Fonts->TexID);
                const ImVec2 min = docked->InnerRect.Min, max = docked->InnerRect.Max;
                const bool ownLayer = docked->DrawList == draw;
                ImGuiWindow* child = nullptr;
                if (!ownLayer)
                    for (ImGuiWindow* window : context.Windows) if (window->DrawList == draw) { child = window; break; }
                const ImVec2 a = child ? ImVec2(ImMax(child->Pos.x,min.x),ImMax(child->Pos.y,min.y)) : min,
                    b = child ? ImVec2(ImMin(child->Pos.x+child->Size.x,max.x),ImMin(child->Pos.y+child->Size.y,max.y)) : max;
                if (b.x > a.x && b.y > a.y)
                {
                    veil->PushClipRect(a,b);
                    ImVec4 color = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
                    color.w = 1.f-ModernUI::EaseOut(dock->phase);
                    veil->AddRectFilled(a,b,ImGui::ColorConvertFloat4ToU32(color));
                    veil->PopClipRect();
                }
                veil->PopTextureID();
                temporary.push_back(veil);
                layers.push_back({veil,i,false});
            }
        }
        for (auto it=windowVisuals.begin();it!=windowVisuals.end();)
        {
            WindowVisual& visual = **it;
            if (visual.lastFrame == context.FrameCount) { ++it; continue; }
            visual.phase = ImMax(0.f,visual.phase-dt/.14f);
            if (visual.phase <= 0.f) { it = windowVisuals.erase(it); continue; }
            for (const WindowVisual::Layer& layer : visual.layers)
            {
                ImDrawList* copy = layer.draw->CloneOutput();
                TransformVisual(copy,visual,visual.phase,true);
                temporary.push_back(copy);
                layers.push_back({copy,layer.order,true});
            }
            ++it;
        }
        // Keep retiring visuals at their previous depth, below newly opened popups.
        std::stable_sort(layers.begin(),layers.end(),[](const RenderLayer& a,const RenderLayer& b)
        { return a.order != b.order ? a.order < b.order : a.closing && !b.closing; });
        std::vector<ImDrawList*> lists;
        ImDrawData composed = *original;
        composed.TotalVtxCount = composed.TotalIdxCount = 0;
        for (const RenderLayer& layer : layers)
        {
            lists.push_back(layer.draw);
            composed.TotalVtxCount += layer.draw->VtxBuffer.Size;
            composed.TotalIdxCount += layer.draw->IdxBuffer.Size;
        }
        composed.CmdLists = lists.data();
        composed.CmdListsCount = int(lists.size());
        ImGui_ImplDX9_RenderDrawData(&composed);
        for (ImDrawList* draw : temporary) IM_DELETE(draw);
    }

    struct SmoothIconDraw
    {
        ImDrawList* draw;
        ImDrawListFlags saved;
        explicit SmoothIconDraw(ImDrawList* value) : draw(value), saved(value->Flags)
        { draw->Flags |= ImDrawListFlags_AntiAliasedLines | ImDrawListFlags_AntiAliasedFill; }
        ~SmoothIconDraw() { draw->Flags = saved; }
    };

    void DrawSmoothIconRect(ImDrawList* draw, const ImVec2& min, const ImVec2& max, ImU32 color)
    {
        // AddRectFilled's square fast path has no AA fringe; use a clockwise convex path.
        draw->PathRect(min,max,0.f);
        draw->PathFillConvex(color);
    }

    // Returns the left edge of the panel
    float DrawMediaPlayer(const ImVec2& origin, float width, float captionEnd)
    {
        mediaControlsRect = {};
        const float left = captionEnd + 24.f*uiScale;
        const float right = origin.x + width - 112.f*uiScale;
        const float available = ImMin(right-left,340.f*uiScale);
        if (!mediaPlayerVisible || available < 220.f*uiScale) return right;
        const SDKMedia::State state = SDKMedia::Snapshot();
        const std::string label = state.selected ?
            (state.title.empty() ? "Unknown track" : state.title) + (state.artist.empty() ? "" : " - " + state.artist) : "Music | Choose player...";
        const float buttonWidth = 28.f*uiScale;
        // Fit the actual rendered text, keeping transport controls inside the free title area.
        const float desiredWidth = ImGui::CalcTextSize(label.c_str()).x + 18.f*uiScale + 4.f*buttonWidth;
        const float panelWidth = ImClamp(desiredWidth,220.f*uiScale,available);
        const float x = floorf(right-panelWidth);
        const float y = origin.y+floorf((XrUIManager::GetTitleBarHeight()-28.f*uiScale)*.5f);
        POINT first = { LONG(x), LONG(y) }, last = { LONG(x+panelWidth), LONG(y+28.f*uiScale) };
        if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
        { ScreenToClient(editorWindow, &first); ScreenToClient(editorWindow, &last); }
        mediaControlsRect = {first.x, first.y, last.x, last.y};
        ImGui::PushID("Title media player");
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const SmoothIconDraw smooth(draw);
        draw->AddRectFilled(ImVec2(x,y),ImVec2(x+panelWidth,y+28.f*uiScale),
            ImGui::GetColorU32(ImGuiCol_FrameBg),6.f*uiScale);
        const float labelWidth = panelWidth-4.f*buttonWidth;
        ImGui::SetCursorScreenPos(ImVec2(x,y));
        if (ImGui::InvisibleButton("Choose music source",ImVec2(labelWidth,28.f*uiScale)))
            ImGui::OpenPopup("Music sources");
        draw->PushClipRect(ImVec2(x+9.f*uiScale,y),ImVec2(x+labelWidth-8.f*uiScale,y+28.f*uiScale),true);
        draw->AddText(ImVec2(x+9.f*uiScale,y+(28.f*uiScale-ImGui::GetFontSize())*.5f),
            ImGui::GetColorU32(state.playing ? ImGuiCol_CheckMark : ImGuiCol_Text),label.c_str());
        draw->PopClipRect();
        if (ImGui::IsItemHovered())
        {
            ImGui::BeginTooltip();
            ImGui::TextUnformatted(label.c_str());
            if (!state.source.empty()) ImGui::TextDisabled("%s",state.source.c_str());
            if (!state.message.empty()) ImGui::TextWrapped("%s",state.message.c_str());
            ImGui::TextDisabled("Click to choose a player");
            ImGui::EndTooltip();
        }
        const bool enabled[] = {state.previous,state.toggle,state.stop,state.next};
        const SDKMedia::Action actions[] = {SDKMedia::Action::Previous,SDKMedia::Action::Toggle,SDKMedia::Action::Stop,SDKMedia::Action::Next};
        const char* tips[] = {"Previous track",state.playing ? "Pause" : "Play","Stop","Next track"};
        for (int i=0;i<4;++i)
        {
            ImGui::PushID(i);
            ImGui::SetCursorScreenPos(ImVec2(x+labelWidth+i*buttonWidth,y));
            ImGui::BeginDisabled(!enabled[i]);
            const bool clicked = ImGui::InvisibleButton("Media control",ImVec2(buttonWidth,28.f*uiScale));
            const ImVec2 p = ImGui::GetItemRectMin(), end = ImGui::GetItemRectMax();
            if (ImGui::IsItemHovered()) draw->AddRectFilled(p,end,ImGui::GetColorU32(ImGuiCol_ButtonHovered),4.f*uiScale);
            const ImU32 ink = ImGui::GetColorU32(enabled[i] ? ImGuiCol_Text : ImGuiCol_TextDisabled);
            const ImVec2 c(p.x+14.f*uiScale,p.y+14.f*uiScale);
            const float r = 4.f*uiScale;
            if (i == 2) DrawSmoothIconRect(draw,ImVec2(c.x-r,c.y-r),ImVec2(c.x+r,c.y+r),ink);
            else if (i == 1 && state.playing)
            {
                DrawSmoothIconRect(draw,ImVec2(c.x-r,c.y-5.f*uiScale),ImVec2(c.x-uiScale,c.y+5.f*uiScale),ink);
                DrawSmoothIconRect(draw,ImVec2(c.x+uiScale,c.y-5.f*uiScale),ImVec2(c.x+r,c.y+5.f*uiScale),ink);
            }
            else
            {
                const float direction = i == 0 ? -1.f : 1.f;
                // Both directions need clockwise vertices for outward edge smoothing.
                draw->AddTriangleFilled(ImVec2(c.x-direction*r,c.y-5.f*uiScale),
                    i == 0 ? ImVec2(c.x-direction*r,c.y+5.f*uiScale) : ImVec2(c.x+direction*r,c.y),
                    i == 0 ? ImVec2(c.x+direction*r,c.y) : ImVec2(c.x-direction*r,c.y+5.f*uiScale),ink);
                if (i != 1) draw->AddLine(ImVec2(c.x+direction*6.f*uiScale,c.y-5.f*uiScale),
                    ImVec2(c.x+direction*6.f*uiScale,c.y+5.f*uiScale),ink,1.5f*uiScale);
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s%s",tips[i],enabled[i] ? "" : " (unavailable in this player)");
            if (clicked) SDKMedia::Send(state.selected,actions[i]);
            ImGui::PopID();
        }
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(12.f*uiScale,8.f*uiScale));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(8.f*uiScale,4.f*uiScale));
        if (ImGui::BeginPopup("Music sources"))
        {
            if (ImGui::Selectable("Auto (Windows current player)")) SDKMedia::Select(0);
            for (const auto& source : state.sources)
            {
                ImGui::PushID(static_cast<int>(source.id));
                if (ImGui::Selectable(source.name.c_str(),source.id == state.selected)) SDKMedia::Select(source.id);
                ImGui::PopID();
            }
            ImGui::Separator();
            if (!state.message.empty()) ImGui::TextWrapped("%s",state.message.c_str());
            ImGui::TextDisabled("Start playback in an app or browser first.");
            ImGui::TextDisabled("Web players must expose a Windows media session.");
            if (ImGui::MenuItem("Open Spotify")) ShellExecuteW(nullptr,L"open",L"https://open.spotify.com",nullptr,nullptr,SW_SHOWNORMAL);
            if (ImGui::MenuItem("Open SoundCloud")) ShellExecuteW(nullptr,L"open",L"https://soundcloud.com",nullptr,nullptr,SW_SHOWNORMAL);
            if (ImGui::MenuItem("Open YouTube Music")) ShellExecuteW(nullptr,L"open",L"https://music.youtube.com",nullptr,nullptr,SW_SHOWNORMAL);
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar(2);
        ImGui::PopID();
        return x;
    }

    // Radiation sign, the badge of the SDK
    void DrawBadge(ImDrawList* draw, ImVec2 center, float radius, float angle, ImU32 color)
    {
        for (int i=0;i<3;++i)
        {
            const float from = angle+i*2.0943951f-.5235988f, to = from+1.0471976f;
            draw->PathArcTo(center,radius,from,to,8);
            draw->PathArcTo(center,radius*.34f,to,from,6);
            draw->PathFillConvex(color);
        }
        draw->AddCircleFilled(center,radius*.2f,color,12);
    }

    void DrawWindowTitleBar(const xr_string& document, bool modified)
    {
        ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.f*uiScale,0.f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.f,0.f));
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoBringToFrontOnFocus;
        if (ImGui::BeginViewportSideBar("SDK window title", viewport, ImGuiDir_Up, XrUIManager::GetTitleBarHeight(), flags))
        {
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const ImVec2 origin = ImGui::GetWindowPos();
            const float width = ImGui::GetWindowWidth();
            const float height = XrUIManager::GetTitleBarHeight();
            const float textY = floorf(origin.y + (height - ImGui::GetFontSize()) * .5f);
            const float controlsX = origin.x + width - 100.f*uiScale;
            DrawBadge(draw,ImVec2(origin.x+22.f*uiScale,origin.y+height*.5f),9.f*uiScale,-1.5707963f,ImGui::GetColorU32(ImGuiCol_CheckMark));
            // Menus are in the same row: see ImGui::BeginMainMenuBar
            ImGuiIO& io = ImGui::GetIO();
            io.MainMenuHeight = height;
            io.MainMenuPos = ImVec2(origin.x+38.f*uiScale,floorf(origin.y+(height-ImGui::GetFrameHeight())*.5f));
            const ImGuiWindow* menuWindow = ImGui::FindWindowByName("##MainMenuBar");
            const bool menu = menuWindow && menuWindow->WasActive;
            float menuEnd = io.MainMenuPos.x+(menu ? io.MainMenuWidth : 0.f);
            // The tabs of the workspaces follow the menus; they take clicks like the menus
            if (XrUIManager::TitleWidgets)
            {
                const float widgets = XrUIManager::TitleWidgets(menuEnd+14.f*uiScale,origin.y,height);
                if (widgets > 0.f)
                    menuEnd += 14.f*uiScale+widgets;
            }
            POINT menuMin = { LONG(io.MainMenuPos.x),LONG(origin.y) }, menuMax = { LONG(menuEnd),LONG(origin.y+height) };
            if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
            { ScreenToClient(editorWindow,&menuMin); ScreenToClient(editorWindow,&menuMax); }
            titleMenuRect = {menuMin.x,menuMin.y,menuMax.x,menuMax.y};
            const float mediaX = DrawMediaPlayer(origin,width,menuEnd);

            // Document in the middle of the window, or in the middle of the free space
            char caption[256] = {};
            GetWindowTextA(editorWindow, caption, sizeof(caption));
            const xr_string editorName = XrUIManager::ConvertCP1251ToUTF8(caption);
            const xr_string documentName = document.empty() ? editorName : XrUIManager::ConvertCP1251ToUTF8(document.c_str());
            const xr_string suffix = document.empty() ? xr_string() : xr_string("  -  ")+editorName;
            const float nameWidth = ImGui::CalcTextSize(documentName.c_str()).x, suffixWidth = ImGui::CalcTextSize(suffix.c_str()).x;
            static float dot = 0.f;
            dot = ModernUI::Step(dot,modified ? 1.f : 0.f,10.f);
            const float dotSpace = 14.f*uiScale*dot;
            const float freeMin = menuEnd+16.f*uiScale, freeMax = mediaX-16.f*uiScale, total = nameWidth+suffixWidth+dotSpace;
            if (freeMax-freeMin > nameWidth*.6f)
            {
                float x = origin.x+(width-total)*.5f;
                if (x < freeMin || x+total > freeMax) x = ImMax(freeMin,(freeMin+freeMax-total)*.5f);
                draw->PushClipRect(ImVec2(freeMin,origin.y),ImVec2(freeMax,origin.y+height),true);
                if (dot > 0.f)
                    draw->AddCircleFilled(ImVec2(x+4.f*uiScale,origin.y+height*.5f),3.5f*uiScale*dot,ImGui::GetColorU32(ImGuiCol_CheckMark,dot),14);
                x += dotSpace;
                draw->AddText(ImVec2(floorf(x),textY),ImGui::GetColorU32(ImGuiCol_Text),documentName.c_str());
                draw->AddText(ImVec2(floorf(x+nameWidth),textY),ImGui::GetColorU32(ImGuiCol_TextDisabled),suffix.c_str());
                draw->PopClipRect();
            }
            const SmoothIconDraw smooth(draw);
            for (int i = 0; i < 3; ++i)
            {
                ImGui::PushID(i);
                ImGui::SetCursorScreenPos(ImVec2(controlsX + i*32.f*uiScale,origin.y+floorf((height-28.f*uiScale)*.5f)));
                const bool clicked = ImGui::InvisibleButton("Window control", ImVec2(28.f*uiScale,28.f*uiScale));
                const bool hover = ImGui::IsItemHovered() && ImGui::IsMouseHoveringRect(ImGui::GetItemRectMin(),ImGui::GetItemRectMax()) && !ImGui::GetIO().AppFocusLost;
                const bool active = ImGui::IsItemActive();
                const ImVec2 p = ImGui::GetItemRectMin();
                const ImVec2 end = ImGui::GetItemRectMax();
                const float fade = ModernUI::Animate(ImGui::GetStateStorage(),ImGui::GetID("control hover"),hover ? 1.f : 0.f);
                ImVec4 surface = i == 2 ? ImVec4(.86f,.20f,.22f,1.f) : ImGui::GetStyle().Colors[active ? ImGuiCol_ButtonActive : ImGuiCol_ButtonHovered];
                if (i == 2 && active) surface = ImVec4(.70f,.14f,.16f,1.f);
                if (fade > 0.f) draw->AddRectFilled(p,end,ImGui::GetColorU32(ModernUI::Alpha(surface,fade)),6.f*uiScale);
                const ImU32 ink = ImGui::GetColorU32(ModernUI::Mix(ModernUI::Mix(ImGui::GetStyle().Colors[ImGuiCol_TextDisabled],ImGui::GetStyle().Colors[ImGuiCol_Text],.6f),
                    i == 2 ? ImVec4(1,1,1,1) : ImGui::GetStyle().Colors[ImGuiCol_Text],fade));
                const ImVec2 c(p.x+14.f*uiScale,p.y+14.f*uiScale);
                const auto iconPoint = [&](float x, float y) { return ImVec2(c.x+x*uiScale,c.y+y*uiScale); };
                const float stroke = 1.5f*uiScale;
                if (i == 0) draw->AddLine(iconPoint(-5,3),iconPoint(5,3),ink,stroke);
                else if (i == 1)
                {
                    if (IsZoomed(editorWindow))
                    {
                        draw->AddRect(iconPoint(-3,-5),iconPoint(5,3),ink,0.f,0,stroke);
                        DrawSmoothIconRect(draw,iconPoint(-5,-3),iconPoint(3,5),ImGui::GetColorU32(ModernUI::Mix(ImGui::GetStyle().Colors[ImGuiCol_WindowBg],surface,fade)));
                        draw->AddRect(iconPoint(-5,-3),iconPoint(3,5),ink,0.f,0,stroke);
                    }
                    else draw->AddRect(iconPoint(-5,-5),iconPoint(5,5),ink,0.f,0,stroke);
                }
                else
                {
                    draw->AddLine(iconPoint(-4,-4),iconPoint(4,4),ink,stroke);
                    draw->AddLine(iconPoint(4,-4),iconPoint(-4,4),ink,stroke);
                }
                if (hover) ImGui::SetTooltip("%s", i == 0 ? "Minimize" : i == 1 ?
                    (IsZoomed(editorWindow) ? "Restore" : "Maximize") : "Close");
                if (clicked)
                {
                    // Post through the existing window procedure, including the unsaved-scene guard.
                    if (i == 2) PostMessageW(editorWindow, WM_CLOSE, 0, 0);
                    else PostMessageW(editorWindow, WM_SYSCOMMAND,
                        i == 0 ? SC_MINIMIZE : (IsZoomed(editorWindow) ? SC_RESTORE : SC_MAXIMIZE), 0);
                }
                ImGui::PopID();
            }
            // Accent light along the lower edge
            const float lineY = origin.y+height-1.f, middle = origin.x+width*.5f;
            draw->AddRectFilled(ImVec2(origin.x,lineY),ImVec2(origin.x+width,lineY+1.f),ImGui::GetColorU32(ImGuiCol_Border,.6f));
            const ImU32 bright = ImGui::GetColorU32(ImGuiCol_CheckMark,.55f), none = ImGui::GetColorU32(ImGuiCol_CheckMark,0.f);
            draw->AddRectFilledMultiColor(ImVec2(origin.x+width*.2f,lineY),ImVec2(middle,lineY+1.f),none,bright,bright,none);
            draw->AddRectFilledMultiColor(ImVec2(middle,lineY),ImVec2(origin.x+width*.8f,lineY+1.f),bright,none,none,bright);
        }
        ImGui::End();
        ImGui::PopStyleVar(3);
    }

    // ---- notifications
    struct SToast
    {
        EUIToast kind;
        std::string title, text, key;
        std::function<void()> action;
        float age = 0.f, shown = 0.f, y = -1.f, pulse = 1.f;
        bool closing = false;
        int id = 0;
    };
    std::vector<SToast> toasts;
    int nextToast = 1;
    const float toastLife = 4.5f;

    void DrawToasts()
    {
        if (toasts.empty()) return;
        const float dpi = uiScale, dt = ImMin(ImGui::GetIO().DeltaTime,.1f), width = 320.f*dpi;
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const ImGuiStyle& style = ImGui::GetStyle();
        float bottom = viewport->Pos.y+viewport->Size.y-XrUIManager::GetStatusBarHeight()-14.f*dpi;
        std::function<void()> action;
        for (size_t n = toasts.size(); n-- > 0;)
        {
            SToast& toast = toasts[n];
            const float textWidth = width-62.f*dpi;
            const float textHeight = toast.text.empty() ? 0.f : ImGui::CalcTextSize(toast.text.c_str(),nullptr,false,textWidth).y+3.f*dpi;
            const float height = ImGui::GetFontSize()+textHeight+24.f*dpi;
            toast.shown = ModernUI::Step(toast.shown,toast.closing ? 0.f : 1.f,toast.closing ? 16.f : 11.f);
            toast.pulse = ModernUI::Step(toast.pulse,0.f,4.f);
            const float target = bottom-height;
            toast.y = toast.y < 0.f ? target : ModernUI::Step(toast.y,target,14.f);
            bottom -= (height+9.f*dpi)*toast.shown;
            const float x = viewport->Pos.x+viewport->Size.x-(width+14.f*dpi)*toast.shown;
            char name[32];
            sprintf_s(name,"##toast%d",toast.id);
            ImGui::SetNextWindowPos(ImVec2(floorf(x),floorf(toast.y)));
            ImGui::SetNextWindowSize(ImVec2(width,height));
            ImGui::SetNextWindowViewport(viewport->ID);
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha,style.Alpha*ImMin(1.f,toast.shown*1.2f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0.f);
            ImGui::Begin(name,nullptr,ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoBackground);
            ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
            const ImVec2 min = ImGui::GetWindowPos(), max(min.x+width,min.y+height);
            ImDrawList* draw = ImGui::GetWindowDrawList();
            draw->PushClipRectFullScreen();
            ImVec4 tint = style.Colors[ImGuiCol_CheckMark];
            const char* icon = "Info";
            if (toast.kind == EUIToast::Success) { tint = ImVec4(.30f,.80f,.46f,1.f); icon = "Success"; }
            if (toast.kind == EUIToast::Warning) { tint = ImVec4(.97f,.72f,.24f,1.f); icon = "Warning"; }
            if (toast.kind == EUIToast::Error) { tint = ImVec4(.95f,.32f,.32f,1.f); icon = "Error"; }
            const float rounding = ImMin(style.WindowRounding,10.f*dpi);
            ModernUI::Shadow(draw,min,max,rounding,16.f*dpi);
            ImVec4 bg = style.Colors[ImGuiCol_PopupBg];
            bg.w = 1.f;
            draw->AddRectFilled(min,max,ImGui::GetColorU32(ModernUI::Mix(bg,tint,.05f+.16f*toast.pulse)),rounding);
            draw->AddRect(ImVec2(min.x+.5f,min.y+.5f),ImVec2(max.x-.5f,max.y-.5f),ImGui::GetColorU32(ModernUI::Alpha(tint,.35f+.4f*toast.pulse)),rounding);
            const float iconSize = 20.f*dpi;
            ModernUI::DrawPath(ModernUI::IconPath(icon),ImVec2(min.x+14.f*dpi,min.y+(height-iconSize)*.5f),iconSize,ImGui::GetColorU32(tint),draw);
            draw->AddText(ImVec2(min.x+46.f*dpi,min.y+12.f*dpi),ImGui::GetColorU32(ImGuiCol_Text),toast.title.c_str());
            if (!toast.text.empty())
                draw->AddText(ImGui::GetFont(),ImGui::GetFontSize(),ImVec2(min.x+46.f*dpi,min.y+15.f*dpi+ImGui::GetFontSize()),
                    ImGui::GetColorU32(ImGuiCol_TextDisabled),toast.text.c_str(),nullptr,textWidth);
            const float left = ImMax(0.f,1.f-toast.age/toastLife);
            draw->AddRectFilled(ImVec2(min.x+rounding,max.y-2.f*dpi),ImVec2(min.x+rounding+(width-rounding*2.f)*left,max.y),ImGui::GetColorU32(ModernUI::Alpha(tint,.8f)),1.f*dpi);
            draw->PopClipRect();
            ImGui::SetCursorPos(ImVec2(0,0));
            if (ImGui::InvisibleButton("close",ImVec2(width,height)))
            {
                action = toast.action;
                toast.closing = true;
            }
            // Time stops while the card is being read
            if (!ImGui::IsItemHovered()) toast.age += dt;
            ImGui::End();
            ImGui::PopStyleVar(2);
            if (toast.age >= toastLife) toast.closing = true;
        }
        toasts.erase(std::remove_if(toasts.begin(),toasts.end(),[](const SToast& toast) { return toast.closing && toast.shown <= .01f; }),toasts.end());
        if (action) action();
    }

    void UpdateBackdrop()
    {
        if (!effectsDirty || !editorWindow) return;
        effectsDirty = false;
        // Explicitly retire backdrop/glow even when legacy settings requested them.
        const int backdropType = 1;
        DwmSetWindowAttribute(editorWindow,38,&backdropType,sizeof(backdropType));
        struct AccentPolicy { int state; int flags; DWORD color; int animation; };
        struct CompositionData { int attribute; void* data; SIZE_T size; };
        using SetComposition = BOOL(WINAPI*)(HWND,CompositionData*);
        const auto setComposition = reinterpret_cast<SetComposition>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetWindowCompositionAttribute"));
        if (setComposition)
        {
            AccentPolicy policy = {};
            CompositionData data = {19,&policy,sizeof(policy)};
            setComposition(editorWindow,&data);
        }
        const MARGINS margins = {};
        DwmExtendFrameIntoClientArea(editorWindow,&margins);
        const COLORREF border = 0xFFFFFFFE; // DWMWA_COLOR_NONE
        DwmSetWindowAttribute(editorWindow,34,&border,sizeof(border));
    }

    void UpdateCaptionTheme()
    {
        // Resolve DWM dynamically; older Windows versions simply keep their native caption.
        typedef HRESULT (WINAPI *SetAttribute)(HWND, DWORD, LPCVOID, DWORD);
        static HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
        static SetAttribute setAttribute = dwm ? reinterpret_cast<SetAttribute>(
            GetProcAddress(dwm, "DwmSetWindowAttribute")) : nullptr;
        if (!setAttribute || !editorWindow) return;
        const ImGuiStyle& style = ImGui::GetStyle();
        const ImVec4 bg = style.Colors[ImGuiCol_WindowBg];
        const ImVec4 text = style.Colors[ImGuiCol_Text];
        const COLORREF caption = RGB(int(bg.x*255.f), int(bg.y*255.f), int(bg.z*255.f));
        const COLORREF foreground = RGB(int(text.x*255.f), int(text.y*255.f), int(text.z*255.f));
        static HWND appliedWindow = nullptr;
        static COLORREF appliedCaption = 0, appliedText = 0;
        if (appliedWindow == editorWindow && appliedCaption == caption && appliedText == foreground) return;
        const BOOL dark = bg.x*.2126f + bg.y*.7152f + bg.z*.0722f < .5f;
        setAttribute(editorWindow, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
        setAttribute(editorWindow, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof(caption));
        setAttribute(editorWindow, 36 /* DWMWA_TEXT_COLOR */, &foreground, sizeof(foreground));
        appliedWindow = editorWindow;
        appliedCaption = caption;
        appliedText = foreground;
    }
}

#define USE_OLD_STYLE 1

static const char* GetClipboardTextFn_Custom(void* user_data)
{
    static std::string clipboard_str;
    if (!OpenClipboard(NULL)) return NULL;

    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
    if (hData != NULL)
    {
        wchar_t* pwszText = (wchar_t*)GlobalLock(hData);
        if (pwszText)
        {
            int size_needed = WideCharToMultiByte(CP_UTF8, 0, pwszText, -1, NULL, 0, NULL, NULL);
            if (size_needed > 0)
            {
                std::vector<char> buf(size_needed);
                WideCharToMultiByte(CP_UTF8, 0, pwszText, -1, buf.data(), size_needed, NULL, NULL);
                clipboard_str.assign(buf.data());
            }
            GlobalUnlock(hData);
        }
    }
    CloseClipboard();
    return clipboard_str.c_str();
}

static void SetClipboardTextFn_Custom(void* user_data, const char* text) {
    if (!OpenClipboard(NULL)) return;

    EmptyClipboard();

    int size_needed = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, size_needed * sizeof(wchar_t));

    if (hMem) {
        wchar_t* pData = (wchar_t*)GlobalLock(hMem);
        MultiByteToWideChar(CP_UTF8, 0, text, -1, pData, size_needed);
        GlobalUnlock(hMem);

        SetClipboardData(CF_UNICODETEXT, hMem);
    }

    CloseClipboard();
}

xr_string XrUIManager::ConvertCP1251ToUTF8(const char* str)
{
    if (!str || !str[0]) return "";
    int wlen = MultiByteToWideChar(1251, 0, str, -1, NULL, 0);
    if (wlen <= 0) return "";
    xr_vector<wchar_t> wstr(wlen);
    MultiByteToWideChar(1251, 0, str, -1, wstr.data(), wlen);
    int ulen = WideCharToMultiByte(CP_UTF8, 0, wstr.data(), -1, NULL, 0, NULL, NULL);
    if (ulen <= 0) return "";
    xr_vector<char> ustr(ulen);
    WideCharToMultiByte(CP_UTF8, 0, wstr.data(), -1, ustr.data(), ulen, NULL, NULL);
    return xr_string(ustr.data());
}

xr_string XrUIManager::ConvertUTF8ToCP1251(const char* str)
{
    if (!str || !str[0]) return "";
    int wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, str, -1, NULL, 0);
    if (wlen <= 0) return "";
    xr_vector<wchar_t> wstr(wlen);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, str, -1, wstr.data(), wlen);
    int len = WideCharToMultiByte(1251, WC_NO_BEST_FIT_CHARS, wstr.data(), -1, NULL, 0, NULL, NULL);
    if (len <= 0) return "";
    xr_vector<char> result(len);
    WideCharToMultiByte(1251, WC_NO_BEST_FIT_CHARS, wstr.data(), -1, result.data(), len, NULL, NULL);
    return xr_string(result.data());
}

float (*XrUIManager::TitleWidgets)(float x, float y, float height) = nullptr;

XrUIManager::XrUIManager()
{}

XrUIManager::~XrUIManager()
{}

inline void Style()
{
    ImGuiStyle& style = ImGui::GetStyle();
    ImVec4* colors = style.Colors;

    int is3D = 0;

    colors[ImGuiCol_Text] = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
    colors[ImGuiCol_TextDisabled] = ImVec4(0.40f, 0.40f, 0.40f, 1.00f);
    colors[ImGuiCol_ChildBg] = ImVec4(0.25f, 0.25f, 0.25f, 1.00f);
    colors[ImGuiCol_WindowBg] = ImVec4(0.25f, 0.25f, 0.25f, 1.00f);
    colors[ImGuiCol_PopupBg] = ImVec4(0.25f, 0.25f, 0.25f, 1.00f);
    colors[ImGuiCol_Border] = ImVec4(0.12f, 0.12f, 0.12f, 0.71f);
    colors[ImGuiCol_BorderShadow] = ImVec4(1.00f, 1.00f, 1.00f, 0.06f);
    colors[ImGuiCol_FrameBg] = ImVec4(0.42f, 0.42f, 0.42f, 0.54f);
    colors[ImGuiCol_FrameBgHovered] = ImVec4(0.42f, 0.42f, 0.42f, 0.40f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(0.56f, 0.56f, 0.56f, 0.67f);
    colors[ImGuiCol_TitleBg] = ImVec4(0.19f, 0.19f, 0.19f, 1.00f);
    colors[ImGuiCol_TitleBgActive] = ImVec4(0.22f, 0.22f, 0.22f, 1.00f);
    colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.17f, 0.17f, 0.17f, 0.90f);
    colors[ImGuiCol_MenuBarBg] = ImVec4(0.335f, 0.335f, 0.335f, 1.000f);
    colors[ImGuiCol_ScrollbarBg] = ImVec4(0.24f, 0.24f, 0.24f, 0.53f);
    colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.41f, 0.41f, 0.41f, 1.00f);
    colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.52f, 0.52f, 0.52f, 1.00f);
    colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.76f, 0.76f, 0.76f, 1.00f);
    colors[ImGuiCol_CheckMark] = ImVec4(0.65f, 0.65f, 0.65f, 1.00f);
    colors[ImGuiCol_SliderGrab] = ImVec4(0.52f, 0.52f, 0.52f, 1.00f);
    colors[ImGuiCol_SliderGrabActive] = ImVec4(0.64f, 0.64f, 0.64f, 1.00f);
    colors[ImGuiCol_Button] = ImVec4(0.54f, 0.54f, 0.54f, 0.35f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(0.52f, 0.52f, 0.52f, 0.59f);
    colors[ImGuiCol_ButtonActive] = ImVec4(0.76f, 0.76f, 0.76f, 1.00f);
    colors[ImGuiCol_Header] = ImVec4(0.38f, 0.38f, 0.38f, 1.00f);
    colors[ImGuiCol_HeaderHovered] = ImVec4(0.47f, 0.47f, 0.47f, 1.00f);
    colors[ImGuiCol_HeaderActive] = ImVec4(0.76f, 0.76f, 0.76f, 0.77f);
    colors[ImGuiCol_Separator] = ImVec4(0.000f, 0.000f, 0.000f, 0.137f);
    colors[ImGuiCol_SeparatorHovered] = ImVec4(0.700f, 0.671f, 0.600f, 0.290f);
    colors[ImGuiCol_SeparatorActive] = ImVec4(0.702f, 0.671f, 0.600f, 0.674f);
    colors[ImGuiCol_ResizeGrip] = ImVec4(0.26f, 0.59f, 0.98f, 0.25f);
    colors[ImGuiCol_ResizeGripHovered] = ImVec4(0.26f, 0.59f, 0.98f, 0.67f);
    colors[ImGuiCol_ResizeGripActive] = ImVec4(0.26f, 0.59f, 0.98f, 0.95f);
    colors[ImGuiCol_PlotLines] = ImVec4(0.61f, 0.61f, 0.61f, 1.00f);
    colors[ImGuiCol_PlotLinesHovered] = ImVec4(1.00f, 0.43f, 0.35f, 1.00f);
    colors[ImGuiCol_PlotHistogram] = ImVec4(0.90f, 0.70f, 0.00f, 1.00f);
    colors[ImGuiCol_PlotHistogramHovered] = ImVec4(1.00f, 0.60f, 0.00f, 1.00f);
    colors[ImGuiCol_TextSelectedBg] = ImVec4(0.73f, 0.73f, 0.73f, 0.35f);
    colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.80f, 0.80f, 0.80f, 0.35f);
    colors[ImGuiCol_DragDropTarget] = ImVec4(1.00f, 1.00f, 0.00f, 0.90f);
    colors[ImGuiCol_NavHighlight] = ImVec4(0.26f, 0.59f, 0.98f, 1.00f);
    colors[ImGuiCol_NavWindowingHighlight] = ImVec4(1.00f, 1.00f, 1.00f, 0.70f);
    colors[ImGuiCol_NavWindowingDimBg] = ImVec4(0.80f, 0.80f, 0.80f, 0.20f);

    style.PopupRounding = 3;

    style.WindowPadding = ImVec2(4, 4);
    style.FramePadding = ImVec2(6, 4);
    style.ItemSpacing = ImVec2(6, 2);

    style.ScrollbarSize = 18;

    style.WindowBorderSize = 1;
    style.ChildBorderSize = 1;
    style.PopupBorderSize = 1;
    style.FrameBorderSize = is3D;

    style.WindowRounding = 3;
    style.ChildRounding = 3;
    style.FrameRounding = 3;
    style.ScrollbarRounding = 2;
    style.GrabRounding = 3;

#ifdef IMGUI_HAS_DOCK 
    style.TabBorderSize = is3D;
    style.TabRounding = 3;

    colors[ImGuiCol_DockingEmptyBg] = ImVec4(0.38f, 0.38f, 0.38f, 1.00f);
    colors[ImGuiCol_Tab] = ImVec4(0.25f, 0.25f, 0.25f, 1.00f);
    colors[ImGuiCol_TabHovered] = ImVec4(0.40f, 0.40f, 0.40f, 1.00f);
    colors[ImGuiCol_TabActive] = ImVec4(0.33f, 0.33f, 0.33f, 1.00f);
    colors[ImGuiCol_TabUnfocused] = ImVec4(0.25f, 0.25f, 0.25f, 1.00f);
    colors[ImGuiCol_TabUnfocusedActive] = ImVec4(0.33f, 0.33f, 0.33f, 1.00f);
    colors[ImGuiCol_DockingPreview] = ImVec4(0.85f, 0.85f, 0.85f, 0.28f);

    if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
    {
        style.WindowRounding = 0.0f;
        style.Colors[ImGuiCol_WindowBg].w = 1.0f;
    }
#endif
}

void XrUIManager::Initialize(HWND hWnd, IDirect3DDevice9* device, const char* ini_path)
{
    editorWindow = hWnd;
    effectsDirty = true;
    editorPresence.Initialize(true);

    IMGUI_CHECKVERSION();
    aboutDevice = device;
    aboutLogoAttempted = false;
    aboutRequested = false;
    uiScale = requestedUIScale = 1.f;
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    (void)io;

    io.GetClipboardTextFn = GetClipboardTextFn_Custom;
    SDKLocalization::Initialize(io);
    io.SetClipboardTextFn = SetClipboardTextFn_Custom;

    xr_strcpy(m_name_ini, ini_path);
    io.IniFilename = m_name_ini;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;

    // LauncherAssets embeds Launcher/assets/gui/Font.otf. Resolve beside the
    // executable so changing the SDK working directory cannot lose the font.
    wchar_t assetsPath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, assetsPath, MAX_PATH);
    wchar_t* slash = wcsrchr(assetsPath, L'\\');
    if (slash)
    {
        slash[1] = 0;
        wcscat_s(assetsPath, L"LauncherAssets.dll");
        editorFontAssets = LoadLibraryExW(assetsPath, nullptr, LOAD_LIBRARY_AS_DATAFILE);
    }
    // Roboto: Regular for everything, Bold for titles, Thin for large text. The faces are in LauncherAssets.dll
    // and are found by their names (ModernUI::FindFont), Segoe UI fills the characters Roboto has not.
    const auto addFace = [&](int resourceId, const char* name, float size, bool merge) -> ImFont*
    {
        if (!editorFontAssets)
            return nullptr;
        HRSRC resource = FindResourceW(editorFontAssets, MAKEINTRESOURCEW(resourceId), MAKEINTRESOURCEW(10));
        HGLOBAL data = resource ? LoadResource(editorFontAssets, resource) : nullptr;
        void* bytes = data ? LockResource(data) : nullptr;
        const DWORD length = resource ? SizeofResource(editorFontAssets, resource) : 0;
        if (!bytes || !length)
            return nullptr;
        ImFontConfig config;
        config.OversampleH = 3;
        config.OversampleV = 2;
        config.FontDataOwnedByAtlas = false;
        strcpy_s(config.Name, name);
        ImFont* face = io.Fonts->AddFontFromMemoryTTF(bytes, int(length), size, &config, SDKLocalization::GlyphRanges());
        if (face && merge)
        {
            char windowsPath[MAX_PATH] = {};
            GetWindowsDirectoryA(windowsPath, MAX_PATH);
            strcat_s(windowsPath, "\\Fonts\\segoeui.ttf");
            if (GetFileAttributesA(windowsPath) != INVALID_FILE_ATTRIBUTES)
            {
                ImFontConfig fallback;
                fallback.MergeMode = true;
                fallback.OversampleH = 3;
                fallback.OversampleV = 2;
                io.Fonts->AddFontFromFileTTF(windowsPath, size, &fallback, SDKLocalization::GlyphRanges());
            }
        }
        if (face) SDKLocalization::AddFontFallbacks(face, size, SDKLocalization::GlyphRanges());
        return face;
    };
    ImFont* font = addFace(IDR_LAUNCHER_FONT, "Roboto Regular", 16.f, true);
    addFace(IDR_FONT_BOLD, "Roboto Bold", 16.f, true);
    addFace(IDR_FONT_THIN, "Roboto Thin", 28.f, false);
    // Consolas: the code of the Script Editor. Every Windows has it, with Cyrillic.
    {
        char monoPath[MAX_PATH] = {};
        GetWindowsDirectoryA(monoPath, MAX_PATH);
        strcat_s(monoPath, "\\Fonts\\consola.ttf");
        if (GetFileAttributesA(monoPath) != INVALID_FILE_ATTRIBUTES)
        {
            ImFontConfig mono;
            mono.OversampleH = 3;
            mono.OversampleV = 2;
            strcpy_s(mono.Name, "Consolas");
            io.Fonts->AddFontFromFileTTF(monoPath, 15.f, &mono, io.Fonts->GetGlyphRangesCyrillic());
        }
    }
    if (!font)
        font = io.Fonts->AddFontDefault();
    SDKLocalization::AddFontFallbacks(font, font->FontSize > 0.f ? font->FontSize : 16.f, SDKLocalization::GlyphRanges());
    io.FontDefault = font;

    ImGui::StyleColorsClassic();

#ifndef USE_OLD_STYLE
    // ImGui::Spectrum::LoadFont() replaced the SDK font with Source Sans Pro: Roboto is the font now
    Style();
#endif

    ImGui::GetStyle().ItemSpacing = ImVec2(3, 3);
    ImGui::GetStyle().FramePadding = ImVec2(3, 1);
    ImGui_ImplWin32_Init(hWnd);
    ImGui_ImplDX9_Init(device);
    SDKDialogs::Initialize(hWnd);
    customFrame = true;
    const LONG_PTR frameStyle = GetWindowLongPtrW(hWnd, GWL_STYLE);
    SetWindowLongPtrW(hWnd, GWL_STYLE, frameStyle & ~WS_CAPTION);
    SetWindowPos(hWnd, nullptr, 0,0,0,0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void XrUIManager::Destroy()
{
    SDKMedia::Shutdown();
    mediaControlsRect = {};
    SDKDialogs::Shutdown();
    windowVisuals.clear();
    if (aboutLogo) aboutLogo->Release();
    aboutLogo = nullptr;
    aboutLogoPixels.clear();
    aboutSourceWidth = aboutSourceHeight = aboutLogoWidth = aboutLogoHeight = 0;
    aboutDevice = nullptr;
    effectsDirty = true;
    UpdateBackdrop();
    editorWindow = nullptr;
    customFrame = false;
    editorPresence.Shutdown();
    ImGui_ImplDX9_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    if (editorFontAssets) FreeLibrary(editorFontAssets);
    editorFontAssets = nullptr;
}

void XrUIManager::ResetBegin()
{
    windowVisuals.clear();
    ImGui_ImplDX9_InvalidateDeviceObjects();
}

void XrUIManager::ResetEnd()
{
    ImGui_ImplDX9_CreateDeviceObjects();
}

void XrUIManager::OnDrawUI()
{}

static bool shortcutsBlocked = false;
void XrUIManager::BlockShortcuts(bool block) { shortcutsBlocked = block; }

void XrUIManager::ApplyShortCut(DWORD Key)
{
    if (shortcutsBlocked || ImGui::GetIO().WantTextInput)
        return;
    bool IsFail = true;
    if (Key >= 'A' && Key <= 'Z')
    {
        IsFail = false;
    }
    else if (Key >= '0' && Key <= '9')
    {
        IsFail = false;
    }
    else
    {
        switch (Key)
        {
        case VK_LEFT:
        case VK_RIGHT:
        case VK_UP:
        case VK_DOWN:
        case VK_NUMPAD0:
        case VK_NUMPAD1:
        case VK_NUMPAD2:
        case VK_NUMPAD3:
        case VK_NUMPAD4:
        case VK_NUMPAD5:
        case VK_NUMPAD6:
        case VK_NUMPAD7:
        case VK_NUMPAD8:
        case VK_NUMPAD9:
        case VK_F1:
        case VK_F2:
        case VK_F3:
        case VK_F4:
        case VK_F5:
        case VK_F6:
        case VK_F7:
        case VK_F8:
        case VK_F9:
        case VK_F10:
        case VK_F11:
        case VK_F12:
        case VK_DELETE:
        case VK_ADD:
        case VK_SUBTRACT:
        case VK_MULTIPLY:
        case VK_DIVIDE:
        case VK_OEM_PLUS:
        case VK_OEM_MINUS:
        case VK_OEM_1:
        case VK_OEM_COMMA:
        case VK_OEM_PERIOD:
        case VK_OEM_2:
        case VK_OEM_4:
        case VK_OEM_5:
        case VK_OEM_6:
        case VK_OEM_7:
        case VK_SPACE:
        case VK_CANCEL:
        case VK_RETURN:
            IsFail = false;
            break;
        default:
            break;
        }
    }
    if (IsFail)
        return;

    int ShiftState = ssNone;

    if (ImGui::GetIO().KeyShift)
        ShiftState |= ssShift;
    if (ImGui::GetIO().KeyCtrl)
        ShiftState |= ssCtrl;
    if (ImGui::GetIO().KeyAlt)
        ShiftState |= ssAlt;

    if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
        ShiftState |= ssLeft;
    if (ImGui::IsMouseDown(ImGuiMouseButton_Right))
        ShiftState |= ssRight;
    ApplyShortCut(Key, ShiftState);
}

void XrUIManager::Push(XrUI* ui, bool need_deleted)
{
    m_UIArray.push_back(ui);
    ui->Flags.set(!need_deleted, XrUI::F_NoDelete);
}

void XrUIManager::UpdateDiscordPresence()
{
    const xr_string environment = DiscordEnvironment();
    const xr_string document = DiscordDocument();
    editorPresence.Tick(environment.c_str(), FarkashedDiscord::AnsiToUtf8(document.c_str()));
}

const char* XrUIManager::GetDiscordStatus()
{
    return editorPresence.Status();
}

void XrUIManager::ShowAbout() { aboutRequested = true; }

void XrUIManager::Toast(EUIToast kind, const char* title, const char* text, const char* key, std::function<void()> action)
{
    if (!ImGui::GetCurrentContext()) return;
    SToast toast;
    toast.kind = kind;
    toast.title = title ? title : "";
    toast.text = text ? text : "";
    toast.key = key ? key : "";
    toast.action = action;
    toast.id = nextToast++;
    if (!toast.key.empty())
        for (SToast& other : toasts)
            if (other.key == toast.key && !other.closing)
            {
                toast.shown = other.shown;
                toast.y = other.y;
                toast.id = other.id;
                other = toast;
                return;
            }
    toasts.push_back(toast);
    size_t open = 0;
    for (size_t n = toasts.size(); n-- > 0;)
        if (!toasts[n].closing && ++open > 4) toasts[n].closing = true;
}

void XrUIManager::SetUIScale(float scale)
{
    requestedUIScale = std::isfinite(scale) ? (scale < .75f ? .75f : scale > 2.f ? 2.f : scale) : 1.f;
}
float XrUIManager::GetUIScale() { return uiScale; }
void XrUIManager::SetMediaPlayerVisible(bool visible)
{
    mediaPlayerVisible = visible;
    if (!visible) mediaControlsRect = {};
}
float XrUIManager::GetToolBarHeight() { return UIToolBarSize*uiScale; }
float XrUIManager::GetTitleBarHeight() { return UITitleBarSize*uiScale; }
void XrUIManager::SetStatusBarVisible(bool visible) { statusBarVisible = visible; }
float XrUIManager::GetStatusBarHeight() { return statusBarVisible ? UIStatusBarSize*uiScale : 0.f; }
void XrUIManager::SetThemeColors(const ImVec4* colors)
{
    std::copy(colors,colors+ImGuiCol_COUNT,themeTarget);
    if (!themeReady) std::copy(colors,colors+ImGuiCol_COUNT,ImGui::GetStyle().Colors);
    themeReady = true;
}

void XrUIManager::SetWindowEffects(const float*, float, float, bool, bool, float)
{
    // Legacy theme files remain readable; window effects have been removed.
}

bool XrUIManager::IsBackgroundBlurAvailable() { return false; }
static bool dockSpaceEnabled = true;
void XrUIManager::SetDockSpaceEnabled(bool enabled) { dockSpaceEnabled = enabled; }
void XrUIManager::SetGlassAmbient(float minX, float minY, float maxX, float maxY)
{
    ModernUI::Glass().ambientMin = ImVec2(minX, minY);
    ModernUI::Glass().ambientMax = ImVec2(maxX, maxY);
}

bool XrUIManager::HandleWindowFrame(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam, LRESULT& result)
{
    if (hwnd == editorWindow && SDKDialogs::HandleMessage(message, lParam, result)) return true;
    if (!customFrame || hwnd != editorWindow || IsIconic(hwnd)) return false;
    if (message == WM_GETMINMAXINFO)
    {
        result = DefWindowProcW(hwnd, message, wParam, lParam);
        MINMAXINFO* limits = reinterpret_cast<MINMAXINFO*>(lParam);
        if (limits->ptMinTrackSize.x < 360) limits->ptMinTrackSize.x = 360;
        if (limits->ptMinTrackSize.y < 240) limits->ptMinTrackSize.y = 240;
        return true;
    }
    if (message == WM_NCCALCSIZE)
    {
        // Remove native decorations; maximized windows stay within the monitor work area.
        if (wParam && IsZoomed(hwnd))
        {
            MONITORINFO monitor = { sizeof(MONITORINFO) };
            if (GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST), &monitor))
                reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam)->rgrc[0] = monitor.rcWork;
        }
        result = 0;
        return true;
    }
    if (message != WM_NCHITTEST) return false;
    POINT point = { static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)) };
    ScreenToClient(hwnd,&point);
    RECT client = {};
    GetClientRect(hwnd,&client);
    const int edge = 6;
    if (!IsZoomed(hwnd))
    {
        const bool left = point.x < edge, right = point.x >= client.right-edge;
        const bool top = point.y < edge, bottom = point.y >= client.bottom-edge;
        if (top || bottom || left || right)
        {
            result = top ? (left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP) :
                bottom ? (left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM) : left ? HTLEFT : HTRIGHT;
            return true;
        }
    }
    // Keep the controls in the client area so ImGui receives their clicks.
    const bool mediaControl = PtInRect(&mediaControlsRect,point) != FALSE;
    const bool menu = PtInRect(&titleMenuRect,point) != FALSE;
    result = point.y < GetTitleBarHeight() && point.x < client.right-100*uiScale && !mediaControl && !menu ? HTCAPTION : HTCLIENT;
    return true;
}

void XrUIManager::Draw()
{
    SDKDialogs::Pump();
    UpdateBackdrop();
    if (uiScale != requestedUIScale) windowVisuals.clear();
    ApplyUIScale();
    ImGui_ImplDX9_NewFrame();
    ImGui_ImplWin32_NewFrame();
    UpdateTheme();
    ImGui::NewFrame();
    {
        ImGuiViewport* viewport = ImGui::GetMainViewport();
        DrawWindowTitleBar(DiscordDocument(),IsDocumentModified());
        m_MenuBarHeight = GetTitleBarHeight();
        const float top = m_MenuBarHeight + GetToolBarHeight() + GetStatusBarHeight();
        ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x, viewport->Pos.y + top - GetStatusBarHeight()));
        ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, (viewport->Size.y > top ? viewport->Size.y - top : 1.f)));
        ImGui::SetNextWindowViewport(viewport->ID);
        ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        // Without the dock space the window only measures the workspace: the mouse goes through it to the scene
        ImGui::Begin("Master DockSpace", NULL, window_flags | ImGuiWindowFlags_NoBackground | (dockSpaceEnabled ? 0 : ImGuiWindowFlags_NoInputs));
        ImGuiID dockMain = ImGui::GetID("MyDockspace");

        // Docked panels share the opaque workspace background.
        ImVec4 dockBackground = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
        dockBackground.w = 1.f;
        ImGui::PushStyleColor(ImGuiCol_WindowBg, dockBackground);
        if (dockSpaceEnabled)
            ImGui::DockSpace(dockMain, ImVec2(0,0), ImGuiDockNodeFlags_PassthruCentralNode);
        ImGui::PopStyleColor();
        ImGui::End();
        ImGui::PopStyleVar(3);
    }

    // Draw() can Push() another window and reallocate the vector.
    // New windows are drawn next frame; do not retain iterators across callbacks.
    const size_t window_count = m_UIArray.size();
    for (size_t i = 0; i < window_count; ++i)
    {
        XrUI* ui = m_UIArray[i];
        ui->Draw();
    }

    OnDrawUI();
    DrawAbout();
    DrawToasts();
    UpdateCaptionTheme();
    // Docked ImGui windows normally suppress their border and rounding.
    // Add the thin panel contour after contents, keeping docking hit regions.
    const ImGuiStyle& panelStyle = ImGui::GetStyle();
    for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
    {
        if (!window->Active || window->Hidden || !window->DockIsActive ||
            !window->DockTabIsVisible || (window->Flags & ImGuiWindowFlags_ChildWindow))
            continue;
        // Panels in the drawers of the Level Editor lie on the glass of the drawer, it has its own contour
        if (window->DockNode && window->DockNode->HostWindow && strncmp(window->DockNode->HostWindow->Name, "##Drawer", 8) == 0)
            continue;
        const ImVec2 min(window->Pos.x + .5f, window->Pos.y + .5f);
        const ImVec2 max(window->Pos.x + window->Size.x - .5f,
            window->Pos.y + window->Size.y - .5f);
        window->DrawList->AddRect(min, max, ImGui::GetColorU32(ImGuiCol_Border),
            panelStyle.ChildRounding, 0, panelStyle.ChildBorderSize);
    }
    ImGui::Render();
    RenderAnimatedWindows();

    for (size_t i = m_UIArray.size(); i > 0; i--)
    {
        if (m_UIArray[i - 1]->IsClosed())
        {
            if (!m_UIArray[i - 1]->Flags.test(XrUI::F_NoDelete))
            {
                xr_delete(m_UIArray[i - 1]);
            }
            m_UIArray.erase(m_UIArray.begin() + (i - 1));
            i = m_UIArray.size();
            if (i == 0)
                return;
        }
    }
}

IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

LRESULT XrUIManager::WndProcHandler(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    LRESULT dialogResult = 0;
    if (SDKDialogs::HandleMessage(msg, lParam, dialogResult)) return dialogResult;
    if (msg == WM_DWMCOMPOSITIONCHANGED) effectsDirty = true;
    switch (msg)
    {
    case WM_DESTROY:
        ::PostQuitMessage(0);
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        switch (wParam)
        {
        case VK_MENU:
        case VK_CONTROL:
        case VK_SHIFT:
            break;
        default:
            ApplyShortCut(wParam);
            break;
        }
        break;
    case WM_CHAR:
        if (wParam > 0 && wParam < 0x10000)
        {
            wchar_t wch = 0;
            if (wParam >= 0x80 && wParam <= 0xFF)
            {
                char ch = (char)wParam;
                if (MultiByteToWideChar(1251, 0, &ch, 1, &wch, 1) > 0)
                {
                    ImGui::GetIO().AddInputCharacter(wch);
                    return 0;
                }
            }
            ImGui::GetIO().AddInputCharacterUTF16((unsigned short)wParam);
        }
        return 0;
    default:
        break;
    }
    return ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam);
}
