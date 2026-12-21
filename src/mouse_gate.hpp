#pragma once

#include <windows.h>

#include <atomic>

class MouseGate {
public:
    ~MouseGate();

    bool start(DWORD gamePid);
    void stop();
    void setArmed(bool armed);
    bool pending() const;
    bool released() const;
    bool forwardDown(int moveX, int moveY, bool releaseAfter);
    void releaseForwarded();
    void serviceRelease();

private:
    static LRESULT CALLBACK hookProc(int code, WPARAM wParam, LPARAM lParam);
    static bool sendButton(DWORD flags);
    bool sendTrackedUp();

    inline static MouseGate* instance_ = nullptr;
    inline static constexpr ULONG_PTR marker = 0x50455452;

    HHOOK hook_ = nullptr;
    DWORD gamePid_ = 0;
    std::atomic<bool> armed_{false};
    std::atomic<bool> pending_{false};
    std::atomic<bool> blocked_{false};
    std::atomic<bool> released_{false};
    std::atomic<bool> forwarded_{false};
    std::atomic<bool> ignoreDown_{false};
    std::atomic<bool> ignoreUp_{false};
};
