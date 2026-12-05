#pragma once
#include "child_process.h"
#include <d3d11.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
namespace cc {
// Fixed-size GPU surfaces. The allocator recycles them when the encoder releases each sample.
class GpuWriter {
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    Ptr<IMFDXGIDeviceManager> manager;
    Ptr<IMFSinkWriter> sink;
    Ptr<IMFVideoSampleAllocatorEx> pool;
    Ptr<ID3D11DeviceContext> context;
    DWORD stream{};
    int width, height;

  public:
    GpuWriter(ID3D11Device*, int w, int h, const fs::path&);
    bool write(ID3D11Texture2D*, D3D11_BOX crop, LONGLONG time, LONGLONG duration);
    void finish();
};
} // namespace cc
