#include "gfx.hpp"

#include <algorithm>
#include <map>

namespace {

ULONG_PTR gdiplusToken = 0;
bool gdiplusReady = false;
std::map<int, std::unique_ptr<Gdiplus::Font>> fontCache;
std::map<int, std::unique_ptr<Gdiplus::Font>> monoCache;

Gdiplus::StringFormat* alignFormat(Gdiplus::StringAlignment horizontal,
                                   Gdiplus::StringAlignment vertical) {
    static std::unique_ptr<Gdiplus::StringFormat> formats[3][3];
    auto& slot = formats[static_cast<int>(horizontal)][static_cast<int>(vertical)];
    if (!slot) {
        slot = std::make_unique<Gdiplus::StringFormat>();
        slot->SetAlignment(horizontal);
        slot->SetLineAlignment(vertical);
        slot->SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsNoClip);
        slot->SetTrimming(Gdiplus::StringTrimmingNone);
        slot->SetHotkeyPrefix(Gdiplus::HotkeyPrefixNone);
    }
    return slot.get();
}

}

namespace gfx {

bool startup() {
    if (gdiplusReady) {
        return true;
    }
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&gdiplusToken, &input, nullptr) != Gdiplus::Ok) {
        return false;
    }
    gdiplusReady = true;
    return true;
}

void shutdown() {
    fontCache.clear();
    monoCache.clear();
    if (gdiplusReady) {
        Gdiplus::GdiplusShutdown(gdiplusToken);
        gdiplusReady = false;
    }
}

Canvas::~Canvas() {
    destroy();
}

bool Canvas::create(int width, int height) {
    destroy();
    if (width <= 0 || height <= 0) {
        return false;
    }
    width_ = width;
    height_ = height;
    HDC screen = GetDC(nullptr);
    dc_ = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);
    if (!dc_) {
        destroy();
        return false;
    }
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width_;
    info.bmiHeader.biHeight = -height_;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    bitmap_ = CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap_ || !bits) {
        destroy();
        return false;
    }
    bits_ = bits;
    oldBitmap_ = SelectObject(dc_, bitmap_);
    surface_ = std::make_unique<Gdiplus::Bitmap>(width_, height_, width_ * 4,
                                                 PixelFormat32bppPARGB,
                                                 static_cast<BYTE*>(bits_));
    if (surface_->GetLastStatus() != Gdiplus::Ok) {
        destroy();
        return false;
    }
    graphics_ = std::make_unique<Gdiplus::Graphics>(surface_.get());
    graphics_->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics_->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    graphics_->SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    graphics_->SetCompositingQuality(Gdiplus::CompositingQualityHighQuality);
    graphics_->SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    clear();
    return true;
}

void Canvas::destroy() {
    graphics_.reset();
    surface_.reset();
    if (dc_ && oldBitmap_) {
        SelectObject(dc_, oldBitmap_);
    }
    if (bitmap_) {
        DeleteObject(bitmap_);
    }
    if (dc_) {
        DeleteDC(dc_);
    }
    dc_ = nullptr;
    bitmap_ = nullptr;
    oldBitmap_ = nullptr;
    bits_ = nullptr;
    width_ = 0;
    height_ = 0;
}

void Canvas::clear() {
    if (!graphics_) {
        return;
    }
    graphics_->Clear(Gdiplus::Color(0, 0, 0, 0));
}

void Canvas::flush() {
    if (graphics_) {
        graphics_->Flush(Gdiplus::FlushIntentionSync);
    }
}

bool updateLayeredWindow(HWND window, Canvas& canvas) {
    if (!window || !canvas.dc()) {
        return false;
    }
    RECT rect{};
    GetWindowRect(window, &rect);
    POINT destination{rect.left, rect.top};
    POINT source{0, 0};
    SIZE size{canvas.width(), canvas.height()};
    BLENDFUNCTION blend{};
    blend.BlendOp = AC_SRC_OVER;
    blend.BlendFlags = 0;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;
    canvas.flush();
    return UpdateLayeredWindow(window, nullptr, &destination, &size, canvas.dc(), &source, 0,
                               &blend, ULW_ALPHA) != FALSE;
}

