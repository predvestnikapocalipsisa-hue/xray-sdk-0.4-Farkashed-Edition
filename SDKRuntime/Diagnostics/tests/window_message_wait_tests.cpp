#include <atomic>
#include <cstdlib>
#include <cstdio>
#include <thread>

#include "../../../External/DXVK/src/util/sync/sync_signal.h"

namespace {
constexpr UINT SentMessage = WM_APP + 1;
constexpr UINT PostedMessage = WM_APP + 2;
dxvk::mutex callbackMutex;
std::atomic<unsigned> handled { 0 };

LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == SentMessage) {
        // The waiting thread must release its condition mutex before dispatch.
        std::lock_guard<dxvk::mutex> lock(callbackMutex);
        ++handled;
        return 42;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

bool TestConditionWait(HWND window) {
    dxvk::condition_variable condition;
    bool done = false;
    bool sent = false;
    std::thread worker([&] {
        DWORD_PTR result = 0;
        sent = SendMessageTimeoutW(window, SentMessage, 0, 0,
            SMTO_ABORTIFHUNG | SMTO_BLOCK, 1500, &result) && result == 42;
        std::lock_guard<dxvk::mutex> lock(callbackMutex);
        done = true;
        condition.notify_one();
    });
    {
        std::unique_lock<dxvk::mutex> lock(callbackMutex);
        dxvk::waitWithWindowMessages(condition, lock, [&] { return done; });
        if (!lock.owns_lock()) std::abort();
    }
    worker.join();
    return sent;
}

template<typename Fence>
bool TestFenceWait(HWND window) {
    Fence fence;
    bool sent = false;
    std::thread worker([&] {
        DWORD_PTR result = 0;
        sent = SendMessageTimeoutW(window, SentMessage, 0, 0,
            SMTO_ABORTIFHUNG | SMTO_BLOCK, 1500, &result) && result == 42;
        fence.signal(1);
    });
    fence.wait(1);
    worker.join();
    return sent && fence.value() == 1;
}
}

int main() {
    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"XRaySDK-MessageWaitTest";
    if (!RegisterClassW(&wc)) return 1;
    HWND window = CreateWindowW(wc.lpszClassName, L"", 0, 0, 0, 0, 0,
        nullptr, nullptr, wc.hInstance, nullptr);
    if (!window) return 2;

    // Ordinary editor events and quit must survive a renderer wait untouched.
    PostMessageW(window, PostedMessage, 0, 0);
    PostQuitMessage(17);
    bool ok = TestConditionWait(window);
    ok = TestFenceWait<dxvk::sync::Fence>(window) && ok;
    ok = TestFenceWait<dxvk::sync::CallbackFence>(window) && ok;
    MSG message = {};
    // WM_QUIT bypasses PeekMessage filters, so inspect it before posted input.
    ok = PeekMessageW(&message, nullptr, WM_QUIT, WM_QUIT, PM_REMOVE)
        && message.message == WM_QUIT && message.wParam == 17 && ok;
    ok = PeekMessageW(&message, window, PostedMessage, PostedMessage, PM_REMOVE)
        && message.message == PostedMessage && ok;
    ok = handled == 3 && ok;

    // A completed fence must also return immediately without a worker.
    dxvk::sync::Fence completed(7);
    completed.wait(7);
    DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    std::puts(ok ? "PASS: renderer waits service synchronous sends and preserve posted events"
                 : "FAIL: window-message wait regression");
    return ok ? 0 : 3;
}
