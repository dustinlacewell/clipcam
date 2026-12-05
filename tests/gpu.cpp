#include "gpu_writer.h"
#include "fit.h"
#include <mfapi.h>
#include <d3d11_4.h>
#include <winrt/base.h>
#include <iostream>
#include <fstream>

int main() {
    using namespace cc;
    using Microsoft::WRL::ComPtr;
    using winrt::check_hresult;
    auto dir = new_job();
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        check_hresult(MFStartup(MF_VERSION));
        {
            ComPtr<ID3D11Device> device;
            ComPtr<ID3D11DeviceContext> context;
            check_hresult(
                D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                  D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
                                  nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context));
            ComPtr<ID3D11Multithread> lock;
            check_hresult(context.As(&lock));
            lock->SetMultithreadProtected(TRUE);
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = 320;
            desc.Height = 240;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.BindFlags = D3D11_BIND_RENDER_TARGET;
            ComPtr<ID3D11Texture2D> texture;
            check_hresult(device->CreateTexture2D(&desc, nullptr, &texture));
            ComPtr<ID3D11RenderTargetView> view;
            check_hresult(device->CreateRenderTargetView(texture.Get(), nullptr, &view));
            const float red[]{1.0, 0.0, 0.0, 1.0};
            context->ClearRenderTargetView(view.Get(), red);
            GpuWriter writer(device.Get(), 202, 102, dir / L"gpu.mp4");
            for (int i = 0; i < 30; ++i) {
                int retries = 0;
                while (!writer.write(texture.Get(), {2, 2, 0, 203, 103, 1}, i * 333333LL, 333333)) {
                    if (++retries > 100)
                        throw Error("The encoder did not release a sample.");
                    Sleep(4);
                }
            }
            writer.finish();
        }
        MFShutdown();
        winrt::uninit_apartment();
        auto m = probe(dir / L"gpu.mp4", dir);
        if (m.width != 202 || m.height != 102 || std::abs(m.seconds - 1) > 0.1)
            throw Error("Incorrect GPU export geometry or duration.");
        std::atomic_bool cancel{};
        run_ffmpeg({L"-v", L"error", L"-i", L"gpu.mp4", L"-vf", L"crop=2:2:50:50,format=rgb24", L"-frames:v",
                    L"1", L"-f", L"rawvideo", L"pixel.rgb"},
                   dir, L"decode.log", cancel);
        std::ifstream pixel(dir / L"pixel.rgb", std::ios::binary);
        if (pixel.get() < 200 || pixel.get() > 40 || pixel.get() > 40)
            throw Error("GPU surface color mismatch.");
        pixel.close();
        std::cout << "GPU crop, padding, H.264 encode, frame color and duration passed.\n";
        fs::remove_all(dir);
        return 0;
    } catch (const winrt::hresult_error& e) {
        std::wcerr << e.message().c_str() << L" 0x" << std::hex << uint32_t(e.code().value) << L"\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
    }
    std::wcerr << dir << L"\n";
    return 1;
}
