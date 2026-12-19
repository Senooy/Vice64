#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <mutex>
#include <string>

namespace v64 {

// Lightweight Win32 per-pixel-alpha click-through HUD overlay toggled via F4 (key_help).
// Zero D3D12/DLSS/FrameGen interference, works even before pressing F3, and shows live
// AZERTY/QWERTY keybindings, controller controls, active mod state, and auto-update status.
class ControlsOverlay {
public:
    void start();
    void shutdown();

    void toggleVisible();
    bool isVisible() const noexcept { return visible_.load(std::memory_order_relaxed); }

    // Called from game tick (~30-60 Hz); zero-cost when state is unchanged.
    void syncState(HWND gameHwnd, bool gameFocused, bool modActive, bool usePeach,
                   const std::string& updateStatus);

private:
    static DWORD WINAPI threadEntry(LPVOID param);
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    void runLoop();
    void redrawAndPosition();
    uint64_t computeStateHash() const;

    std::atomic<bool> visible_{false};
    std::atomic<bool> running_{false};
    std::atomic<bool> wantStop_{false};

    mutable std::mutex stateLock_;
    HWND gameHwnd_ = nullptr;
    bool gameFocused_ = false;
    bool modActive_ = false;
    bool usePeach_ = false;
    std::string updateStatus_ = "Auto-update: ready";

    HANDLE thread_ = nullptr;
    HWND hwnd_ = nullptr;
    uint64_t lastRenderHash_ = 0;
    RECT lastGameRect_{};
    bool lastShown_ = false;
};

} // namespace v64
