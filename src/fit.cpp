#include "fit.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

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
void run_ffmpeg(const Args& args, const fs::path& work, const wchar_t* log, const std::atomic_bool& cancel) {
    if (cancel.load())
        throw Error("Export canceled.");
    Child child(L"ffmpeg.exe", args, work / log, work);
    while (!child.done(100))
        if (cancel.load())
            throw Error("Export canceled.");
    if (child.code() != 0)
        throw Error("FFmpeg failed. See the log in the capture folder.");
}
static void encode_progress(Args args, const fs::path& work, const wchar_t* log,
                            const std::atomic_bool& cancel, double length, const wchar_t* stage,
                            const FitProgress& progress) {
    if (!progress) {
        run_ffmpeg(args, work, log, cancel);
        return;
    }
    if (cancel.load())
        throw Error("Export canceled.");
    args.insert(args.begin(), {L"-progress", L"pipe:1", L"-nostats"});
    progress(stage, 0);
    Child child(L"ffmpeg.exe", args, work / log, work);
    int last = 0;
    while (!child.done(200)) {
        if (cancel.load())
            throw Error("Export canceled.");
        std::ifstream file(work / log);
        std::string line;
        while (std::getline(file, line)) {
            if (line.starts_with("out_time_us=")) {
                try {
                    int percent = std::clamp(int(std::stod(line.substr(12)) / (length * 10000)), 0, 99);
                    if (percent > last) {
                        last = percent;
                        progress(stage, percent);
                    }
                } catch (const std::exception&) {
                }
            }
        }
    }
    if (child.code() != 0)
        throw Error("FFmpeg failed. See the log in the capture folder.");
}
Media probe(const fs::path& input, const fs::path& work) {
    Child child(L"ffprobe.exe",
                {L"-v", L"error", L"-show_entries",
                 L"format=duration:stream=codec_type,width,height,avg_frame_rate", L"-of", L"flat",
                 input.wstring()},
                work / L"probe.txt", work);
    if (!child.done(30000) || child.code() != 0)
        throw Error("Cannot read the recorded video.");
    Media m;
    std::ifstream f(work / L"probe.txt");
    std::string line;
    while (std::getline(f, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        auto key = line.substr(0, eq), value = line.substr(eq + 1);
        if (value.starts_with('"') && value.ends_with('"'))
            value = value.substr(1, value.size() - 2);
        if (key.ends_with(".width"))
            m.width = std::stoi(value);
        if (key.ends_with(".height"))
            m.height = std::stoi(value);
        if (key == "format.duration")
            m.seconds = std::stod(value);
        if (key.ends_with(".codec_type") && value == "audio")
            m.audio = true;
        if (key.ends_with(".avg_frame_rate")) {
            auto slash = value.find('/');
            if (slash != std::string::npos && std::stod(value.substr(slash + 1)) > 0)
                m.fps = std::stod(value) / std::stod(value.substr(slash + 1));
        }
    }
    if (!(m.seconds > 0) || !m.width || !m.height)
        throw Error("The capture has no readable video frames.");
    return m;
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
        auto rate = std::to_wstring(count * 1000LL) + L"/" +
                    std::to_wstring(std::max(1LL, std::llround(length * 1000)));
        auto filter = L"fps=fps=" + rate + L":round=up,scale=" + std::to_wstring(w) + L":" +
                      std::to_wstring(h) + L",setsar=1";
        Args args{L"-v",
                  L"error",
                  L"-y",
                  L"-ss",
                  std::to_wstring(start),
                  L"-t",
                  std::to_wstring(length),
                  L"-i",
                  input.wstring(),
                  L"-map",
                  L"0:v:0",
                  L"-vf",
                  filter,
                  L"-c:v",
                  L"libx264",
                  L"-preset",
                  L"slow",
                  L"-crf",
                  L"36",
                  L"-pix_fmt",
                  L"yuv420p"};
        if (audio)
            args.insert(args.end(), {L"-map", L"0:a:0", L"-c:a", L"libopus", L"-application", L"voip", L"-ac",
                                     L"1", L"-ar", L"8000", L"-b:a", L"6k", L"-frame_duration", L"60"});
        else
            args.push_back(L"-an");
        args.insert(args.end(), {L"-map_metadata", L"-1", L"-movflags", L"+faststart", partial.wstring()});
        encode_progress(args, work, L"fit.log", cancel, length, L"Compressing", progress);
        if (fits(partial, limit)) {
            auto exported = probe(partial, work);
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
    auto m = probe(input, work);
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
        Args args{L"-hide_banner",
                  L"-loglevel",
                  L"error",
                  L"-nostdin",
                  L"-y",
                  L"-ss",
                  std::to_wstring(range.start),
                  L"-i",
                  input.wstring(),
                  L"-t",
                  std::to_wstring(length),
                  L"-map",
                  L"0:v:0",
                  L"-map",
                  L"0:a:0?",
                  L"-map_metadata",
                  L"-1"};
        auto filter = L"scale=" + std::to_wstring(b.width) + L":" + std::to_wstring(b.height) +
                      L":flags=lanczos,setsar=1";
        if (fps + 0.001 < m.fps)
            filter = L"fps=" + std::to_wstring(fps) + L":round=up," + filter;
        // libaom handles tiny frames too. SVT requires at least 64x64.
        bool svt = b.width >= 64 && b.height >= 64 && b.width <= 8192 && b.height <= 4320 &&
                   (qualityAttempt || b.video_kbps >= 1800) && attempt < 5;
        args.insert(args.end(),
                    {L"-vf", filter, L"-pix_fmt", L"yuv420p", L"-c:v", svt ? L"libsvtav1" : L"libaom-av1"});
        if (qualityAttempt)
            args.insert(args.end(), {L"-crf", L"30", L"-b:v", L"0"});
        else
            args.insert(args.end(), {L"-b:v", std::to_wstring(b.video_kbps) + L"k"});
        if (svt)
            args.insert(args.end(), {L"-preset", L"5", L"-svtav1-params", L"lp=6:tune=0"});
        else {
            args.insert(args.end(), {L"-cpu-used", L"5", L"-row-mt", L"1", L"-threads", L"6", L"-passlogfile",
                                     (work / L"av1-pass").wstring()});
            if (!qualityAttempt) {
                Args first = args;
                first.insert(first.end(), {L"-an", L"-pass", L"1", L"-f", L"null", L"NUL"});
                encode_progress(first, work, L"analysis.log", cancel, length, L"Analyzing", progress);
                args.insert(args.end(), {L"-pass", L"2"});
            }
        }
        if (m.audio)
            args.insert(args.end(),
                        {L"-c:a", L"aac", L"-b:a", std::to_wstring(b.audio_kbps) + L"k", L"-ac",
                         b.audio_kbps < 48 ? L"1" : L"2", L"-ar", b.audio_kbps < 32 ? L"8000" : L"48000"});
        args.insert(args.end(), {L"-movflags", L"+faststart", partial.wstring()});
        encode_progress(args, work, L"fit.log", cancel, length, L"Compressing", progress);
        if (fits(partial, limit)) {
            auto exported = probe(partial, work);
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
