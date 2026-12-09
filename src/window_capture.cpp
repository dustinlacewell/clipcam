#include "window_capture.h"
#include "gpu_writer.h"
#include <d3d11_4.h>
#include <mfapi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <winrt/Windows.Foundation.h>
#include <fstream>

namespace cc {
using namespace winrt;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
using namespace winrt::Windows::Graphics::DirectX::Direct3D11;
using namespace std::chrono;
bool capture_gpu(Target target, const fs::path& dir, const std::atomic_bool& stop,
                 const std::atomic_bool& cancel) {
    bool started = false;
    try {
        init_apartment(apartment_type::multi_threaded);
        struct Com {
            ~Com() {
                uninit_apartment();
            }
        } com;
        if (!GraphicsCaptureSession::IsSupported())
            return false;
        auto interop = get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        GraphicsCaptureItem item{nullptr};
        Box region = target.desktop;
        if (target.window) {
            check_hresult(
                interop->CreateForWindow(target.window, guid_of<GraphicsCaptureItem>(), put_abi(item)));
            auto size = item.Size();
            region = {0, 0, size.Width, size.Height};
            if (target.windowCrop.valid())
                region = intersect(region, target.windowCrop);
        } else {
            RECT r{region.l, region.t, region.r, region.b};
            HMONITOR mon = MonitorFromRect(&r, MONITOR_DEFAULTTONULL);
            MONITORINFO mi{sizeof(mi)};
            if (!mon || !GetMonitorInfoW(mon, &mi) || region.l < mi.rcMonitor.left ||
                region.r > mi.rcMonitor.right || region.t < mi.rcMonitor.top ||
                region.b > mi.rcMonitor.bottom)
                return false;
            check_hresult(interop->CreateForMonitor(mon, guid_of<GraphicsCaptureItem>(), put_abi(item)));
            region = region.shifted(-mi.rcMonitor.left, -mi.rcMonitor.top);
        }
        if (region.width() < 2 || region.height() < 2)
            return false;
        com_ptr<ID3D11Device> device;
        com_ptr<ID3D11DeviceContext> context;
        check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                        D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
                                        nullptr, 0, D3D11_SDK_VERSION, device.put(), nullptr, context.put()));
        context.as<ID3D11Multithread>()->SetMultithreadProtected(TRUE);
        auto dxgi = device.as<IDXGIDevice>();
        com_ptr<IInspectable> inspect;
        check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi.get(), inspect.put()));
        auto pool = Direct3D11CaptureFramePool::CreateFreeThreaded(
            inspect.as<IDirect3DDevice>(), DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, item.Size());
        auto session = pool.CreateCaptureSession(item);
        check_hresult(MFStartup(MF_VERSION));
        struct Mf {
            ~Mf() {
                MFShutdown();
            }
        } mf;
        GpuWriter writer(device.get(), (region.width() + 1) & ~1, (region.height() + 1) & ~1,
                         dir / L"gpu.mp4");
        auto signal = std::make_shared<Handle>(CreateEventW(nullptr, FALSE, FALSE, nullptr));
        auto ready = pool.FrameArrived(auto_revoke, [signal](auto&&, auto&&) { SetEvent(signal->get()); });
        session.StartCapture();
        auto begin = steady_clock::now(), first = begin;
        Direct3D11CaptureFrame held{nullptr};
        int64_t lastStamp = -1;
        auto write = [&](const Direct3D11CaptureFrame& frame, int64_t stamp) {
            auto access =
                frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
            com_ptr<ID3D11Texture2D> tex;
            check_hresult(access->GetInterface(guid_of<ID3D11Texture2D>(), tex.put_void()));
            D3D11_TEXTURE2D_DESC desc{};
            tex->GetDesc(&desc);
            auto size = frame.ContentSize();
            Box clip = intersect(region, {0, 0, std::min(int(desc.Width), size.Width),
                                          std::min(int(desc.Height), size.Height)});
            if (!clip.valid())
                return false;
            D3D11_BOX box{UINT(clip.l), UINT(clip.t), 0, UINT(clip.r), UINT(clip.b), 1};
            return writer.write(tex.get(), box, stamp, 166667);
        };
        while (!stop && !cancel && (!target.window || IsWindow(target.window))) {
            if (!started && steady_clock::now() - begin > seconds(3))
                return false;
            WaitForSingleObject(signal->get(), 45);
            auto f = pool.TryGetNextFrame();
            if (!f)
                continue;
            auto now = steady_clock::now();
            if (!started)
                first = now;
            auto stamp = duration_cast<nanoseconds>(now - first).count() / 100;
            if (started && stamp - lastStamp < 160000)
                continue;
            if (write(f, stamp)) {
                started = true;
                lastStamp = stamp;
                held = std::move(f);
            }
        }
        if (cancel)
            throw Error("Recording canceled.");
        if (!started)
            throw Error("The capture ended before the first frame.");
        auto end = duration_cast<nanoseconds>(steady_clock::now() - first).count() / 100;
        if (end - lastStamp > 166667)
            write(held, end - 166667);
        session.Close();
        held = nullptr;
        ready.revoke();
        pool.Close();
        writer.finish();
        return true;
    } catch (const hresult_error& e) {
        std::ofstream(dir / L"gpu.log")
            << to_string(e.message()) << " (0x" << std::hex << uint32_t(e.code().value) << ")\n";
        if (started)
            throw Error("GPU recording stopped unexpectedly. See gpu.log in the capture folder.");
        return false;
    }
}
} // namespace cc
