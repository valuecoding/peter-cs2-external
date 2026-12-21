#include "overlay.hpp"
#include "debug.hpp"
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#include <d2d1.h>
#include <dwrite.h>
#include <algorithm>
#include <bit>
#include <cmath>

void mix(std::uint64_t& hash, std::uint64_t value) {
    hash ^= value + 0x9e3779b97f4a7c15ull + (hash << 6) + (hash >> 2);
}

void mixFloat(std::uint64_t& hash, float value) {
    mix(hash, std::bit_cast<std::uint32_t>(value));
}

std::uint64_t frameHash(const OverlayFrame& frame) {
    std::uint64_t hash = 14695981039346656037ull;
    auto flag = [&hash](bool value) { mix(hash, value ? 1ull : 0ull); };
    flag(frame.espEnabled);
    flag(frame.showTeammates);
    flag(frame.boxesOn);
    flag(frame.namesOn);
    flag(frame.healthOn);
    mix(hash, static_cast<std::uint64_t>(frame.localTeam + 16));
    flag(frame.fovCircle);
    mixFloat(hash, frame.fovCenterX);
    mixFloat(hash, frame.fovCenterY);
    mixFloat(hash, frame.fovRadius);
    mix(hash, frame.boxes.size());
    for (const EspBox& box : frame.boxes) {
        mixFloat(hash, box.left);
        mixFloat(hash, box.top);
        mixFloat(hash, box.width);
        mixFloat(hash, box.height);
        mix(hash, static_cast<std::uint64_t>(box.team + 8));
        mix(hash, static_cast<std::uint64_t>(box.health + 8));
        mix(hash, box.nameHash);
    }
    return hash;
}


template<class T> void release(T*& p) { if (p) { p->Release(); p = nullptr; } }

struct Overlay::Graphics {
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    IDXGISwapChain1* swap = nullptr;
    IDCompositionDevice* composition = nullptr;
    IDCompositionTarget* target = nullptr;
    IDCompositionVisual* visual = nullptr;
    ID2D1Factory* factory = nullptr;
    ID2D1RenderTarget* render = nullptr;
    ID2D1SolidColorBrush* brush = nullptr;
    IDWriteFactory* write = nullptr;
    IDWriteTextFormat* font = nullptr;
    ~Graphics() {
        release(font); release(write); release(brush); release(render); release(factory);
        release(visual); release(target); release(composition); release(swap); release(context); release(device);
    }
    bool init(HWND window, int w, int h) {
        IDXGIDevice* dxgi = nullptr;
        IDXGIAdapter* adapter = nullptr;
        IDXGIFactory2* dxgiFactory = nullptr;
        IDXGISurface* surface = nullptr;
        HRESULT hr = D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context);
        if (SUCCEEDED(hr)) hr = device->QueryInterface(__uuidof(IDXGIDevice),reinterpret_cast<void**>(&dxgi));
        if (SUCCEEDED(hr)) hr = dxgi->GetAdapter(&adapter);
        if (SUCCEEDED(hr)) hr = adapter->GetParent(__uuidof(IDXGIFactory2),reinterpret_cast<void**>(&dxgiFactory));
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width=w; desc.Height=h; desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count=1; desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount=2; desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode=DXGI_ALPHA_MODE_PREMULTIPLIED;
        if (SUCCEEDED(hr)) hr=dxgiFactory->CreateSwapChainForComposition(device,&desc,nullptr,&swap);
        if (SUCCEEDED(hr)) hr=DCompositionCreateDevice(dxgi,__uuidof(IDCompositionDevice),reinterpret_cast<void**>(&composition));
        if (SUCCEEDED(hr)) hr=composition->CreateTargetForHwnd(window,TRUE,&target);
        if (SUCCEEDED(hr)) hr=composition->CreateVisual(&visual);
        if (SUCCEEDED(hr)) hr=visual->SetContent(swap);
        if (SUCCEEDED(hr)) hr=target->SetRoot(visual);
        if (SUCCEEDED(hr)) hr=composition->Commit();
        if (SUCCEEDED(hr)) hr=D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,&factory);
        if (SUCCEEDED(hr)) hr=swap->GetBuffer(0,__uuidof(IDXGISurface),reinterpret_cast<void**>(&surface));
        D2D1_RENDER_TARGET_PROPERTIES prop=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.0f,96.0f);
        if (SUCCEEDED(hr)) hr=factory->CreateDxgiSurfaceRenderTarget(surface,&prop,&render);
        if (SUCCEEDED(hr)) hr=render->CreateSolidColorBrush(D2D1::ColorF(1,1,1,1),&brush);
        if (SUCCEEDED(hr)) hr=DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),reinterpret_cast<IUnknown**>(&write));
        if (SUCCEEDED(hr)) hr=write->CreateTextFormat(L"Segoe UI",nullptr,DWRITE_FONT_WEIGHT_BOLD,DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,13.0f,L"",&font);
        if (SUCCEEDED(hr)) hr=font->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        release(surface); release(dxgiFactory); release(adapter); release(dxgi);
        if (FAILED(hr)) dbg::print("[dx11] init failed 0x%08lx\n",static_cast<unsigned long>(hr));
        return SUCCEEDED(hr);
    }
    bool draw(const OverlayFrame& frame) {
        render->BeginDraw();
        render->Clear(D2D1::ColorF(0,0,0,0));
        if (frame.fovCircle && frame.fovRadius>2) {
            brush->SetColor(D2D1::ColorF(0.61f,0.53f,1.0f,0.75f));
            render->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(frame.fovCenterX,frame.fovCenterY),frame.fovRadius,frame.fovRadius),brush,1.5f);
        }
        if (frame.espEnabled) for (const EspBox& box:frame.boxes) {
            if (!frame.showTeammates && frame.localTeam!=0 && box.team==frame.localTeam) continue;
            const auto color=box.team==2 ? D2D1::ColorF(1.0f,0.65f,0.27f,0.94f) : D2D1::ColorF(0.34f,0.67f,1.0f,0.94f);
            if (frame.boxesOn) {
                brush->SetColor(D2D1::ColorF(0,0,0,0.6f));
                render->DrawRectangle(D2D1::RectF(box.left+1,box.top+1,box.left+box.width+1,box.top+box.height+1),brush,3.0f);
                brush->SetColor(color);
                render->DrawRectangle(D2D1::RectF(box.left,box.top,box.left+box.width,box.top+box.height),brush,1.6f);
            }
            if (frame.healthOn && box.health>0) {
                brush->SetColor(D2D1::ColorF(0,0,0,0.7f));
                render->FillRectangle(D2D1::RectF(box.left-8,box.top,box.left-3.5f,box.top+box.height),brush);
                float frac=std::clamp(box.health,0,100)/100.0f;
                brush->SetColor(box.health>60?D2D1::ColorF(0.28f,0.88f,0.52f,0.96f):box.health>30?D2D1::ColorF(1,0.80f,0.27f,0.96f):D2D1::ColorF(1,0.36f,0.36f,0.96f));
                render->FillRectangle(D2D1::RectF(box.left-8,box.top+box.height*(1-frac),box.left-3.5f,box.top+box.height),brush);
            }
            if (frame.namesOn && !box.name.empty()) {
                brush->SetColor(D2D1::ColorF(1,1,1,1));
                render->DrawText(box.name.c_str(),static_cast<UINT32>(box.name.size()),font,D2D1::RectF(box.left-100,box.top-20,box.left+box.width+100,box.top),brush);
            }
        }
        HRESULT hr=render->EndDraw();
        if(SUCCEEDED(hr)) hr=swap->Present(0,0);
        if(FAILED(hr)) dbg::print("[dx11] frame failed 0x%08lx\n",static_cast<unsigned long>(hr));
        return SUCCEEDED(hr);
    }
};

