#include "record.h"
#include "audio.h"
#include "media_av.h"
#include "window_capture.h"
#include "window_frame.h"
#include <dxgi.h>
#include <wrl/client.h>
#include <fstream>

namespace cc {
using Microsoft::WRL::ComPtr;
static std::string duplication_options(Box area) {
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
        return "output_idx=" + std::to_string(i) + ":framerate=60:video_size=" +
               std::to_string(area.width()) + "x" + std::to_string(area.height()) + ":offset_x=" +
               std::to_string(area.l - r.left) + ":offset_y=" + std::to_string(area.t - r.top);
    }
    return {};
}
static void record_screen(Target target, const std::string& duplication, const fs::path& output,
                          const std::atomic_bool& stop, const std::atomic_bool& cancel) {
    av::Graph graph;
    auto area = target.desktop;
    AVFilterContext* source;
    std::string filters = "setpts=PTS-STARTPTS";
    const std::string pad = ",pad=ceil(iw/2)*2:ceil(ih/2)*2";
    av::Codec encoder;
    if (!duplication.empty()) {
        source = graph.filter("ddagrab", duplication);
        if (area.width() % 2 || area.height() % 2)
            filters += ",hwdownload,format=bgra" + pad + ",format=nv12";
        encoder = {"h264_nvenc", 0, {{"preset", "p4"}, {"rc", "vbr"}, {"cq", "17"}, {"g", "30"}}};
    } else {
        auto input = std::string("desktop");
        auto options = std::string("framerate=60");
        if (target.window) {
            if (!IsWindow(target.window))
                throw Error("The selected window has closed.");
            input = "hwnd=" + std::to_string(reinterpret_cast<uintptr_t>(target.window));
            if (target.windowCrop.valid()) {
                auto frame = window_frame(target.window);
                POINT origin{};
                RECT client{};
                if (!frame.valid() || !ClientToScreen(target.window, &origin) ||
                    !GetClientRect(target.window, &client))
                    throw Error("Could not locate the selected content in the window.");
                area = intersect(target.windowCrop.shifted(frame.l - origin.x, frame.t - origin.y),
                                 {client.left, client.top, client.right, client.bottom});
                if (area.width() < 2 || area.height() < 2)
                    throw Error("The selected content is outside the window.");
            }
        }
        if (!target.window || target.windowCrop.valid()) {
            options += ":offset_x=" + std::to_string(area.l) + ":offset_y=" + std::to_string(area.t) +
                       ":video_size=" + std::to_string(area.width()) + "x" + std::to_string(area.height());
        }
        source = graph.movie(input, false, 0, "gdigrab", options);
        filters += pad + ",format=yuv420p";
        encoder = {"libx264", 0, {{"preset", "ultrafast"}, {"crf", "16"}, {"g", "30"}}};
    }
    auto* video = graph.chain(source, false, filters);
    graph.ready();
    av::encode(video, std::move(encoder), nullptr, {}, output, cancel, &stop);
}
Recording record(Target target, const fs::path& work, const AudioControls& controls,
                 const std::atomic_bool& stop, const std::atomic_bool& cancel,
                 const std::function<void()>& finalizing) {
    auto area = target.desktop;
    if (area.width() < 2 || area.height() < 2)
        throw Error("Select at least two pixels in each direction.");
    auto raw = work / L"recording.mkv";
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
    auto options = target.window ? std::string{} : duplication_options(area);
    while (!native) {
        av::check_cancel(cancel);
        audio = std::make_unique<RecordingAudio>(work, controls);
        try {
            record_screen(target, options, raw, stop, cancel);
            audio->finish();
            if (fs::file_size(raw) <= 1024)
                throw Error("The capture was too short.");
            duplication = !options.empty();
            break;
        } catch (const Error& e) {
            audio->finish();
            av::check_cancel(cancel);
            std::ofstream(work / (options.empty() ? L"fallback.log" : L"record.log")) << e.what();
            if (options.empty() || stop || (fs::exists(raw) && fs::file_size(raw) > 65536))
                throw Error("Recording failed. See the capture folder for the source and log.");
            options.clear();
        }
    }
    finalizing();
    auto m = probe(raw);
    std::ofstream(work / L"capture-info.txt")
        << "Capture path: "
        << (native        ? "Windows Graphics Capture"
            : duplication ? "Desktop Duplication + NVENC"
                          : "GDI + x264")
        << "\nSource average FPS: " << m.fps << "\nSource dimensions: " << m.width << "x" << m.height
        << "\nDuration seconds: " << m.seconds << "\n";
    auto source = work / L"Source.mp4";
    mux_capture(raw, source, audio->desktop, audio->mic, audio->seconds() - m.seconds, m.seconds, cancel);
    probe(source);
    fs::remove(raw);
    fs::remove(audio->desktop.file);
    fs::remove(audio->mic.file);
    return {source, (audio->desktop.failed ? unsigned(DesktopAudio) : 0u) |
                        (audio->mic.failed ? unsigned(Microphone) : 0u)};
}
} // namespace cc
