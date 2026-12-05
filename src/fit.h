#pragma once
#include "child_process.h"
#include <atomic>
#include <functional>

namespace cc {
constexpr uint64_t upload_limit = 20000000;
struct Media {
    double seconds{}, fps{};
    int width{}, height{};
    bool audio{};
};
struct Range {
    double start{}, end{};
}; // end=0 uses the end of the source
struct Budget {
    int video_kbps, audio_kbps, width, height;
    double fps;
};
Budget plan(Media media, double seconds, uint64_t limit, double reserve);
using FitProgress = std::function<void(const wchar_t*, int)>;
Media probe(const fs::path& input, const fs::path& work);
void run_ffmpeg(const Args&, const fs::path& work, const wchar_t* log, const std::atomic_bool& cancel);
// Returns a finished MP4 in an exclusive job directory, only after checking its size.
fs::path fit(const fs::path& input, const fs::path& work, Range range, const std::atomic_bool& cancel,
             uint64_t limit = upload_limit, bool* silentFallback = nullptr, FitProgress progress = {});
} // namespace cc
