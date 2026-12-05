#include "media_fixture.h"
#include "media_av.h"

namespace cc::fixture {
void video(const fs::path& path, Clip clip) {
    av::Graph graph;
    auto duration = std::to_string(clip.seconds);
    auto* pattern = graph.filter("testsrc2", "size=" + std::to_string(clip.width) + "x" +
                                 std::to_string(clip.height) + ":rate=" + std::to_string(clip.fps) +
                                 ":duration=" + duration);
    auto* picture = graph.chain(pattern, false, clip.noisy ? "noise=alls=60:allf=t+u,format=yuv420p"
                                                          : "format=yuv420p");
    av::Codec h264{"libx264", 0, {{"preset", "ultrafast"}}};
    if (clip.lossless)
        h264.options.push_back({"qp", "0"});
    if (clip.longGop) {
        h264.options.push_back({"g", "90"});
        h264.options.push_back({"sc_threshold", "0"});
    }
    AVFilterContext* audio{};
    if (clip.tone) {
        auto* tone = graph.filter("sine", "frequency=" + std::to_string(clip.tone) +
                                   ":sample_rate=48000:duration=" + duration);
        audio = graph.chain(tone, true, "aformat=sample_fmts=fltp");
    }
    graph.ready();
    std::atomic_bool cancel{};
    av::encode(picture, std::move(h264), audio, {"aac", 128000}, path, cancel);
}

std::vector<int16_t> mono_audio(const fs::path& path) {
    av::Graph graph;
    auto* sink = graph.chain(graph.movie(path, true), true,
                             "aformat=sample_fmts=s16:sample_rates=48000:channel_layouts=mono");
    graph.ready();
    auto frame = av::frame();
    std::vector<int16_t> samples;
    while (av::read(sink, frame.get())) {
        auto* data = reinterpret_cast<int16_t*>(frame->data[0]);
        samples.insert(samples.end(), data, data + frame->nb_samples);
    }
    return samples;
}

std::array<int, 3> pixel(const fs::path& path, int x, int y) {
    av::Graph graph;
    auto* sink = graph.chain(graph.movie(path, false), false,
                             "crop=2:2:" + std::to_string(x) + ":" + std::to_string(y) + ",format=rgb24");
    graph.ready();
    auto frame = av::frame();
    if (!av::read(sink, frame.get()))
        throw Error("The test video has no frames.");
    auto* rgb = frame->data[0];
    return {rgb[0], rgb[1], rgb[2]};
}
} // namespace cc::fixture
