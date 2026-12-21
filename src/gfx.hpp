#pragma once

#include <windows.h>
#include <gdiplus.h>

#include <cstdint>
#include <memory>
#include <string>

namespace gfx {

bool startup();
void shutdown();

struct Canvas {
    Canvas() = default;
    ~Canvas();
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;

    bool create(int width, int height);
    void destroy();
    void clear();
    void flush();
    int width() const { return width_; }
    int height() const { return height_; }
    HDC dc() const { return dc_; }
    Gdiplus::Graphics& graphics() { return *graphics_; }

private:
    int width_ = 0;
    int height_ = 0;
    HDC dc_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ oldBitmap_ = nullptr;
    void* bits_ = nullptr;
    std::unique_ptr<Gdiplus::Bitmap> surface_;
    std::unique_ptr<Gdiplus::Graphics> graphics_;
};

inline Gdiplus::Color rgba(int r, int g, int b, int a = 255) {
    return Gdiplus::Color(static_cast<BYTE>(a), static_cast<BYTE>(r), static_cast<BYTE>(g),
                          static_cast<BYTE>(b));
}

bool updateLayeredWindow(HWND window, Canvas& canvas);

Gdiplus::Font* font(int sizePx, bool bold);
Gdiplus::Font* monoFont(int sizePx, bool bold);
Gdiplus::SizeF measureText(Gdiplus::Graphics& graphics, const std::wstring& text,
                           const Gdiplus::Font& font);
void drawText(Gdiplus::Graphics& graphics, const std::wstring& text, const Gdiplus::Font& font,
              const Gdiplus::RectF& area, const Gdiplus::Color& color,
              Gdiplus::StringAlignment horizontal = Gdiplus::StringAlignmentNear,
              Gdiplus::StringAlignment vertical = Gdiplus::StringAlignmentNear);
void drawTextShadowed(Gdiplus::Graphics& graphics, const std::wstring& text,
                      const Gdiplus::Font& font, const Gdiplus::RectF& area,
                      const Gdiplus::Color& color,
                      Gdiplus::StringAlignment horizontal = Gdiplus::StringAlignmentNear);

void addRoundRect(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect, float radius);
void fillRoundRect(Gdiplus::Graphics& graphics, const Gdiplus::RectF& rect, float radius,
                   const Gdiplus::Brush& brush);
void strokeRoundRect(Gdiplus::Graphics& graphics, const Gdiplus::RectF& rect, float radius,
                     const Gdiplus::Pen& pen);

}
