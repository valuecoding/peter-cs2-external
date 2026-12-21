#include "menu.hpp"

#include "debug.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cmath>

namespace {

const wchar_t* kClassName = L"PeterMenuWindow";
const int kWidth = 620;
const int kHeight = 500;
const int kHotkeyId = 0x7e51;

const int kRowsTop = 156;
const int kRowHeight = 48;
const float kSliderLeft = 352.0f;
const float kSliderWidth = 168.0f;
const float kToggleX = 542.0f;

const Gdiplus::Color kTextMain = gfx::rgba(228, 230, 234);
const Gdiplus::Color kTextMuted = gfx::rgba(126, 132, 142);
const Gdiplus::Color kTextDim = gfx::rgba(88, 94, 104);
const Gdiplus::Color kAccent = gfx::rgba(236, 238, 242);
const Gdiplus::Color kAccentLight = gfx::rgba(255, 255, 255);
const Gdiplus::Color kPanel = gfx::rgba(9, 10, 12);
const Gdiplus::Color kPanelHi = gfx::rgba(17, 19, 22);
const Gdiplus::Color kBorder = gfx::rgba(48, 52, 60);
const Gdiplus::Color kLine = gfx::rgba(255, 255, 255, 20);

struct RowDef {
    const wchar_t* title;
    const wchar_t* description;
};

const RowDef kAimbotRows[6] = {
    {L"Enable Aimbot", L"Master switch for the aim assist"},
    {L"Manual Fire (LMB)", L"No automatic firing. Aim follows your held LMB"},
    {L"Aim Head", L"Aim for the head instead of the chest"},
    {L"FOV", L"Aim zone around the crosshair in degrees"},
    {L"Smoothing", L"Higher is slower and smoother, 0 snaps"},
    {L"FOV Circle", L"Draw the aim zone on screen"},
};

const RowDef kEspRows[5] = {
    {L"Enable ESP", L"Master switch for the overlay"},
    {L"Boxes", L"2D boxes around every player"},
    {L"Player Names", L"Names above each box"},
    {L"Health Bars", L"Health bar on the left of each box"},
    {L"Show Teammates", L"Also show players of your own team"},
};

int rowTop(int row) {
    return kRowsTop + row * kRowHeight;
}

RECT closeRect() {
    return {566, 24, 598, 56};
}

RECT tabAimbotRect() {
    return {26, 102, 156, 138};
}

RECT tabEspRect() {
    return {166, 102, 270, 138};
}

RECT recalibrateRect() {
    return {492, 466, 598, 492};
}

bool contains(const RECT& rect, int x, int y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

void textAt(Gdiplus::Graphics& graphics, const std::wstring& text, const Gdiplus::Font& font,
            float x, float centerY, const Gdiplus::Color& color) {
    const Gdiplus::SizeF size = gfx::measureText(graphics, text, font);
    const Gdiplus::RectF area(x, centerY - size.Height * 0.5f, size.Width + 8.0f,
                              size.Height + 4.0f);
    gfx::drawText(graphics, text, font, area, color, Gdiplus::StringAlignmentNear,
                  Gdiplus::StringAlignmentNear);
}

void textRightAt(Gdiplus::Graphics& graphics, const std::wstring& text,
                 const Gdiplus::Font& font, float rightX, float centerY,
                 const Gdiplus::Color& color) {
    const Gdiplus::SizeF size = gfx::measureText(graphics, text, font);
    const Gdiplus::RectF area(rightX - size.Width, centerY - size.Height * 0.5f,
                              size.Width + 8.0f, size.Height + 4.0f);
    gfx::drawText(graphics, text, font, area, color, Gdiplus::StringAlignmentNear,
                  Gdiplus::StringAlignmentNear);
}

void textCentered(Gdiplus::Graphics& graphics, const std::wstring& text,
                  const Gdiplus::Font& font, const Gdiplus::RectF& rect,
                  const Gdiplus::Color& color) {
    gfx::drawText(graphics, text, font, rect, color, Gdiplus::StringAlignmentCenter,
                  Gdiplus::StringAlignmentCenter);
}

void drawToggle(Gdiplus::Graphics& graphics, float x, float y, float anim) {
    const float s = 22.0f;
    const float bx = x + 12.0f;
    const float by = y + 1.0f;
    Gdiplus::SolidBrush box(kPanelHi);
    graphics.FillRectangle(&box, bx, by, s, s);
    Gdiplus::Pen border(anim > 0.5f ? kAccent : kBorder, 1.0f);
    graphics.DrawRectangle(&border, bx, by, s, s);
    if (anim > 0.01f) {
        const int alpha = static_cast<int>(anim * 255.0f);
        Gdiplus::Pen check(gfx::rgba(236, 238, 242, alpha), 2.2f);
        check.SetStartCap(Gdiplus::LineCapRound);
        check.SetEndCap(Gdiplus::LineCapRound);
        graphics.DrawLine(&check, bx + 5.0f, by + 11.0f, bx + 9.0f, by + 15.5f);
        graphics.DrawLine(&check, bx + 9.0f, by + 15.5f, bx + 17.0f, by + 6.0f);
    }
}

void drawSlider(Gdiplus::Graphics& graphics, float top, float fraction, bool hovered) {
    const float ty = top + 21.0f;
    const Gdiplus::RectF track(kSliderLeft, ty, kSliderWidth, 6.0f);
    Gdiplus::SolidBrush trackBrush(gfx::rgba(26, 30, 37));
    graphics.FillRectangle(&trackBrush, track.X, track.Y, track.Width, track.Height);
    Gdiplus::Pen trackBorder(kBorder, 1.0f);
    graphics.DrawRectangle(&trackBorder, track.X, track.Y, track.Width, track.Height);

    const float fractionClamped = std::clamp(fraction, 0.0f, 1.0f);
    if (fractionClamped > 0.001f) {
        const float fillWidth = std::max(2.0f, kSliderWidth * fractionClamped);
        Gdiplus::SolidBrush fillBrush(kAccent);
        graphics.FillRectangle(&fillBrush, kSliderLeft, ty, fillWidth, 6.0f);
    }

    const float knobX = kSliderLeft + kSliderWidth * fractionClamped;
    Gdiplus::SolidBrush knob(hovered ? kAccentLight : kAccent);
    graphics.FillRectangle(&knob, knobX - 2.5f, ty - 5.0f, 5.0f, 16.0f);
}

void drawTab(Gdiplus::Graphics& graphics, const RECT& rect, const wchar_t* label, bool selected,
             bool hovered, bool crosshairIcon) {
    const Gdiplus::RectF box(static_cast<float>(rect.left), static_cast<float>(rect.top),
                             static_cast<float>(rect.right - rect.left),
                             static_cast<float>(rect.bottom - rect.top));
    if (selected) {
        Gdiplus::SolidBrush fill(kPanelHi);
        graphics.FillRectangle(&fill, box.X, box.Y, box.Width, box.Height);
        Gdiplus::Pen border(kBorder, 1.0f);
        graphics.DrawRectangle(&border, box.X, box.Y, box.Width, box.Height);
        Gdiplus::SolidBrush bar(kAccent);
        graphics.FillRectangle(&bar, box.X, box.Y + box.Height - 2.0f, box.Width, 2.0f);
    } else if (hovered) {
        Gdiplus::SolidBrush fill(gfx::rgba(255, 255, 255, 8));
        graphics.FillRectangle(&fill, box.X, box.Y, box.Width, box.Height);
    }

    const Gdiplus::Color iconColor =
        selected ? kAccent : (hovered ? kTextMain : kTextMuted);
    const float centerY = (rect.top + rect.bottom) * 0.5f;
    const float iconX = rect.left + 21.0f;
    Gdiplus::Pen iconPen(iconColor, 1.6f);
    if (crosshairIcon) {
        graphics.DrawEllipse(&iconPen, iconX - 5.0f, centerY - 5.0f, 10.0f, 10.0f);
        graphics.DrawLine(&iconPen, iconX - 8.0f, centerY, iconX - 3.0f, centerY);
        graphics.DrawLine(&iconPen, iconX + 3.0f, centerY, iconX + 8.0f, centerY);
        graphics.DrawLine(&iconPen, iconX, centerY - 8.0f, iconX, centerY - 3.0f);
        graphics.DrawLine(&iconPen, iconX, centerY + 3.0f, iconX, centerY + 8.0f);
    } else {
        graphics.DrawRectangle(&iconPen, iconX - 6.0f, centerY - 6.0f, 12.0f, 12.0f);
        Gdiplus::SolidBrush dot(iconColor);
        graphics.FillRectangle(&dot, iconX - 2.0f, centerY - 2.0f, 4.0f, 4.0f);
    }

    Gdiplus::Font* tabFont = gfx::monoFont(13, true);
    textAt(graphics, label, *tabFont, static_cast<float>(rect.left) + 39.0f, centerY,
           selected ? kTextMain : (hovered ? kTextMain : kTextMuted));
}

void drawClose(Gdiplus::Graphics& graphics, bool hovered) {
    const RECT rect = closeRect();
    const Gdiplus::RectF box(static_cast<float>(rect.left), static_cast<float>(rect.top),
                             static_cast<float>(rect.right - rect.left),
                             static_cast<float>(rect.bottom - rect.top));
    if (hovered) {
        Gdiplus::SolidBrush fill(gfx::rgba(224, 72, 88, 42));
        graphics.FillRectangle(&fill, box.X, box.Y, box.Width, box.Height);
        Gdiplus::Pen border(gfx::rgba(230, 96, 112), 1.0f);
        graphics.DrawRectangle(&border, box.X, box.Y, box.Width, box.Height);
    }
    Gdiplus::Pen pen(hovered ? gfx::rgba(240, 120, 134) : kTextMuted, 1.8f);
    graphics.DrawLine(&pen, 578.0f, 36.0f, 586.0f, 44.0f);
    graphics.DrawLine(&pen, 586.0f, 36.0f, 578.0f, 44.0f);
}

void drawKeyPill(Gdiplus::Graphics& graphics, const std::wstring& text, float x, float centerY,
                 const Gdiplus::Font& font) {
    const Gdiplus::SizeF size = gfx::measureText(graphics, text, font);
    const float width = size.Width + 16.0f;
    const Gdiplus::RectF box(x, centerY - 11.0f, width, 22.0f);
    Gdiplus::SolidBrush fill(kPanelHi);
    graphics.FillRectangle(&fill, box.X, box.Y, box.Width, box.Height);
    Gdiplus::Pen border(kBorder, 1.0f);
    graphics.DrawRectangle(&border, box.X, box.Y, box.Width, box.Height);
    textCentered(graphics, text, font, Gdiplus::RectF(box.X, box.Y, box.Width, box.Height),
                 kTextMain);
}

}

Menu::~Menu() {
    destroy();
}

bool Menu::create(HINSTANCE instance, CheatSettings& settings) {
    settings_ = &settings;
    calibrated_ = settings.calibrated;
    WNDCLASSEXW classEntry{};
    classEntry.cbSize = sizeof(classEntry);
    classEntry.lpfnWndProc = windowProc;
    classEntry.hInstance = instance;
    classEntry.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    classEntry.lpszClassName = kClassName;
    RegisterClassExW(&classEntry);

    window_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED, kClassName,
                              L"PETER", WS_POPUP, 0, 0, kWidth, kHeight, nullptr, nullptr,
                              instance, this);
    if (!window_) {
        return false;
    }
    SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    if (!canvas_.create(kWidth, kHeight)) {
        DestroyWindow(window_);
        window_ = nullptr;
        return false;
    }
    resetAnimations();

