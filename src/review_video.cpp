#include "review_video.h"
#include "review_geometry.h"
#include <d3d10.h>
#include <mfapi.h>

namespace cc {
using Microsoft::WRL::ComPtr;
namespace {
constexpr DXGI_FORMAT video_format = DXGI_FORMAT_B8G8R8A8_UNORM;

HRESULT create_swap_chain(ID3D11Device& device, HWND window, RECT frame, IDXGISwapChain1** swapChain) {
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    HRESULT result = device.QueryInterface(IID_PPV_ARGS(&dxgi));
    if (SUCCEEDED(result))
        result = dxgi->GetAdapter(&adapter);
    if (SUCCEEDED(result))
        result = adapter->GetParent(IID_PPV_ARGS(&factory));
    if (FAILED(result))
        return result;

    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = frame.right;
    desc.Height = frame.bottom;
    desc.Format = video_format;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    // Keep the last frame backed by the same buffers while Windows scales the child window.
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    return factory->CreateSwapChainForHwnd(&device, window, &desc, nullptr, nullptr, swapChain);
}
} // namespace

HRESULT ReviewVideo::configure(IMFAttributes& attributes) {
    constexpr UINT bgra = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    HRESULT result = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                       bgra | D3D11_CREATE_DEVICE_VIDEO_SUPPORT, nullptr, 0,
                                       D3D11_SDK_VERSION, &device, nullptr, nullptr);
    if (FAILED(result))
        result = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, bgra, nullptr, 0,
                                   D3D11_SDK_VERSION, &device, nullptr, nullptr);
    if (FAILED(result))
        return result;
    ComPtr<ID3D10Multithread> multithread;
    result = device.As(&multithread);
    if (FAILED(result))
        return result;
    multithread->SetMultithreadProtected(TRUE);

    ComPtr<IMFDXGIDeviceManager> manager;
    UINT token{};
    result = MFCreateDXGIDeviceManager(&token, &manager);
    if (SUCCEEDED(result))
        result = manager->ResetDevice(device.Get(), token);
    if (SUCCEEDED(result))
        result = attributes.SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, manager.Get());
    if (SUCCEEDED(result))
        result = attributes.SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, video_format);
    return result;
}

HRESULT ReviewVideo::present(HWND window, IMFMediaEngine& engine) {
    if (!swapChain) {
        DWORD width{}, height{}, aspectWidth{}, aspectHeight{};
        if (FAILED(engine.GetNativeVideoSize(&width, &height)) || !width || !height ||
            FAILED(engine.GetVideoAspectRatio(&aspectWidth, &aspectHeight)))
            return S_FALSE;
        auto frame = centered_video({0, 0, int(std::min(width, 1920UL)), int(std::min(height, 1080UL))},
                                    int(aspectWidth), int(aspectHeight));
        frameBounds = {0, 0, frame.width(), frame.height()};
        HRESULT result = create_swap_chain(*device.Get(), window, frameBounds, &swapChain);
        if (FAILED(result))
            return result;
    }
    ComPtr<IDXGISurface> backBuffer;
    HRESULT result = swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (FAILED(result))
        return result;
    constexpr MFARGB black{0, 0, 0, 255};
    result = engine.TransferVideoFrame(backBuffer.Get(), nullptr, &frameBounds, &black);
    if (result != S_OK)
        return result;
    result = swapChain->Present(0, DXGI_PRESENT_DO_NOT_WAIT);
    if (SUCCEEDED(result))
        presented = true;
    return result;
}
} // namespace cc
