#include "audio.h"
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>
#include <algorithm>
#include <fstream>
#include <memory>

namespace cc {
using Microsoft::WRL::ComPtr;
namespace {
EDataFlow flow(AudioInput source) {
    return source == DesktopAudio ? eRender : eCapture;
}
HRESULT create_enumerator(ComPtr<IMMDeviceEnumerator>& devices) {
    return CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices));
}
std::wstring endpoint_id(IMMDevice& device) {
    LPWSTR value{};
    if (FAILED(device.GetId(&value)))
        return {};
    std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> id(value, CoTaskMemFree);
    return id ? id.get() : L"";
}
std::wstring endpoint_name(IMMDevice& device) {
    struct NameProperty {
        PROPVARIANT value{};
        ~NameProperty() {
            PropVariantClear(&value);
        }
    } name;
    ComPtr<IPropertyStore> properties;
    if (SUCCEEDED(device.OpenPropertyStore(STGM_READ, &properties)) &&
        SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName, &name.value)) &&
        name.value.vt == VT_LPWSTR && name.value.pwszVal && *name.value.pwszVal)
        return name.value.pwszVal;
    return L"Audio device";
}
} // namespace

std::vector<AudioDevice> audio_devices(AudioInput source) {
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDeviceCollection> active;
    UINT count{};
    if (FAILED(create_enumerator(devices)) ||
        FAILED(devices->EnumAudioEndpoints(flow(source), DEVICE_STATE_ACTIVE, &active)) ||
        FAILED(active->GetCount(&count)))
        return {};
    ComPtr<IMMDevice> defaultDevice;
    std::wstring defaultId;
    if (SUCCEEDED(devices->GetDefaultAudioEndpoint(flow(source), eConsole, &defaultDevice)))
        defaultId = endpoint_id(*defaultDevice.Get());
    std::vector<AudioDevice> entries;
    entries.reserve(count);
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> device;
        if (FAILED(active->Item(i, &device)))
            continue;
        auto id = endpoint_id(*device.Get());
        if (!id.empty()) {
            bool isDefault = id == defaultId;
            entries.push_back({std::move(id), endpoint_name(*device.Get()), isDefault});
        }
    }
    std::sort(entries.begin(), entries.end(), [](const AudioDevice& a, const AudioDevice& b) {
        return a.name == b.name ? a.id < b.id : a.name < b.name;
    });
    return entries;
}

