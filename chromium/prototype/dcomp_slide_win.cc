// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
#include "chromium/prototype/dcomp_slide_win.h"

#include <d3d11.h>
#include <dcomp.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <iterator>

#include "base/logging.h"
#include "third_party/skia/include/core/SkBitmap.h"

namespace zitter::prototype {
namespace {

using Microsoft::WRL::ComPtr;

class DCompSlideImpl final : public DCompSlide {
 public:
  bool Init(HWND window) {
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                        D3D_FEATURE_LEVEL_10_0};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                   D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, std::size(levels),
                                   D3D11_SDK_VERSION, &d3d_, nullptr, &context_);
    if (FAILED(hr)) return Fail("D3D11CreateDevice", hr);
    ComPtr<IDXGIDevice> dxgi;
    if (FAILED(hr = d3d_.As(&dxgi))) return Fail("IDXGIDevice", hr);
    hr = DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&device_));
    if (FAILED(hr)) return Fail("DCompositionCreateDevice", hr);
    // Topmost: above the GPU process's child window, which holds the
    // window's Chromium compositor output.
    if (FAILED(hr = device_->CreateTargetForHwnd(window, TRUE, &target_)))
      return Fail("CreateTargetForHwnd", hr);
    if (FAILED(hr = device_->CreateVisual(&root_))) return Fail("CreateVisual", hr);
    return true;
  }

  bool Show(const gfx::Rect& frame, const SkBitmap& backdrop, const SkBitmap& content,
            float from_x, base::TimeDelta duration) override {
    Hide();
    if (frame.IsEmpty() || duration <= base::TimeDelta()) return false;
    ComPtr<IDCompositionSurface> backdrop_surface;
    if (!backdrop.drawsNothing() && !(backdrop_surface = Upload(backdrop))) return false;
    ComPtr<IDCompositionSurface> content_surface = Upload(content);
    if (!content_surface) return false;

    ComPtr<IDCompositionVisual> backdrop_visual, content_visual;
    ComPtr<IDCompositionRectangleClip> clip;
    ComPtr<IDCompositionAnimation> slide;
    if (FAILED(device_->CreateVisual(&backdrop_visual)) ||
        FAILED(device_->CreateVisual(&content_visual)) ||
        FAILED(device_->CreateRectangleClip(&clip)) ||
        FAILED(device_->CreateAnimation(&slide))) {
      return false;
    }
    if (backdrop_surface) backdrop_visual->SetContent(backdrop_surface.Get());
    content_visual->SetContent(content_surface.Get());
    // Ease-out cubic, x(t) = from * (1 - t/T)^3, as one polynomial segment;
    // DWM evaluates it on every composition frame.
    const double t = duration.InSecondsF();
    const double a = from_x;
    slide->AddCubic(0, static_cast<float>(a), static_cast<float>(-3 * a / t),
                    static_cast<float>(3 * a / (t * t)), static_cast<float>(-a / (t * t * t)));
    slide->End(t, 0);
    content_visual->SetOffsetX(slide.Get());

    clip->SetLeft(0.f);
    clip->SetTop(0.f);
    clip->SetRight(static_cast<float>(frame.width()));
    clip->SetBottom(static_cast<float>(frame.height()));
    root_->SetOffsetX(static_cast<float>(frame.x()));
    root_->SetOffsetY(static_cast<float>(frame.y()));
    root_->SetClip(clip.Get());
    root_->RemoveAllVisuals();
    if (backdrop_surface) root_->AddVisual(backdrop_visual.Get(), FALSE, nullptr);
    root_->AddVisual(content_visual.Get(), TRUE, nullptr);
    target_->SetRoot(root_.Get());
    HRESULT hr = device_->Commit();
    if (FAILED(hr)) {
      Fail("Commit", hr);
      Hide();
      return false;
    }
    visible_ = true;
    return true;
  }

  void Hide() override {
    if (!visible_) return;
    visible_ = false;
    root_->RemoveAllVisuals();
    target_->SetRoot(nullptr);
    device_->Commit();
  }

  bool visible() const override { return visible_; }

 private:
  static bool Fail(const char* step, HRESULT hr) {
    LOG(WARNING) << "DCompSlide: " << step << " failed: 0x" << std::hex << hr;
    return false;
  }

  ComPtr<IDCompositionSurface> Upload(const SkBitmap& bitmap) {
    if (bitmap.drawsNothing() || bitmap.colorType() != kBGRA_8888_SkColorType) return nullptr;
    ComPtr<IDCompositionSurface> surface;
    HRESULT hr = device_->CreateSurface(bitmap.width(), bitmap.height(),
                                        DXGI_FORMAT_B8G8R8A8_UNORM,
                                        DXGI_ALPHA_MODE_PREMULTIPLIED, &surface);
    if (FAILED(hr)) {
      Fail("CreateSurface", hr);
      return nullptr;
    }
    ComPtr<IDXGISurface> dxgi_surface;
    POINT offset = {};
    hr = surface->BeginDraw(nullptr, IID_PPV_ARGS(&dxgi_surface), &offset);
    if (FAILED(hr)) {
      Fail("BeginDraw", hr);
      return nullptr;
    }
    ComPtr<ID3D11Texture2D> texture;
    if (SUCCEEDED(dxgi_surface.As(&texture))) {
      const D3D11_BOX box = {static_cast<UINT>(offset.x), static_cast<UINT>(offset.y), 0,
                             static_cast<UINT>(offset.x + bitmap.width()),
                             static_cast<UINT>(offset.y + bitmap.height()), 1};
      context_->UpdateSubresource(texture.Get(), 0, &box, bitmap.getPixels(),
                                  static_cast<UINT>(bitmap.rowBytes()), 0);
    }
    surface->EndDraw();
    if (!texture) return nullptr;
    return surface;
  }

  ComPtr<ID3D11Device> d3d_;
  ComPtr<ID3D11DeviceContext> context_;
  ComPtr<IDCompositionDevice> device_;
  ComPtr<IDCompositionTarget> target_;
  ComPtr<IDCompositionVisual> root_;
  bool visible_ = false;
};

}  // namespace

std::unique_ptr<DCompSlide> DCompSlide::Create(HWND window) {
  auto slide = std::make_unique<DCompSlideImpl>();
  if (!window || !slide->Init(window)) return nullptr;
  return slide;
}

}  // namespace zitter::prototype
