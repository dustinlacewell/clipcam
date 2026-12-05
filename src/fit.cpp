#include "fit.h"
#include "media_av.h"
#include <algorithm>
#include <cmath>

namespace cc {
Budget plan(Media m, double seconds, uint64_t limit, double reserve) {
    if (!(seconds > 0) || !std::isfinite(seconds) || m.width <= 0 || m.height <= 0 || limit < 4096)
        throw Error("Invalid export size or duration.");
    double total = std::min(50000.0, limit * 8.0 * reserve / (1000.0 * seconds));
    int audio = m.audio ? std::clamp(int(total * 0.10), 12, 128) : 0;
    if (m.audio && total < 32)
        audio = 8;
    int rate = std::max(1, int(total) - audio);
    double fps = std::min(m.fps > 0 ? m.fps : 30.0, rate >= 500 ? 60.0 : rate >= 120 ? 30.0 : 10.0);
    // Scale down in both axes. Keep small text at native resolution when the budget permits.
    double scale = std::min(1.0, std::sqrt(rate * 1000.0 / (m.width * double(m.height) * fps * 0.075)));
    return {rate, audio, std::max(2, int(m.width * scale) / 2 * 2),
            std::max(2, int(m.height * scale) / 2 * 2), fps};
}
Media probe(const fs::path& input) {
    auto media = av::open(input);
    auto video = av::stream_index(*media, AVMEDIA_TYPE_VIDEO);
    if (video < 0 || media->duration <= 0)
        throw Error("The capture has no readable video frames.");
    auto* stream = media->streams[video];
    const auto& parameters = *stream->codecpar;
    if (!parameters.width || !parameters.height)
        throw Error("The capture has no readable video frames.");
    auto rate = stream->avg_frame_rate;
    return {media->duration / double(AV_TIME_BASE), rate.den > 0 ? av_q2d(rate) : 0,
            parameters.width, parameters.height, av::stream_index(*media, AVMEDIA_TYPE_AUDIO) >= 0};
}
struct ClipEncoding {
    int width, height;
    std::string frameRate;
    av::Codec video;
    av::Codec audio;
    int audioRate{}, channels{};
};
static std::string encode_clip(const fs::path& input, const fs::path& output, double start, double length,
                               const ClipEncoding& settings, const std::atomic_bool& cancel,
                               const wchar_t* stage, const FitProgress& progress) {
    av::check_cancel(cancel);
    auto media = av::open(input, &cancel);
    const auto first = std::to_string(av::start_time(*media) + start);
    const auto end = std::to_string(av::start_time(*media) + start + length);
    auto trim = "trim=start=" + first + ":end=" + end + ",setpts=PTS-STARTPTS";
    auto scale = ",scale=" + std::to_string(settings.width) + ":" + std::to_string(settings.height) +
                 ":flags=lanczos,setsar=1,format=yuv420p";
    if (!settings.frameRate.empty())
        trim += ",fps=fps=" + settings.frameRate + ":round=up";

    av::Graph graph;
    auto* picture = graph.chain(graph.movie(input, false, start), false, trim + scale);
    AVFilterContext* sound = nullptr;
    if (settings.audio.name) {
        auto sample = std::string_view(settings.audio.name) == "libopus" ? "flt" : "fltp";
        auto filters = "atrim=start=" + first + ":end=" + end + ",asetpts=PTS-STARTPTS,aformat=sample_fmts=" +
                       sample + ":sample_rates=" + std::to_string(settings.audioRate) +
                       ":channel_layouts=" + (settings.channels == 1 ? "mono" : "stereo");
        sound = graph.chain(graph.movie(input, true, start), true, filters);
    }
    graph.ready();
    int last = 0;
    if (progress)
        progress(stage, last);
    return av::encode(picture, settings.video, sound, settings.audio, output, cancel, nullptr, [&](double time) {
        auto percent = std::clamp(int(time / length * 100), 0, 99);
        if (progress && percent > last)
            progress(stage, last = percent);
    });
}
static bool fits(const fs::path& p, uint64_t limit) {
    auto n = fs::file_size(p);
    return n > 0 && n < limit;
}
// At extreme durations the audio packets alone can exceed the cap. Keep the source
// and span the full trim range with a bounded number of pictures in the upload copy.
static fs::path sparse_export(const fs::path& input, const fs::path& work, Media m, double start,
                              double length, uint64_t limit, const std::atomic_bool& cancel, bool* silent,
                              const FitProgress& progress) {
    auto partial = work / L"fitting.mp4", finished = work / L"ClipCam.mp4";
    int count = std::max(1, int(std::min(limit / 1800.0, std::ceil(length * std::max(1.0, m.fps)))));
    bool audio = m.audio;
    for (;;) {
        double scale = std::min({1.0, 256.0 / m.width, 192.0 / m.height});
        int w = std::max(2, int(m.width * scale) / 2 * 2), h = std::max(2, int(m.height * scale) / 2 * 2);
        // A rational frame rate avoids rounding sub-Hz rates to zero.
        auto rate = std::to_string(count * 1000LL) + "/" +
                    std::to_string(std::max(1LL, std::llround(length * 1000)));
        ClipEncoding settings{w, h, rate, {"libx264", 0, {{"preset", "slow"}, {"crf", "36"}}}, {}, 8000, 1};
        if (audio)
            settings.audio = {"libopus", 6000, {{"application", "voip"}, {"frame_duration", "60"}}};
        encode_clip(input, partial, start, length, settings, cancel, L"Compressing", progress);
        if (fits(partial, limit)) {
            auto exported = probe(partial);
            if (std::abs(exported.seconds - length) > std::max(.25, length * 0.00001))
                throw Error("Cannot verify the full export duration.");
            fs::rename(partial, finished);
            if (silent)
                *silent = m.audio && !audio;
            return finished;
        }
        if (audio && (length * 750 > limit * .75 || count == 1)) {
            audio = false;
            continue;
        }
        if (count == 1)
            throw Error("The size limit is too small for the MP4 container.");
        count = std::max(1, count / 3);
    }
}
fs::path fit(const fs::path& input, const fs::path& work, Range range, const std::atomic_bool& cancel,
             uint64_t limit, bool* silentFallback, FitProgress progress) {
    if (silentFallback)
        *silentFallback = false;
    auto m = probe(input);
    double end = range.end == 0 ? m.seconds : std::min(range.end, m.seconds);
    double length = end - range.start;
    if (range.start < 0 || !(length > 0))
        throw Error("The trim range is empty.");
    auto partial = work / L"fitting.mp4", finished = work / L"ClipCam.mp4";
    double reserve = 0.94;
    for (int attempt = 0; attempt < 6 && (!m.audio || limit * 8.0 / length >= 12000); ++attempt) {
        Budget b = plan(m, length, limit, reserve);
        bool qualityAttempt = attempt == 0 && b.video_kbps >= 500;
        if (qualityAttempt) {
            b.width = std::max(2, m.width / 2 * 2);
            b.height = std::max(2, m.height / 2 * 2);
            b.fps = m.fps > 0 ? m.fps : 30.0;
        }
        // Shrink frame and sample-table overhead as the available bytes per second fall.
        double fps = qualityAttempt
                         ? b.fps
                         : std::min(b.fps, std::max(1.0 / 86400, limit * reserve / (90.0 * length)));
        // libaom handles tiny frames too. SVT requires at least 64x64.
        bool svt = b.width >= 64 && b.height >= 64 && b.width <= 8192 && b.height <= 4320 &&
                   (qualityAttempt || b.video_kbps >= 1800) && attempt < 5;
        ClipEncoding settings{b.width, b.height, fps + 0.001 < m.fps ? std::to_string(fps) : "",
                              {svt ? "libsvtav1" : "libaom-av1", qualityAttempt ? 0 : b.video_kbps * 1000LL},
                              {}, b.audio_kbps < 32 ? 8000 : 48000, b.audio_kbps < 48 ? 1 : 2};
        if (svt)
            settings.video.options = {{"preset", "5"}, {"svtav1-params", "lp=6:tune=0"}};
        else
            settings.video.options = {{"cpu-used", "5"}, {"row-mt", "1"}, {"threads", "6"}};
        if (qualityAttempt)
            settings.video.options.push_back({"crf", "30"});
        if (m.audio)
            settings.audio = {"aac", b.audio_kbps * 1000LL};

        if (!qualityAttempt && !svt) {
            auto analysis = settings;
            analysis.audio = {};
            analysis.video.flags = AV_CODEC_FLAG_PASS1;
            settings.video.stats = encode_clip(input, {}, range.start, length, analysis, cancel, L"Analyzing", progress);
            if (settings.video.stats.empty())
                throw Error("The encoder did not produce analysis data.");
            settings.video.flags = AV_CODEC_FLAG_PASS2;
        }
        encode_clip(input, partial, range.start, length, settings, cancel, L"Compressing", progress);
        if (fits(partial, limit)) {
            auto exported = probe(partial);
            if (exported.audio != m.audio || std::abs(exported.seconds - length) > std::max(0.25, 2.0 / fps))
                throw Error("Export verification failed. The original is in the capture folder.");
            fs::rename(partial, finished);
            return finished;
        }
        if (!qualityAttempt)
            reserve *= std::min(0.80, 0.92 * limit / fs::file_size(partial));
    }
    return sparse_export(input, work, m, range.start, length, limit, cancel, silentFallback, progress);
}
} // namespace cc
