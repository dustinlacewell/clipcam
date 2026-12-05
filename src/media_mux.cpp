#include "audio.h"
#include "media_av.h"
#include <algorithm>

namespace cc {
namespace {
AVFilterContext* pcm(av::Graph& graph, const AudioTrack& track, double offset) {
    return graph.movie(track.file, true, std::max(0.0, offset), "s16le",
                       std::string("sample_rate=48000:ch_layout=") + (track.channels == 1 ? "mono" : "stereo"));
}
AVFilterContext* capture_audio(av::Graph& graph, const AudioTrack& desktop, const AudioTrack& mic,
                               double offset, double seconds) {
    if (!desktop.recorded && !mic.recorded)
        return nullptr;
    AVFilterContext* source;
    std::string filters = "apad,atrim=duration=" + std::to_string(seconds) + ",asetpts=PTS-STARTPTS";
    if (desktop.recorded && mic.recorded) {
        auto* front = pcm(graph, desktop, offset);
        auto* voice = pcm(graph, mic, offset);
        auto* stereo = graph.filter("pan", "stereo|c0=c0|c1=c0");
        auto* mix = graph.filter("amix", "inputs=2:normalize=0");
        av::check(avfilter_link(voice, 0, stereo, 0), "Cannot route the microphone");
        av::check(avfilter_link(front, 0, mix, 0), "Cannot route desktop audio");
        av::check(avfilter_link(stereo, 0, mix, 1), "Cannot route the microphone to the mix");
        filters = "alimiter=level=0:latency=1," + filters;
        source = mix;
    } else {
        source = pcm(graph, desktop.recorded ? desktop : mic, offset);
    }
    auto* sink = graph.chain(source, true, filters + ",aformat=sample_fmts=fltp:sample_rates=48000");
    graph.ready();
    return sink;
}
} // namespace

void mux_capture(const fs::path& input, const fs::path& output, const AudioTrack& desktop,
                 const AudioTrack& mic, double offset, double seconds, const std::atomic_bool& cancel) {
    auto raw = av::open(input, &cancel);
    int videoIndex = av::stream_index(*raw, AVMEDIA_TYPE_VIDEO);
    if (videoIndex < 0)
        throw Error("Cannot finalize a capture without video.");
    auto& video = *raw->streams[videoIndex];
    av::Output mux(output);
    auto& copy = *mux.copy(video);
    av::Graph graph;
    auto* sink = capture_audio(graph, desktop, mic, offset, seconds);
    auto audio = sink ? std::make_unique<av::Encoder>(sink, av::Codec{"aac", 160000}, &mux) : nullptr;
    mux.start();

    const auto origin = raw->start_time == AV_NOPTS_VALUE ? 0
        : av_rescale_q(raw->start_time, {1, AV_TIME_BASE}, video.time_base);
    auto base = sink ? av_buffersink_get_time_base(sink) : AVRational{1, 1};
    auto frame = av::frame();
    auto packet = av::packet();
    bool haveAudio = sink && av::read(sink, frame.get());
    int result;
    while ((result = av_read_frame(raw.get(), packet.get())) >= 0) {
        av::check_cancel(cancel);
        if (packet->stream_index == videoIndex) {
            if (packet->pts != AV_NOPTS_VALUE)
                packet->pts -= origin;
            if (packet->dts != AV_NOPTS_VALUE)
                packet->dts -= origin;
            const auto time = packet->dts == AV_NOPTS_VALUE ? packet->pts : packet->dts;
            while (haveAudio && av_compare_ts(frame->pts, base, time, video.time_base) <= 0) {
                av::check_cancel(cancel);
                audio->push(frame.get());
                haveAudio = av::read(sink, frame.get());
            }
            mux.write(packet.get(), video.time_base, copy);
        }
        av_packet_unref(packet.get());
    }
    if (result != AVERROR_EOF)
        av::check(result, "Cannot read the captured video");
    while (haveAudio) {
        av::check_cancel(cancel);
        audio->push(frame.get());
        haveAudio = av::read(sink, frame.get());
    }
    if (audio)
        audio->finish();
    mux.finish();
}
} // namespace cc
