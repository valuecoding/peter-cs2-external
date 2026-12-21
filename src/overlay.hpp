#pragma once

#include <memory>

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

struct EspBox {
    float left = 0.0f;
    float top = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    int team = 0;
    int health = 0;
    std::uint32_t nameHash = 0;
    std::wstring name;
};

struct OverlayFrame {
    std::vector<EspBox> boxes;
    bool espEnabled = true;
    bool showTeammates = true;
    bool boxesOn = true;
    bool namesOn = true;
    bool healthOn = true;
    int localTeam = 0;
    bool fovCircle = false;
    float fovCenterX = 0.0f;
    float fovCenterY = 0.0f;
    float fovRadius = 0.0f;
};

class Overlay {
public:
    Overlay();
    ~Overlay();
    Overlay(const Overlay&) = delete;
    Overlay& operator=(const Overlay&) = delete;

    bool create(HINSTANCE instance, int x, int y, int width, int height);
    void destroy();
    bool setBounds(const RECT& bounds);
    void render(const OverlayFrame& frame, HWND target);
    void setVisible(bool visible);

    bool isVisible() const { return visible_; }
    bool isCreated() const;
    HWND handle() const { return window_; }

private:
    static LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    struct Graphics;
    std::unique_ptr<Graphics> graphics_;

    HWND window_ = nullptr;
    int x_ = 0;
    int y_ = 0;
    int width_ = 0;
    int height_ = 0;

    bool visible_ = false;
    bool hasFrame_ = false;
    std::uint64_t lastHash_ = 0;
};