Gdiplus::Font* font(int sizePx, bool bold) {
    const int key = sizePx * 2 + (bold ? 1 : 0);
    auto found = fontCache.find(key);
    if (found != fontCache.end()) {
        return found->second.get();
    }
    auto created = std::make_unique<Gdiplus::Font>(
        L"Segoe UI", static_cast<Gdiplus::REAL>(sizePx),
        bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    if (created->GetLastStatus() != Gdiplus::Ok) {
        created = std::make_unique<Gdiplus::Font>(
            L"Arial", static_cast<Gdiplus::REAL>(sizePx),
            bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    }
    Gdiplus::Font* raw = created.get();
    fontCache.emplace(key, std::move(created));
    return raw;
}

Gdiplus::Font* monoFont(int sizePx, bool bold) {
    const int key = sizePx * 2 + (bold ? 1 : 0);
    auto found = monoCache.find(key);
    if (found != monoCache.end()) {
        return found->second.get();
    }
    auto created = std::make_unique<Gdiplus::Font>(
        L"Consolas", static_cast<Gdiplus::REAL>(sizePx),
        bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    if (created->GetLastStatus() != Gdiplus::Ok) {
        created = std::make_unique<Gdiplus::Font>(
            L"Courier New", static_cast<Gdiplus::REAL>(sizePx),
            bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    }
    Gdiplus::Font* raw = created.get();
    monoCache.emplace(key, std::move(created));
    return raw;
}

Gdiplus::SizeF measureText(Gdiplus::Graphics& graphics, const std::wstring& text,
                           const Gdiplus::Font& textFont) {
    Gdiplus::RectF layout(0.0f, 0.0f, 4000.0f, 200.0f);
    Gdiplus::RectF bound;
    Gdiplus::StringFormat* format = alignFormat(Gdiplus::StringAlignmentNear,
                                                Gdiplus::StringAlignmentNear);
    graphics.MeasureString(text.c_str(), static_cast<int>(text.size()), &textFont, layout, format,
                           &bound);
    return Gdiplus::SizeF(bound.Width, bound.Height);
}

void drawText(Gdiplus::Graphics& graphics, const std::wstring& text,
              const Gdiplus::Font& textFont, const Gdiplus::RectF& area,
              const Gdiplus::Color& color, Gdiplus::StringAlignment horizontal,
              Gdiplus::StringAlignment vertical) {
    Gdiplus::SolidBrush brush(color);
    Gdiplus::StringFormat* format = alignFormat(horizontal, vertical);
    Gdiplus::RectF layout = area;
    layout.Inflate(4.0f, 0.0f);
    graphics.DrawString(text.c_str(), static_cast<int>(text.size()), &textFont, layout, format,
                        &brush);
}

void drawTextShadowed(Gdiplus::Graphics& graphics, const std::wstring& text,
                      const Gdiplus::Font& textFont, const Gdiplus::RectF& area,
                      const Gdiplus::Color& color, Gdiplus::StringAlignment horizontal) {
    Gdiplus::SolidBrush shadow(Gdiplus::Color(210, 0, 0, 0));
    Gdiplus::StringFormat* format = alignFormat(horizontal, Gdiplus::StringAlignmentNear);
    const float offsets[5][2] = {{1.2f, 1.2f}, {-1.2f, 1.2f}, {1.2f, -1.2f}, {-1.2f, -1.2f},
                                 {0.0f, 1.6f}};
    for (const auto& offset : offsets) {
        Gdiplus::RectF shifted(area.X + offset[0], area.Y + offset[1], area.Width, area.Height);
        graphics.DrawString(text.c_str(), static_cast<int>(text.size()), &textFont, shifted,
                            format, &shadow);
    }
    Gdiplus::SolidBrush brush(color);
    graphics.DrawString(text.c_str(), static_cast<int>(text.size()), &textFont, area, format,
                        &brush);
}

void addRoundRect(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect, float radius) {
    const float maxRadius = std::min(rect.Width, rect.Height) * 0.5f;
    const float r = std::max(0.0f, std::min(radius, maxRadius));
    if (r <= 0.01f) {
        path.AddRectangle(rect);
        return;
    }
    const float d = r * 2.0f;
    path.AddArc(rect.X, rect.Y, d, d, 180.0f, 90.0f);
    path.AddArc(rect.X + rect.Width - d, rect.Y, d, d, 270.0f, 90.0f);
    path.AddArc(rect.X + rect.Width - d, rect.Y + rect.Height - d, d, d, 0.0f, 90.0f);
    path.AddArc(rect.X, rect.Y + rect.Height - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void fillRoundRect(Gdiplus::Graphics& graphics, const Gdiplus::RectF& rect, float radius,
                   const Gdiplus::Brush& brush) {
    Gdiplus::GraphicsPath path;
    addRoundRect(path, rect, radius);
    graphics.FillPath(&brush, &path);
}

void strokeRoundRect(Gdiplus::Graphics& graphics, const Gdiplus::RectF& rect, float radius,
                     const Gdiplus::Pen& pen) {
    Gdiplus::GraphicsPath path;
    addRoundRect(path, rect, radius);
    graphics.DrawPath(&pen, &path);
}

}
