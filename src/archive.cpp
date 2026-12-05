#include "archive.h"
#include <fstream>
#include <chrono>
#include <iomanip>
#include <objbase.h>

namespace cc {
static bool job_name(const std::wstring& name) {
    GUID id{};
    return name.size() == 38 && name.front() == L'{' && name.back() == L'}' &&
           SUCCEEDED(CLSIDFromString(name.c_str(), &id));
}
void mark_exported(const fs::path& job) {
    std::ofstream(job / L"clipcam.complete").put('\n');
}
void expire_exports(const fs::path& source, const fs::path& latest) noexcept {
    try {
        auto root = cache_dir();
        for (const auto& entry : fs::directory_iterator(root)) {
            auto dir = entry.path();
            if (dir == source.parent_path() || dir == latest.parent_path() ||
                !job_name(dir.filename().wstring()))
                continue;
            auto attr = GetFileAttributesW(dir.c_str());
            if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY) ||
                attr & FILE_ATTRIBUTE_REPARSE_POINT)
                continue;
            std::error_code ec;
            auto marker = dir / L"clipcam.complete";
            auto time = fs::last_write_time(marker, ec);
            if (ec || fs::file_time_type::clock::now() - time < std::chrono::days(7))
                continue;
            // Delete only files created by this app. Preserve files added by the user.
            for (auto name : {L"Source.mp4", L"ClipCam.mp4", L"gpu.mp4", L"audio.pcm", L"recording.mkv",
                              L"record.log", L"fallback.log", L"fit.log", L"analysis.log", L"av1-pass-0.log",
                              L"probe.txt", L"gpu.log", L"mux.log", L"clipcam.complete"})
                fs::remove(dir / name, ec);
            fs::remove(dir, ec);
        }
    } catch (...) { /* Cache maintenance cannot invalidate a completed export. */
    }
}
// The index contains only validated capture IDs and fixed filenames.
void remember_recording(const LastRecording& r) {
    if (r.source.empty() || r.output.empty() || r.seconds <= 0)
        return;
    auto root = cache_dir(), temp = root / L"last.tmp", index = root / L"last.txt";
    std::ofstream f(temp);
    if (!f)
        return;
    f << r.source.parent_path().filename().string() << '\n'
      << r.output.parent_path().filename().string() << '\n'
      << r.output.filename().string() << '\n'
      << std::setprecision(15) << r.seconds << '\n';
    f.close();
    if (f)
        MoveFileExW(temp.c_str(), index.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}
LastRecording read_recording() {
    auto root = cache_dir();
    std::ifstream f(root / L"last.txt");
    std::string src, out, name;
    double seconds{};
    if (!(f >> src >> out >> name >> seconds) || seconds <= 0 ||
        (name != "Source.mp4" && name != "ClipCam.mp4"))
        return {};
    auto a = fs::path(src), b = fs::path(out);
    if (!job_name(a.wstring()) || !job_name(b.wstring()))
        return {};
    LastRecording r{root / a / L"Source.mp4", root / b / name, seconds};
    if (!fs::is_regular_file(r.output) || !fs::is_regular_file(r.source))
        return {};
    return r;
}
} // namespace cc