    lastTick_ = std::chrono::steady_clock::now();
    render();
    return true;
}

void Menu::destroy() {
    canvas_.destroy();
    if (window_) {
        UnregisterHotKey(window_, kHotkeyId);
        DestroyWindow(window_);
        window_ = nullptr;
    }
}

bool Menu::isCreated() const {
    return window_ != nullptr && IsWindow(window_);
}

void Menu::setGameWindow(HWND gameWindow) {
    gameWindow_ = gameWindow;
}

void Menu::setAnchor(int x, int y, int width, int height) {
    anchor_ = {x, y, x + width, y + height};
    anchorSet_ = true;
}

void Menu::resetAnimations() {
    if (!settings_) {
        return;
    }
    aimAnim_[0] = settings_->aimbotEnabled ? 1.0f : 0.0f;
    aimAnim_[1] = 1.0f;
    aimAnim_[2] = settings_->aimHead ? 1.0f : 0.0f;
    aimAnim_[5] = settings_->fovCircle ? 1.0f : 0.0f;
    espAnim_[0] = settings_->espEnabled ? 1.0f : 0.0f;
    espAnim_[1] = settings_->espBoxes ? 1.0f : 0.0f;
    espAnim_[2] = settings_->espNames ? 1.0f : 0.0f;
    espAnim_[3] = settings_->espHealth ? 1.0f : 0.0f;
    espAnim_[4] = settings_->espTeammates ? 1.0f : 0.0f;
}

