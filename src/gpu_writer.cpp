#include "gpu_writer.h"
#include <codecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <winrt/base.h>

namespace cc {
using Microsoft::WRL::ComPtr;
using winrt::check_hresult;
GpuWriter::GpuWriter(ID3D11Device* device, int w, int h, const fs::path& file) : width(w), height(h) {
    device->GetImmediateContext(&context);
    UINT token{};
    check_hresult(MFCreateDXGIDeviceManager(&token, &manager));
    check_hresult(manager->ResetDevice(device, token));
    ComPtr<IMFAttributes> attr;
    check_hresult(MFCreateAttributes(&attr, 3));
    check_hresult(attr->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE));
    check_hresult(attr->SetUnknown(MF_SINK_WRITER_D3D_MANAGER, manager.Get()));
    check_hresult(MFCreateSinkWriterFromURL(file.c_str(), nullptr, attr.Get(), &sink));
    ComPtr<IMFMediaType> output, input;
    check_hresult(MFCreateMediaType(&output));
    check_hresult(output->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
    check_hresult(output->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264));
    check_hresult(
        output->SetUINT32(MF_MT_AVG_BITRATE, UINT32(std::clamp(1.0 * w * h * 12, 4000000.0, 90000000.0))));
    check_hresult(output->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
    check_hresult(MFSetAttributeSize(output.Get(), MF_MT_FRAME_SIZE, w, h));
    check_hresult(MFSetAttributeRatio(output.Get(), MF_MT_FRAME_RATE, 60, 1));
    check_hresult(MFSetAttributeRatio(output.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1));
    check_hresult(sink->AddStream(output.Get(), &stream));
    check_hresult(MFCreateMediaType(&input));
    check_hresult(output->CopyAllItems(input.Get()));
    check_hresult(input->DeleteItem(MF_MT_AVG_BITRATE));
    check_hresult(input->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_ARGB32));
    ComPtr<IMFAttributes> encoding;
    check_hresult(MFCreateAttributes(&encoding, 1));
    check_hresult(encoding->SetUINT32(CODECAPI_AVEncMPVGOPSize, 30));
    if (FAILED(sink->SetInputMediaType(stream, input.Get(), encoding.Get())))
        check_hresult(sink->SetInputMediaType(stream, input.Get(), nullptr));
    check_hresult(MFCreateVideoSampleAllocatorEx(IID_PPV_ARGS(&pool)));
    check_hresult(pool->SetDirectXManager(manager.Get()));
    ComPtr<IMFAttributes> allocation;
    check_hresult(MFCreateAttributes(&allocation, 2));
    check_hresult(allocation->SetUINT32(MF_SA_D3D11_BINDFLAGS, D3D11_BIND_RENDER_TARGET));
    check_hresult(allocation->SetUINT32(MF_SA_D3D11_USAGE, D3D11_USAGE_DEFAULT));
    check_hresult(pool->InitializeSampleAllocatorEx(2, 8, allocation.Get(), input.Get()));
    check_hresult(sink->BeginWriting());
}
bool GpuWriter::write(ID3D11Texture2D* frame, D3D11_BOX crop, LONGLONG time, LONGLONG duration) {
    ComPtr<IMFSample> sample;
    auto hr = pool->AllocateSample(&sample);
    if (hr == MF_E_SAMPLEALLOCATOR_EMPTY)
        return false;
    check_hresult(hr);
    ComPtr<IMFMediaBuffer> buffer;
    check_hresult(sample->GetBufferByIndex(0, &buffer));
    ComPtr<IMFDXGIBuffer> dx;
    check_hresult(buffer.As(&dx));
    ComPtr<ID3D11Texture2D> surface;
    check_hresult(dx->GetResource(IID_PPV_ARGS(&surface)));
    UINT index{};
    check_hresult(dx->GetSubresourceIndex(&index));
    if (crop.right - crop.left < UINT(width) || crop.bottom - crop.top < UINT(height)) {
        ComPtr<ID3D11Device> device;
        context->GetDevice(&device);
        ComPtr<ID3D11RenderTargetView> view;
        check_hresult(device->CreateRenderTargetView(surface.Get(), nullptr, &view));
        constexpr float black[]{0, 0, 0, 1};
        context->ClearRenderTargetView(view.Get(), black);
    }
    context->CopySubresourceRegion(surface.Get(), index, 0, 0, 0, frame, 0, &crop);
    check_hresult(buffer->SetCurrentLength(DWORD(width) * height * 4));
    check_hresult(sample->SetSampleTime(time));
    check_hresult(sample->SetSampleDuration(duration));
    check_hresult(sink->WriteSample(stream, sample.Get()));
    return true;
}
void GpuWriter::finish() {
    check_hresult(sink->Finalize());
}
} // namespace cc
