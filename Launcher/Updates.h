#pragma once
#include "UpdateBridge.h"
#include "../LauncherAssets/ResourceIds.h"
#include "imgui.h"
#include "SDKPanel.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <cmath>

namespace SDKUpdates
{
    class Panel
    {
        std::wstring target, directory, script, state;
        std::string localVersion, phase, message;
        HANDLE process = nullptr;
        bool requested = false;
        float progress = 0.f, rate = 0.f;
        double nextPoll = 0;
        SDKUI::Panel panel;
        std::string shownPhase;
        double phaseTime = 0;
        float shownProgress = 0.f;
        ImVec4 tint = ImVec4(0, 0, 0, 0);

        void Start(bool install)
        {
            if (process) { CloseHandle(process); process = nullptr; }
            HMODULE binary = LoadLibraryExW((target + L"\\Launcher.exe").c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
            HRSRC info = binary ? FindResourceW(binary, MAKEINTRESOURCEW(IDR_SDK_BUILD_INFO), RT_RCDATA) : nullptr;
            HGLOBAL loaded = info ? LoadResource(binary, info) : nullptr;
            const char* bytes = loaded ? static_cast<const char*>(LockResource(loaded)) : nullptr;
            if (bytes) { std::istringstream stream(std::string(bytes, SizeofResource(binary, info))); std::getline(stream, localVersion); }
            if (binary) FreeLibrary(binary);
            if (!localVersion.empty() && localVersion.back() == '\r') localVersion.pop_back();
            if (localVersion.empty()) { phase = "error"; message = "Installed SDK has no embedded version information."; return; }
            if (directory.empty()) {
                wchar_t temp[MAX_PATH] = {}, unique[MAX_PATH] = {};
                if (!GetTempPathW(MAX_PATH, temp) || !GetTempFileNameW(temp, L"xru", 0, unique)) { phase="error"; message="Cannot create updater workspace."; return; }
                DeleteFileW(unique); directory = unique;
                if (!CreateDirectoryW(directory.c_str(), nullptr)) { phase="error"; message="Cannot create updater workspace."; return; }
            }
            script = directory + L"\\Update.ps1"; state = directory + L"\\state.txt";
            DeleteFileW(state.c_str());
            HMODULE module = GetModuleHandleW(nullptr);
            HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(IDR_SDK_UPDATE_SCRIPT), RT_RCDATA);
            HGLOBAL data = resource ? LoadResource(module, resource) : nullptr;
            const void* contents = data ? LockResource(data) : nullptr;
            if (!contents) { phase="error"; message="Updater script resource is missing."; return; }
            std::ofstream output(script, std::ios::binary);
            output.write(static_cast<const char*>(contents), SizeofResource(module,resource)); output.close();
            if (!output) { phase="error"; message="Cannot write updater script."; return; }
            wchar_t system[MAX_PATH] = {}; GetSystemDirectoryW(system, MAX_PATH);
            const std::wstring executable = std::wstring(system) + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
            std::wstring version(localVersion.begin(),localVersion.end());
            // Build info is trusted, but never allow it to break argument quoting.
            if (version.find_first_of(L"\"\r\n") != std::wstring::npos) { phase="error"; message="Invalid local version."; return; }
            std::wstring command = L"\"" + executable + L"\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"" + script +
                L"\" -Target \"" + target + L"\" -LocalVersion \"" + version + L"\" -State \"" + state + L"\"" + (install ? L" -Install" : L"");
            STARTUPINFOW startup = {}; startup.cb = sizeof(startup); PROCESS_INFORMATION result = {};
            if (!CreateProcessW(executable.c_str(), &command[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                directory.c_str(), &startup, &result)) { phase="error"; message="Cannot start update worker."; return; }
            CloseHandle(result.hThread); process = result.hProcess;
            phase="checking"; message="Checking GitHub releases..."; progress=rate=0;
        }

    public:
        ~Panel() { if (process) CloseHandle(process); }
        const std::wstring& Target() const { return target; }
        bool InitializeFromCommandLine()
        {
            int count=0; auto args=CommandLineToArgvW(GetCommandLineW(), &count);
            bool check=false;
            if (args) {
                for (int i=1;i<count;++i) {
                    if (wcscmp(args[i],L"--check-updates")==0) check=true;
                    if (wcscmp(args[i],L"--update-target")==0 && i+1<count) target=FarkashedLauncher::FullPath(args[++i]);
                }
                LocalFree(args);
            }
            if (check && !target.empty()) { requested=true; Start(false); return true; }
            return false;
        }
        bool Busy() const { return phase=="checking" || phase=="downloading" || phase=="extracting" || phase=="waiting" || phase=="installing"; }
        void Poll()
        {
            if (!process || ImGui::GetTime()<nextPoll) return;
            nextPoll=ImGui::GetTime()+.1;
            std::ifstream input(state, std::ios::binary);
            std::string newPhase, newMessage;
            float newProgress=0, newRate=0;
            if (std::getline(input,newPhase) && std::getline(input,newMessage) && input>>newProgress>>newRate) {
                phase=newPhase; message=newMessage; progress=newProgress; rate=newRate;
            }
            if (WaitForSingleObject(process,0)==WAIT_OBJECT_0) {
                if (Busy()) { phase="error"; message="Update worker stopped unexpectedly. Try again."; }
                CloseHandle(process); process=nullptr;
            }
        }
        void Draw(float scale)
        {
            using SDKBackdrop::Color;
            if (requested) { ImGui::OpenPopup("SDK updates"); requested=false; }
            const float padding=28.f, footer=76.f, panelHeight=326.f, plate=52.f;
            ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg,ImVec4(0.f,0.f,0.f,.55f));
            const bool visible=panel.Begin("SDK updates",540.f,panelHeight,scale);
            ImGui::PopStyleColor();
            if (!visible) return;
            const bool busy=Busy();
            if (shownPhase!=phase)
            {
                // The header and the footer come anew, the bar starts from the beginning
                if (!shownPhase.empty()) phaseTime=ImGui::GetTime();
                shownPhase=phase; shownProgress=progress;
            }
            shownProgress=ModernUI::Step(shownProgress,progress,9.f);
            const float since=float(ImGui::GetTime()-phaseTime)/.35f;
            const float appear=panel.motion ? (std::min)(panel.Appear(.05f),ModernUI::EaseOut((std::max)(0.f,(std::min)(1.f,since)))) : 1.f;

            struct Look { const char *icon, *title; };
            const Look look=phase=="checking" ? Look{"Search","Checking for updates"} : phase=="available" ? Look{"Download","Update available"} :
                phase=="downloading" ? Look{"Download","Downloading the update"} : phase=="extracting" ? Look{"Layers","Preparing files"} :
                phase=="waiting" ? Look{"Clock","Waiting for SDK to close"} : phase=="installing" ? Look{"Build","Installing the update"} :
                phase=="done" ? Look{"Success","SDK is updated"} : phase=="current" ? Look{"Success","No updates"} : Look{"Error","Update failed"};
            const ImVec4 wanted=phase=="error" ? ImVec4(1.f,.27f,.32f,1.f) : phase=="done" || phase=="current" ? ImVec4(.30f,.80f,.48f,1.f) : panel.accent;
            tint=tint.w>0.f ? ImVec4(ModernUI::Step(tint.x,wanted.x,7.f),ModernUI::Step(tint.y,wanted.y,7.f),ModernUI::Step(tint.z,wanted.z,7.f),1.f) : wanted;

            const float s=panel.s, shift=(1.f-appear)*14.f*s;
            const ImVec2 min=panel.min, max=panel.max;
            ImDrawList* draw=ImGui::GetWindowDrawList();
            panel.Background(tint,210.f,40,.3f,.35f);

            // ---- state
            const ImVec2 center(min.x+(padding+plate*.5f)*s,min.y+(62.f+plate*.5f)*s);
            const float half=plate*.5f*s;
            if (panel.motion && !busy)
            {
                const float ring=std::fmod(panel.time*.55f,1.f), r=half*(1.f+ring*.45f);
                draw->AddRect(ImVec2(center.x-r,center.y-r),ImVec2(center.x+r,center.y+r),Color(tint,(1.f-ring)*.35f),(13.f+ring*8.f)*s,0,1.5f*s);
            }
            draw->AddRectFilled(ImVec2(center.x-half,center.y-half),ImVec2(center.x+half,center.y+half),Color(tint,.22f),13.f*s);
            if (busy)
            {
                // An arc around the icon while the worker is busy
                const float from=panel.elapsed*3.2f, sweep=1.5f+.7f*std::sin(panel.time*1.9f);
                draw->PathArcTo(center,half*.80f,from,from+sweep,28);
                draw->PathStroke(Color(tint,.9f),0,2.f*s);
            }
            const float glyph=(busy ? 20.f : 26.f)*s*(.75f+.25f*appear);
            ModernUI::DrawPath(ModernUI::IconPath(look.icon),ImVec2(center.x-glyph*.5f,center.y-glyph*.5f),glyph,Color(tint,appear),draw);
            const float textX=min.x+(padding+plate+16.f)*s;
            SDKUI::Text(ImVec2(textX+shift,min.y+65.f*s),21.f*s,panel.ink,appear,look.title);
            const std::string installed=std::string(phase=="done" ? "Previous version: " : "Installed version: ")+(localVersion.empty() ? std::string("unknown") : localVersion);
            SDKUI::Text(ImVec2(textX+shift,min.y+94.f*s),14.f*s,panel.ink,.5f*appear,installed.c_str());

            // ---- message, a long one scrolls in its own place
            const ImVec2 cardMin(min.x+padding*s,min.y+130.f*s), cardMax(max.x-padding*s,max.y-(footer+16.f)*s);
            draw->AddRectFilled(cardMin,cardMax,Color(SDKBackdrop::Mix(panel.base,panel.ink,.04f),.72f),12.f*s);
            draw->AddRect(cardMin,cardMax,Color(panel.ink,.10f),12.f*s);
            ImGui::SetCursorScreenPos(ImVec2(cardMin.x+16.f*s,cardMin.y+12.f*s));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(0,0));
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha,(std::max)(.01f,appear));
            ImGui::PushStyleColor(ImGuiCol_ChildBg,ImVec4(0,0,0,0));
            ImGui::BeginChild("##UpdateMessage",ImVec2(cardMax.x-cardMin.x-24.f*s,cardMax.y-cardMin.y-24.f*s),false);
            ImGui::SetWindowFontScale(15.f*s/(ImGui::GetFont()->FontSize*ImGui::GetIO().FontGlobalScale));
            ImGui::PushTextWrapPos(0);
            ImGui::TextUnformatted(message.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndChild();
            ImGui::PopStyleColor();
            ImGui::PopStyleVar(2);

            // ---- footer
            const float footerY=panel.Footer(footer);
            bool close=panel.Caption("SDK updates",!busy);
            if (busy)
            {
                const bool measured=phase=="downloading" || phase=="installing";
                const char* label=phase=="checking" ? "Contacting GitHub" : phase=="extracting" ? "Unpacking" :
                    phase=="waiting" ? "Close all editors to continue" : phase=="installing" ? "Copying files" : "Downloading";
                const float y=footerY+16.f*s, barY=footerY+46.f*s, right=max.x-padding*s;
                SDKUI::Text(ImVec2(cardMin.x,y+3.f*s),15.f*s,panel.ink,.85f*appear,label);
                if (measured)
                {
                    char percent[16], speed[48];
                    std::snprintf(percent,sizeof(percent),"%d%%",int(100.f*(std::max)(0.f,(std::min)(1.f,shownProgress))+.5f));
                    const float width=SDKUI::TextWidth(percent,22.f*s);
                    SDKUI::Text(ImVec2(right-width,y-3.f*s),22.f*s,panel.ink,appear,percent);
                    if (rate>0.f)
                    {
                        std::snprintf(speed,sizeof(speed),"%.2f MB/s",rate/1048576.f);
                        SDKUI::Text(ImVec2(right-width-12.f*s-SDKUI::TextWidth(speed,14.f*s),y+4.f*s),14.f*s,panel.ink,.5f*appear,speed);
                    }
                }
                panel.Progress(ImVec2(cardMin.x,barY),right-cardMin.x,shownProgress,measured);
            }
            else
            {
                const float height=36.f*s, y=footerY+(footer*s-height)*.5f;
                float x=max.x-padding*s;
                const auto button=[&](const char* label, const char* icon, float width, bool primary)
                {
                    x-=width*s;
                    const bool pressed=panel.Button(label,icon,ImVec2(x,y),ImVec2(width*s,height),primary,appear);
                    x-=10.f*s;
                    return pressed;
                };
                if (phase=="available")
                {
                    if (button("Download and install","Download",214.f,true)) Start(true);
                    close|=button("Later",nullptr,100.f,false);
                }
                else if (phase=="error")
                {
                    if (button("Retry","Refresh",110.f,true)) Start(false);
                    close|=button("Close",nullptr,100.f,false);
                }
                else if (phase=="done")
                {
                    if (button("Open updated SDK","RunInGame",196.f,true))
                        ShellExecuteW(nullptr,L"open",(target+L"\\Launcher.exe").c_str(),nullptr,target.c_str(),SW_SHOWNORMAL);
                    close|=button("Close",nullptr,100.f,false);
                }
                else close|=button("OK",nullptr,110.f,true);
                close|=ImGui::IsKeyPressed(ImGuiKey_Escape);
            }
            if (close && !busy) ImGui::CloseCurrentPopup();
            panel.End(tint);
        }
    };
}