void Menu::setVisible(bool visible, bool focusGame) {
    if (!window_) {
        return;
    }
    if (visible == isVisible()) {
        if (visible) {
            SetForegroundWindow(window_);
            dirty_ = true;
        }
        return;
    }
    if (visible) {
        const int areaX = anchorSet_ ? anchor_.left : 0;
        const int areaY = anchorSet_ ? anchor_.top : 0;
        const int areaW =
            anchorSet_ ? anchor_.right - anchor_.left : GetSystemMetrics(SM_CXSCREEN);
        const int areaH =
            anchorSet_ ? anchor_.bottom - anchor_.top : GetSystemMetrics(SM_CYSCREEN);
        const int posX = areaX + (areaW - kWidth) / 2;
        const int posY = areaY + (areaH - kHeight) / 2;
        resetAnimations();
        dragSlider_ = -1;
        hoverId_ = 0;
        SetWindowPos(window_, HWND_TOPMOST, posX, posY, kWidth, kHeight, SWP_NOACTIVATE);
        dirty_ = true;
        render();
        ShowWindow(window_, SW_SHOW);
        SetForegroundWindow(window_);
        SetFocus(window_);
        dbg::print("[menu] visible=1\n");
    } else {
        if (dragSlider_ >= 0) {
            ReleaseCapture();
            dragSlider_ = -1;
        }
        const bool ownedFocus = GetForegroundWindow() == window_;
        ShowWindow(window_, SW_HIDE);
        dbg::print("[menu] visible=0\n");
        if (focusGame && ownedFocus && gameWindow_ && IsWindow(gameWindow_) && !IsIconic(gameWindow_)) {
            SetForegroundWindow(gameWindow_);
        }
    }
}

