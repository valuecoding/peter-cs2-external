#include "mouse_gate.hpp"

#include "debug.hpp"

MouseGate::~MouseGate() {
    stop();
}

bool MouseGate::sendButton(DWORD flags) {
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = flags;
    input.mi.dwExtraInfo = marker;
    return SendInput(1, &input, sizeof(input)) == 1;
}

bool MouseGate::sendTrackedUp() {
    ignoreUp_ = true;
    const bool sent = sendButton(MOUSEEVENTF_LEFTUP);
    if (!sent) {
        ignoreUp_ = false;
    }
    return sent;
}

bool MouseGate::start(DWORD gamePid) {
    if (hook_) {
        return true;
    }
    gamePid_ = gamePid;
    instance_ = this;
    hook_ = SetWindowsHookExW(WH_MOUSE_LL, hookProc, GetModuleHandleW(nullptr), 0);
    if (!hook_) {
        instance_ = nullptr;
        return false;
    }
    return true;
}

void MouseGate::stop() {
    armed_ = false;
    releaseForwarded();
    if (hook_) {
        UnhookWindowsHookEx(hook_);
        hook_ = nullptr;
    }
    instance_ = nullptr;
    pending_ = false;
    blocked_ = false;
    released_ = false;
    ignoreDown_ = false;
    ignoreUp_ = false;
}

void MouseGate::setArmed(bool armed) {
    armed_ = armed;
}

bool MouseGate::pending() const {
    return pending_.load();
}

bool MouseGate::released() const {
    return released_.load();
}

void MouseGate::serviceRelease() {
    if (forwarded_.load() && released_.load()) {
        releaseForwarded();
    }
}

void MouseGate::releaseForwarded() {
    if (forwarded_.exchange(false)) {
        const bool sent = sendTrackedUp();
        dbg::print("[click] released=%d\n", sent ? 1 : 0);
    }
    blocked_ = false;
    pending_ = false;
    released_ = false;
}

bool MouseGate::forwardDown(int moveX, int moveY, bool releaseAfter) {
    if (!blocked_.load()) {
        return false;
    }
    INPUT inputs[2]{};
    DWORD count = 0;
    if (moveX != 0 || moveY != 0) {
        inputs[count].type = INPUT_MOUSE;
        inputs[count].mi.dx = moveX;
        inputs[count].mi.dy = moveY;
        inputs[count].mi.dwFlags = MOUSEEVENTF_MOVE;
        ++count;
    }
    inputs[count].type = INPUT_MOUSE;
    inputs[count].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    inputs[count].mi.dwExtraInfo = marker;
    ++count;
    ignoreDown_ = true;
    const bool sent = SendInput(count, inputs, sizeof(INPUT)) == count;
    if (!sent) {
        ignoreDown_ = false;
        return false;
    }
    pending_ = false;
    forwarded_ = true;
    if (releaseAfter || released_.load()) {
        sendTrackedUp();
        forwarded_ = false;
        blocked_ = false;
        released_ = false;
    }
    return true;
}

LRESULT CALLBACK MouseGate::hookProc(int code, WPARAM wParam, LPARAM lParam) {
    MouseGate* self = instance_;
    if (code < 0 || !self || (wParam != WM_LBUTTONDOWN && wParam != WM_LBUTTONUP)) {
        return CallNextHookEx(nullptr, code, wParam, lParam);
    }
    if (wParam == WM_LBUTTONDOWN && self->ignoreDown_.exchange(false)) {
        return CallNextHookEx(nullptr, code, wParam, lParam);
    }
    if (wParam == WM_LBUTTONUP && self->ignoreUp_.exchange(false)) {
        return CallNextHookEx(nullptr, code, wParam, lParam);
    }
    const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
    if ((info->flags & LLMHF_INJECTED) != 0 || info->dwExtraInfo == marker) {
        return CallNextHookEx(nullptr, code, wParam, lParam);
    }
    if (wParam == WM_LBUTTONUP && self->blocked_.load()) {
        self->released_ = true;
        return 1;
    }
    if (wParam == WM_LBUTTONDOWN && self->armed_.load() && !self->blocked_.load()) {
        DWORD foregroundPid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &foregroundPid);
        if (foregroundPid == self->gamePid_) {
            self->pending_ = true;
            self->blocked_ = true;
            self->released_ = false;
            return 1;
        }
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}
