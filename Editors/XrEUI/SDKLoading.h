#pragma once
#include <windows.h>
#include "imgui.h"
#include <memory>
#include <string>

// Loading window. It is drawn by its own thread: the background moves while the editor is busy.
class SDKLoading
{
public:
    struct Look
    {
        ImVec4 background, accent, text;
        float scale = 1.f;
        bool motion = true;
    };
    SDKLoading();
    ~SDKLoading();
    SDKLoading(const SDKLoading&) = delete;
    SDKLoading& operator=(const SDKLoading&) = delete;

    bool Start(HWND owner, const Look& look);
    // Text is UTF-8, fraction is 0..1
    void Update(const std::string& text, float fraction, float completed, float total);
    void Stop(bool wait);
    // Hidden while a dialog waits for an answer
    static void Suspend(bool suspend);

private:
    struct State;
    std::shared_ptr<State> state;
};
