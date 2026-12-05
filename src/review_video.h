#pragma once
#include <d3d11.h>
#include <dxgi1_2.h>
#include <mfmediaengine.h>
#include <wrl/client.h>

namespace cc {
class ReviewVideo {
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain;
    RECT frameBounds{};
    bool presented{};

  public:
    HRESULT configure(IMFAttributes& attributes);
    HRESULT present(HWND window, IMFMediaEngine& engine);
    bool has_frame() const {
        return presented;
    }
};
} // namespace cc
