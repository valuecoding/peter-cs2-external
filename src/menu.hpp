#pragma once

#include "gfx.hpp"
#include "settings.hpp"

#include <windows.h>

#include <chrono>
#include <string>

class Menu {
public:
    Menu() = default;
    ~Menu();
    Menu(const Menu&) = delete;
    Menu& operator=(const Menu&) = delete;

    bool create(HINSTANCE instance, CheatSettings& settings);
    void destroy();
    void setGameWindow(HWND gameWindow);
    void setAnchor(int x, int y, int width, int height);
    void setVisible(bool visible, bool focusGame = true);
    void toggle();
    void raiseTopmost();
    bool isVisible() const;
    void pumpMessages();
    void tick();
    bool takeRecalibrateRequest();
    void setStatus(bool calibrated, int targets);
    bool isCreated() const;
    HWND handle() const { return window_; }

private:
    static LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

    void render();
    int hitTest(int x, int y) const;
    void onMouseDown(int x, int y);
    void onMouseMove(int x, int y);
    void onMouseUp(int x, int y);
    void toggleRow(int row);
    void setSliderFromX(int row, int x);
    void resetAnimations();

    HWND window_ = nullptr;
    HWND gameWindow_ = nullptr;
    CheatSettings* settings_ = nullptr;
    gfx::Canvas canvas_;
    RECT anchor_ = {};
    bool anchorSet_ = false;
    bool hotkeyRegistered_ = false;
    int tab_ = 1;
    int hoverId_ = 0;
    int dragSlider_ = -1;
    bool dirty_ = true;
    bool trackingMouse_ = false;
    bool recalibrateRequested_ = false;
    bool calibrated_ = false;
    int targets_ = 0;
    float aimAnim_[6] = {};
    float espAnim_[5] = {};
    std::chrono::steady_clock::time_point lastTick_ = std::chrono::steady_clock::now();
};