Overlay::Overlay() = default;
Overlay::~Overlay() { destroy(); }
bool Overlay::create(HINSTANCE instance,int x,int y,int width,int height) {
    x_=x; y_=y; width_=width; height_=height;
    WNDCLASSEXW wc{}; wc.cbSize=sizeof(wc); wc.lpfnWndProc=windowProc; wc.hInstance=instance;
    wc.lpszClassName=L"PeterDx11Overlay"; RegisterClassExW(&wc);
    window_=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|0x00200000L,wc.lpszClassName,L"Peter DX11",WS_POPUP,x,y,width,height,nullptr,nullptr,instance,this);
    if(!window_) return false;
    graphics_=std::make_unique<Graphics>();
    if(!graphics_->init(window_,width,height)) { destroy(); return false; }
    dbg::print("[dx11] initialized %dx%d\n",width,height);
    return true;
}
void Overlay::destroy() { graphics_.reset(); if(window_) { DestroyWindow(window_); window_=nullptr; } visible_=false; hasFrame_=false; }
bool Overlay::isCreated() const { return window_ && IsWindow(window_); }
void Overlay::setVisible(bool visible) {
    if(!window_ || visible==visible_) return;
    if(visible && !hasFrame_) return;
    ShowWindow(window_,visible?SW_SHOWNOACTIVATE:SW_HIDE);
    visible_=visible;
    if(!visible) hasFrame_=false;
    dbg::print("[ovl] visible=%d\n",visible?1:0);
}
bool Overlay::setBounds(const RECT& b) {
    int w=b.right-b.left,h=b.bottom-b.top;
    if(!window_ || w<=0 || h<=0) { setVisible(false); return false; }
    if(x_==b.left && y_==b.top && width_==w && height_==h && graphics_) return true;
    setVisible(false);
    if(!SetWindowPos(window_,nullptr,b.left,b.top,w,h,SWP_NOACTIVATE|SWP_NOZORDER)) return false;
    if(w!=width_ || h!=height_ || !graphics_) {
        graphics_.reset();
        graphics_=std::make_unique<Graphics>();
        if(!graphics_->init(window_,w,h)) { graphics_.reset(); return false; }
    }
    x_=b.left; y_=b.top; width_=w; height_=h; hasFrame_=false;
    return true;
}
void Overlay::render(const OverlayFrame& frame,HWND target) {
    auto active=[target]{return target && GetForegroundWindow()==target && IsWindowVisible(target) && !IsIconic(target);};
    if(!graphics_ || !active()) { setVisible(false); return; }
    const std::uint64_t hash = frameHash(frame);
    if (visible_ && hasFrame_ && hash == lastHash_) return;
    if(!graphics_->draw(frame)) { setVisible(false); graphics_.reset(); return; }
    lastHash_=hash;
    hasFrame_=true;
    setVisible(active());
}
LRESULT CALLBACK Overlay::windowProc(HWND hwnd,UINT message,WPARAM wParam,LPARAM lParam) {
    return DefWindowProcW(hwnd,message,wParam,lParam);
}