static int64_t now100ns() {
    LARGE_INTEGER q{}, hz{};
    QueryPerformanceCounter(&q);
    QueryPerformanceFrequency(&hz);
    return int64_t(q.QuadPart * (1e7 / hz.QuadPart));
}
void AudioSwitch::set(bool on) {
    if (bool(generation.load() & 1) != on) {
        ++generation;
        SetEvent(changed.get());
    }
}
void AudioControls::set(unsigned mask) {
    desktop.set(mask & DesktopAudio);
    mic.set(mask & Microphone);
}
RecordingAudio::RecordingAudio(const fs::path& work, const AudioControls& controls)
    : start(now100ns()), desktop{work / L"audio.pcm", 2}, mic{work / L"microphone.pcm", 1} {
    if (!stopped.get() || !controls.desktop.changed.get() || !controls.mic.changed.get())
        throw Error("Could not create audio recording controls.");
    try {
        desktopThread = std::thread(&RecordingAudio::run, this, std::ref(desktop),
                                    std::cref(controls.desktop), DesktopAudio);
        micThread =
            std::thread(&RecordingAudio::run, this, std::ref(mic), std::cref(controls.mic), Microphone);
    } catch (...) {
        finish();
        throw;
    }
}
RecordingAudio::~RecordingAudio() {
    finish();
}
void RecordingAudio::finish() {
    if (!end) {
        end = now100ns();
        SetEvent(stopped.get());
    }
    if (desktopThread.joinable())
        desktopThread.join();
    if (micThread.joinable())
        micThread.join();
}
namespace {
void check(HRESULT hr) {
    if (FAILED(hr))
        throw Error("Audio input unavailable.");
}
ComPtr<IMMDevice> capture_endpoint(AudioInput source, const std::wstring& id) {
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> device;
    check(create_enumerator(devices));
    if (id.empty()) {
        check(devices->GetDefaultAudioEndpoint(flow(source), eConsole, &device));
    } else {
        check(devices->GetDevice(id.c_str(), &device));
        ComPtr<IMMEndpoint> endpoint;
        EDataFlow direction{};
        DWORD state{};
        check(device.As(&endpoint));
        check(endpoint->GetDataFlow(&direction));
        check(device->GetState(&state));
        if (direction != flow(source) || state != DEVICE_STATE_ACTIVE)
            throw Error("Audio input unavailable.");
    }
    return device;
}
struct PcmWriter {
    std::ofstream file;
    int frameBytes;
    int64_t written{};
    void silence(int64_t frames) {
        static constexpr char zero[16384]{};
        while (frames > 0) {
            auto n = std::min<int64_t>(frames, sizeof(zero) / frameBytes);
            file.write(zero, n * frameBytes);
            written += n;
            frames -= n;
        }
    }
};
void capture_stream(AudioTrack& track, PcmWriter& pcm, int64_t start, AudioInput source,
                    const AudioSwitch& control, unsigned generation, HANDLE stopped) {
    auto device = capture_endpoint(source, control.deviceId);
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> input;
    check(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client));
    WAVEFORMATEX fmt{WAVE_FORMAT_PCM,
                     WORD(track.channels),
                     48000,
                     DWORD(48000 * pcm.frameBytes),
                     WORD(pcm.frameBytes),
                     16,
                     0};
    DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    if (source == DesktopAudio)
        flags |= AUDCLNT_STREAMFLAGS_LOOPBACK;
    check(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 1000000, 0, &fmt, nullptr));
    check(client->GetService(IID_PPV_ARGS(&input)));
    if (control.generation != generation || WaitForSingleObject(stopped, 0) == WAIT_OBJECT_0)
        return;
    check(client->Start());
    if (!pcm.file.is_open()) {
        pcm.file.exceptions(std::ios::badbit | std::ios::failbit);
        pcm.file.open(track.file, std::ios::binary | std::ios::trunc);
    }
    track.recorded = true;
    pcm.silence((now100ns() - start) * 48000 / 10000000 - pcm.written);
    HANDLE wake[]{stopped, control.changed.get()};
    do {
        UINT32 available{};
        check(input->GetNextPacketSize(&available));
        while (available && control.generation == generation) {
            BYTE* bytes{};
            UINT32 frames{};
            DWORD packetFlags{};
            UINT64 stamp{};
            check(input->GetBuffer(&bytes, &frames, &packetFlags, nullptr, &stamp));
            if (!(packetFlags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR)) {
                auto target = (int64_t(stamp) - start) * 48000 / 10000000;
                if (target > pcm.written + 480)
                    pcm.silence(target - pcm.written);
            }
            if (packetFlags & AUDCLNT_BUFFERFLAGS_SILENT)
                pcm.silence(frames);
            else {
                pcm.file.write(reinterpret_cast<char*>(bytes), frames * pcm.frameBytes);
                pcm.written += frames;
            }
            check(input->ReleaseBuffer(frames));
            check(input->GetNextPacketSize(&available));
        }
    } while (control.generation == generation && WaitForMultipleObjects(2, wake, FALSE, 10) != WAIT_OBJECT_0);
    client->Stop();
}
} // namespace
void RecordingAudio::run(AudioTrack& track, const AudioSwitch& control, AudioInput source) {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HANDLE wake[]{stopped.get(), control.changed.get()};
    PcmWriter pcm{{}, track.channels * 2};
    unsigned tried{};
    while (WaitForSingleObject(stopped.get(), 0) != WAIT_OBJECT_0) {
        unsigned generation = control.generation.load();
        if ((generation & 1) && generation != tried) {
            tried = generation;
            try {
                check(hr);
                capture_stream(track, pcm, start, source, control, generation, stopped.get());
            } catch (const std::exception&) {
                track.failed = true;
            }
        } else {
            WaitForMultipleObjects(2, wake, FALSE, INFINITE);
        }
    }
    if (track.recorded) {
        try {
            pcm.silence((now100ns() - start) * 48000 / 10000000 - pcm.written);
            pcm.file.close();
        } catch (const std::exception&) {
            track.failed = true;
            track.recorded = false;
        }
    }
    if (SUCCEEDED(hr))
        CoUninitialize();
}
} // namespace cc
