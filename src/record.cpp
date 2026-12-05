#include "record.h"
#include "audio.h"
#include "window_capture.h"
#include <dxgi.h>
#include <wrl/client.h>
#include <fstream>

namespace cc {
using Microsoft::WRL::ComPtr;
static std::wstring duplication_filter(Box area) {
    ComPtr<IDXGIFactory1> factory;
    ComPtr<IDXGIAdapter1> adapter;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(factory->EnumAdapters1(0, &adapter)))
        return {};
    for (UINT i = 0;; ++i) {
        ComPtr<IDXGIOutput> output;
        DXGI_OUTPUT_DESC desc{};
        if (FAILED(adapter->EnumOutputs(i, &output)))
            break;
        if (FAILED(output->GetDesc(&desc)))
            continue;
        RECT r = desc.DesktopCoordinates;
        if (area.l < r.left || area.t < r.top || area.r > r.right || area.b > r.bottom)
            continue;
        return L"ddagrab=output_idx=" + std::to_wstring(i) + L":framerate=60:video_size=" +
               std::to_wstring(area.width()) + L"x" + std::to_wstring(area.height()) + L":offset_x=" +
               std::to_wstring(area.l - r.left) + L":offset_y=" + std::to_wstring(area.t - r.top);
    }
    return {};
}
Recording record(Target target, const fs::path& work, const AudioControls& controls,
                 const std::atomic_bool& stop, const std::atomic_bool& cancel,
                 const std::function<void()>& finalizing) {
    auto area = target.desktop;
    if (area.width() < 2 || area.height() < 2)
        throw Error("Select at least two pixels in each direction.");
    auto raw = work / L"recording.mkv";
    Args gdi{L"-f", L"gdigrab", L"-framerate", L"60"};
    if (target.window) {
        if (!IsWindow(target.window))
            throw Error("The selected window has closed.");
        gdi.insert(gdi.end(),
                   {L"-i", L"hwnd=" + std::to_wstring(reinterpret_cast<uintptr_t>(target.window))});
    } else {
        gdi.insert(gdi.end(),
                   {L"-offset_x", std::to_wstring(area.l), L"-offset_y", std::to_wstring(area.t),
                    L"-video_size", std::to_wstring(area.width()) + L"x" + std::to_wstring(area.height()),
                    L"-i", L"desktop"});
    }
    gdi.insert(gdi.end(), {L"-vf", L"pad=ceil(iw/2)*2:ceil(ih/2)*2", L"-pix_fmt", L"yuv420p", L"-c:v",
                           L"libx264", L"-preset", L"ultrafast", L"-crf", L"16"});
    std::vector<Args> paths;
    auto filter = target.window ? L"" : duplication_filter(area);
    if (!filter.empty()) {
        if (area.width() % 2 || area.height() % 2)
            filter += L",hwdownload,format=bgra,pad=ceil(iw/2)*2:ceil(ih/2)*2,format=nv12";
        paths.push_back({L"-filter_complex", filter, L"-c:v", L"h264_nvenc", L"-preset", L"p4", L"-rc",
                         L"vbr", L"-cq", L"17", L"-b:v", L"0"});
    }
    paths.push_back(std::move(gdi));
    std::unique_ptr<RecordingAudio> audio;
    bool native = false;
    bool duplication = false;
    // WGC marks its entire capture item. A region has its own outline and uses desktop capture.
    if (target.mode != Mode::Region) {
        audio = std::make_unique<RecordingAudio>(work, controls);
        native = capture_gpu(target, work, stop, cancel);
        audio->finish();
        if (native)
            raw = work / L"gpu.mp4";
    }
    for (size_t i = 0; !native && i < paths.size(); ++i) {
        Args cmd{L"-hide_banner", L"-loglevel", L"error", L"-y"};
        cmd.insert(cmd.end(), paths[i].begin(), paths[i].end());
        // Keep decode work bounded when the preview seeks across the source.
        cmd.insert(cmd.end(), {L"-g", L"30", L"-flush_packets", L"1", raw.wstring()});
        audio = std::make_unique<RecordingAudio>(work, controls);
        Child child(L"ffmpeg.exe", cmd, work / (i == 0 ? L"record.log" : L"fallback.log"), work);
        while (!child.done(40) && !stop && !cancel) {
        }
        audio->finish();
        if (cancel)
            throw Error("Recording canceled.");
        if (!child.done()) {
            child.stop();
            if (!child.done(15000))
                throw Error("The recorder did not stop. The source is in the capture folder.");
        }
        if (child.code() == 0 && fs::exists(raw) && fs::file_size(raw) > 1024) {
            duplication = !filter.empty() && i == 0;
            break;
        }
        if (i + 1 == paths.size() || stop || (fs::exists(raw) && fs::file_size(raw) > 65536))
            throw Error("Recording failed. See the capture folder for the source and log.");
    }
    finalizing();
    auto m = probe(raw, work);
    std::ofstream(work / L"capture-info.txt")
        << "Capture path: "
        << (native        ? "Windows Graphics Capture"
            : duplication ? "Desktop Duplication + NVENC"
                          : "GDI + x264")
        << "\nSource average FPS: " << m.fps << "\nSource dimensions: " << m.width << "x" << m.height
        << "\nDuration seconds: " << m.seconds << "\n";
    auto source = work / L"Source.mp4";
    Args mux{L"-hide_banner", L"-loglevel", L"error", L"-y", L"-i", raw.wstring()};
    auto sound = audio_mux_args(audio->desktop, audio->mic, audio->seconds() - m.seconds, m.seconds);
    mux.insert(mux.end(), sound.begin(), sound.end());
    mux.insert(mux.end(), {L"-c:v", L"copy", L"-movflags", L"+faststart", source.wstring()});
    run_ffmpeg(mux, work, L"mux.log", cancel);
    probe(source, work);
    fs::remove(raw);
    fs::remove(audio->desktop.file);
    fs::remove(audio->mic.file);
    return {source, (audio->desktop.failed ? unsigned(DesktopAudio) : 0u) |
                        (audio->mic.failed ? unsigned(Microphone) : 0u)};
}
} // namespace cc