void Menu::toggle() {
    setVisible(!isVisible());
}

void Menu::raiseTopmost() {
    if (window_ && isVisible()) {
        SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
}

bool Menu::isVisible() const {
    return window_ && IsWindowVisible(window_);
}

void Menu::pumpMessages() {
    const HWND foreground = GetForegroundWindow();
    const bool active = gameWindow_ && !IsIconic(gameWindow_) &&
                        (foreground == gameWindow_ || foreground == window_);
    if (active && !hotkeyRegistered_) {
        hotkeyRegistered_ = RegisterHotKey(window_, kHotkeyId, MOD_NOREPEAT, VK_INSERT) != 0;
    } else if (!active && hotkeyRegistered_) {
        UnregisterHotKey(window_, kHotkeyId);
        hotkeyRegistered_ = false;
    }
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

bool Menu::takeRecalibrateRequest() {
    const bool requested = recalibrateRequested_;
    recalibrateRequested_ = false;
    return requested;
}

void Menu::setStatus(bool calibrated, int targets) {
    if (calibrated_ != calibrated || targets_ != targets) {
        calibrated_ = calibrated;
        targets_ = targets;
        dirty_ = true;
    }
}

int Menu::hitTest(int x, int y) const {
    if (contains(closeRect(), x, y)) {
        return 1;
    }
    if (contains(tabAimbotRect(), x, y)) {
        return 2;
    }
    if (contains(tabEspRect(), x, y)) {
        return 3;
    }
    if (contains(recalibrateRect(), x, y)) {
        return 4;
    }
    if (y < 84) {
        return 6;
    }
    if (y >= kRowsTop && x >= 20 && x < kWidth - 20) {
        const int row = (y - kRowsTop) / kRowHeight;
        const int rowCount = tab_ == 0 ? 6 : 5;
        if (row >= 0 && row < rowCount) {
            return 100 + row;
        }
    }
    return 0;
}

void Menu::onMouseDown(int x, int y) {
    SetFocus(window_);
    const int id = hitTest(x, y);
    if (id == 1) {
        setVisible(false);
        return;
    }
    if (id == 2 || id == 3) {
        tab_ = id == 2 ? 0 : 1;
        hoverId_ = 0;
        dirty_ = true;
        return;
    }
    if (id == 4) {
        recalibrateRequested_ = false;
        dirty_ = true;
        return;
    }
    if (id == 6) {
        ReleaseCapture();
        SendMessageW(window_, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        dirty_ = true;
        return;
    }
    if (id >= 100) {
        const int row = id - 100;
        if (tab_ == 0 && (row == 3 || row == 4)) {
            if (x >= static_cast<int>(kSliderLeft) - 24) {
                dragSlider_ = row;
                SetCapture(window_);
                setSliderFromX(row, x);
                dirty_ = true;
            }
            return;
        }
        toggleRow(row);
    }
}

void Menu::onMouseMove(int x, int y) {
    if (dragSlider_ >= 0) {
        setSliderFromX(dragSlider_, x);
        dirty_ = true;
        return;
    }
    const int id = hitTest(x, y);
    if (id != hoverId_) {
        hoverId_ = id;
        dirty_ = true;
    }
}

void Menu::onMouseUp(int x, int y) {
    (void)x;
    (void)y;
    if (dragSlider_ >= 0) {
        dragSlider_ = -1;
        ReleaseCapture();
        if (settings_) {
            config::save(*settings_);
        }
        dirty_ = true;
    }
}

void Menu::toggleRow(int row) {
    if (!settings_) {
        return;
    }
    if (tab_ == 0) {
        switch (row) {
            case 0:
                settings_->aimbotEnabled = !settings_->aimbotEnabled;
                break;
            case 1:
                break;
            case 2:
                settings_->aimHead = !settings_->aimHead;
                break;
            case 5:
                settings_->fovCircle = !settings_->fovCircle;
                break;
            default:
                return;
        }
    } else {
        switch (row) {
            case 0:
                settings_->espEnabled = !settings_->espEnabled;
                break;
            case 1:
                settings_->espBoxes = !settings_->espBoxes;
                break;
            case 2:
                settings_->espNames = !settings_->espNames;
                break;
            case 3:
                settings_->espHealth = !settings_->espHealth;
                break;
            case 4:
                settings_->espTeammates = !settings_->espTeammates;
                break;
            default:
                return;
        }
    }
    config::save(*settings_);
    dirty_ = true;
    dbg::print("[menu] toggled tab=%d row=%d\n", tab_, row);
}

void Menu::setSliderFromX(int row, int x) {
    if (!settings_) {
        return;
    }
    float fraction = (static_cast<float>(x) - kSliderLeft) / kSliderWidth;
    fraction = std::clamp(fraction, 0.0f, 1.0f);
    if (row == 3) {
        settings_->fovDeg = std::clamp(1 + static_cast<int>(fraction * 44.0f + 0.5f), 1, 45);
    } else if (row == 4) {
        settings_->smoothing = std::clamp(static_cast<int>(fraction * 100.0f + 0.5f), 0, 100);
    }
}

void Menu::tick() {
    if (!window_ || !isVisible()) {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - lastTick_).count();
    lastTick_ = now;
    dt = std::clamp(dt, 0.0005f, 0.05f);
    const float factor = 1.0f - std::exp(-dt / 0.045f);

    auto approach = [factor](float& anim, bool target) {
        const float goal = target ? 1.0f : 0.0f;
        if (std::fabs(anim - goal) > 0.0005f) {
            anim += (goal - anim) * factor;
            if (std::fabs(anim - goal) < 0.002f) {
                anim = goal;
            }
            return true;
        }
        return false;
    };

    bool changed = false;
    if (settings_) {
        changed |= approach(aimAnim_[0], settings_->aimbotEnabled);
        changed |= approach(aimAnim_[1], true);
        changed |= approach(aimAnim_[2], settings_->aimHead);
        changed |= approach(aimAnim_[5], settings_->fovCircle);
        changed |= approach(espAnim_[0], settings_->espEnabled);
        changed |= approach(espAnim_[1], settings_->espBoxes);
        changed |= approach(espAnim_[2], settings_->espNames);
        changed |= approach(espAnim_[3], settings_->espHealth);
        changed |= approach(espAnim_[4], settings_->espTeammates);
    }
    if (changed) {
        dirty_ = true;
    }
    if (dirty_) {
        render();
        dirty_ = false;
    }
}

void Menu::render() {
    if (!window_ || !canvas_.dc()) {
        return;
    }
    canvas_.clear();
    Gdiplus::Graphics& g = canvas_.graphics();

    Gdiplus::SolidBrush panelFill(kPanel);
    g.FillRectangle(&panelFill, 0, 0, kWidth, kHeight);
    Gdiplus::SolidBrush headerFill(kPanelHi);
    g.FillRectangle(&headerFill, 1, 1, kWidth - 2, 84);
    Gdiplus::SolidBrush accentTop(kAccent);
    g.FillRectangle(&accentTop, 0, 0, kWidth, 2);
    Gdiplus::Pen frameBorder(kBorder, 1.0f);
    g.DrawRectangle(&frameBorder, 0, 0, kWidth - 1, kHeight - 1);

    Gdiplus::Font* logoFont = gfx::monoFont(22, true);
    textAt(g, L">_", *logoFont, 24.0f, 43.0f, kAccent);

    Gdiplus::Font* titleFont = gfx::monoFont(20, true);
    textAt(g, L"peter.exe", *titleFont, 56.0f, 37.0f, kTextMain);
    Gdiplus::Font* subtitleFont = gfx::monoFont(11, false);
    textAt(g, L"[cs2-external] [insecure]", *subtitleFont, 57.0f, 59.0f, kTextMuted);
    {
        const Gdiplus::SizeF subtitleSize =
            gfx::measureText(g, L"[cs2-external] [insecure]", *subtitleFont);
        Gdiplus::Font* verFont = gfx::monoFont(11, true);
        textAt(g, L"v0.5", *verFont, 57.0f + subtitleSize.Width + 10.0f, 58.0f, kAccent);
    }

    {
        Gdiplus::Font* tgtFont = gfx::monoFont(11, true);
        const std::wstring tgtText =
            L"TARGETS: " + (targets_ > 0 ? std::to_wstring(targets_) : std::wstring(L"0"));
        textRightAt(g, tgtText, *tgtFont, 552.0f, 40.0f, targets_ > 0 ? kAccent : kTextDim);
    }

    drawClose(g, hoverId_ == 1);

    Gdiplus::Pen divider(kLine, 1.0f);
    g.DrawLine(&divider, 1.0f, 84.0f, static_cast<float>(kWidth) - 1.0f, 84.0f);

    drawTab(g, tabAimbotRect(), L"AIMBOT", tab_ == 0, hoverId_ == 2, true);
    drawTab(g, tabEspRect(), L"ESP", tab_ == 1, hoverId_ == 3, false);

    const RowDef* rows = tab_ == 0 ? kAimbotRows : kEspRows;
    const int rowCount = tab_ == 0 ? 6 : 5;
    Gdiplus::Font* rowTitleFont = gfx::monoFont(15, true);
    Gdiplus::Font* rowDescFont = gfx::monoFont(12, false);
    Gdiplus::Font* valueFont = gfx::monoFont(14, true);

    for (int i = 0; i < rowCount; ++i) {
        const int top = rowTop(i);
        const bool rowHovered = hoverId_ == 100 + i;
        if (rowHovered) {
            Gdiplus::SolidBrush hoverFill(kPanelHi);
            g.FillRectangle(&hoverFill, 1.0f, static_cast<float>(top), static_cast<float>(kWidth) - 2.0f,
                            44.0f);
            Gdiplus::SolidBrush accentBar(kAccent);
            g.FillRectangle(&accentBar, 1.0f, static_cast<float>(top), 2.0f, 44.0f);
        }
        textAt(g, rows[i].title, *rowTitleFont, 36.0f, static_cast<float>(top) + 15.0f, kTextMain);
        textAt(g, rows[i].description, *rowDescFont, 36.0f, static_cast<float>(top) + 33.0f,
               kTextMuted);

        if (tab_ == 0) {
            if (i == 0) {
                drawToggle(g, kToggleX, static_cast<float>(top) + 10.0f, aimAnim_[0]);
            } else if (i == 1) {
                drawToggle(g, kToggleX, static_cast<float>(top) + 10.0f, aimAnim_[1]);
            } else if (i == 2) {
                drawToggle(g, kToggleX, static_cast<float>(top) + 10.0f, aimAnim_[2]);
            } else if (i == 5) {
                drawToggle(g, kToggleX, static_cast<float>(top) + 10.0f, aimAnim_[5]);
            } else if (i == 3) {
                const float fraction = (static_cast<float>(settings_->fovDeg) - 1.0f) / 44.0f;
                drawSlider(g, static_cast<float>(top), fraction, rowHovered);
                textRightAt(g, std::to_wstring(settings_->fovDeg) + L"\u00B0", *valueFont, 588.0f,
                            static_cast<float>(top) + 24.0f, kAccentLight);
            } else if (i == 4) {
                const float fraction = static_cast<float>(settings_->smoothing) / 100.0f;
                drawSlider(g, static_cast<float>(top), fraction, rowHovered);
                textRightAt(g, std::to_wstring(settings_->smoothing), *valueFont, 588.0f,
                            static_cast<float>(top) + 24.0f, kAccentLight);
            }
        } else {
            drawToggle(g, kToggleX, static_cast<float>(top) + 10.0f, espAnim_[i]);
        }
    }

    g.DrawLine(&divider, 1.0f, 456.0f, static_cast<float>(kWidth) - 1.0f, 456.0f);

    Gdiplus::Font* keyFont = gfx::monoFont(11, true);
    drawKeyPill(g, L"INSERT", 26.0f, 479.0f, *keyFont);
    textAt(g, L"MENU", *keyFont, 104.0f, 487.0f, kTextMuted);
    drawKeyPill(g, L"F12", 166.0f, 479.0f, *keyFont);
    textAt(g, L"EXIT", *keyFont, 218.0f, 487.0f, kTextMuted);

    Gdiplus::SolidBrush statusDot(calibrated_ ? kAccent : gfx::rgba(250, 190, 70));
    g.FillRectangle(&statusDot, 356.0f, 476.0f, 7.0f, 7.0f);
    textAt(g, calibrated_ ? L"CALIBRATED" : L"NOT CALIBRATED", *keyFont, 370.0f, 479.0f,
           calibrated_ ? kTextMuted : gfx::rgba(250, 190, 70));

    const RECT recalRect = recalibrateRect();
    const Gdiplus::RectF recalBox(static_cast<float>(recalRect.left),
                                  static_cast<float>(recalRect.top),
                                  static_cast<float>(recalRect.right - recalRect.left),
                                  static_cast<float>(recalRect.bottom - recalRect.top));
    const bool recalHovered = hoverId_ == 4;
    Gdiplus::SolidBrush recalFill(recalHovered ? gfx::rgba(78, 212, 140, 28) : kPanelHi);
    g.FillRectangle(&recalFill, recalBox.X, recalBox.Y, recalBox.Width, recalBox.Height);
    Gdiplus::Pen recalBorder(recalHovered ? kAccent : kBorder, 1.0f);
    g.DrawRectangle(&recalBorder, recalBox.X, recalBox.Y, recalBox.Width, recalBox.Height);
    textCentered(g, L"RECALIBRATE", *keyFont,
                 Gdiplus::RectF(recalBox.X, recalBox.Y, recalBox.Width, recalBox.Height),
                 recalHovered ? kAccentLight : kTextMuted);

    gfx::updateLayeredWindow(window_, canvas_);
}

LRESULT CALLBACK Menu::windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    Menu* self = reinterpret_cast<Menu*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        CREATESTRUCTW* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<Menu*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self) {
        return self->handleMessage(hwnd, message, wParam, lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT Menu::handleMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_LBUTTONDOWN:
            onMouseDown(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_MOUSEMOVE: {
            if (!trackingMouse_) {
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&track);
                trackingMouse_ = true;
            }
            onMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        }
        case WM_MOUSELEAVE:
            trackingMouse_ = false;
            if (dragSlider_ < 0 && hoverId_ != 0) {
                hoverId_ = 0;
                dirty_ = true;
            }
            return 0;
        case WM_LBUTTONUP:
            onMouseUp(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_CAPTURECHANGED:
            if (reinterpret_cast<HWND>(lParam) != hwnd && dragSlider_ >= 0) {
                dragSlider_ = -1;
                if (settings_) {
                    config::save(*settings_);
                }
                dirty_ = true;
            }
            return 0;
        case WM_MOVE:
            dirty_ = true;
            return 0;
        case WM_SETCURSOR: {
            LPCWSTR cursor = IDC_ARROW;
            if (dragSlider_ >= 0) {
                cursor = IDC_SIZEWE;
            } else if (hoverId_ == 1 || hoverId_ == 2 || hoverId_ == 3 || hoverId_ == 4
                       || (hoverId_ >= 100
                           && (tab_ == 1 || hoverId_ - 100 == 0 || hoverId_ - 100 == 1
                               || hoverId_ - 100 == 2 || hoverId_ - 100 == 3
                               || hoverId_ - 100 == 4 || hoverId_ - 100 == 5))) {
                cursor = IDC_HAND;
            }
            SetCursor(LoadCursorW(nullptr, cursor));
            return TRUE;
        }
        case WM_HOTKEY:
            if (wParam == kHotkeyId && gameWindow_ && !IsIconic(gameWindow_) && (GetForegroundWindow() == gameWindow_ || GetForegroundWindow() == window_)) {
                toggle();
            }
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                setVisible(false);
            }
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT paint{};
            BeginPaint(hwnd, &paint);
            EndPaint(hwnd, &paint);
            return 0;
        }
        case WM_DESTROY:
            window_ = nullptr;
            return 0;
        default:
            return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}
