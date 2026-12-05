#include "record.h"
#include "recording_hud.h"
#include "selection_handles.h"
#include "review_geometry.h"
#include <iostream>
#include <cmath>
using namespace cc;
static void require(bool value, const char* msg) {
    if (!value)
        throw Error(msg);
}
static void contracts() {
    Box reviewBounds{0, 0, 800, 600};
    require(review_resize_grip(reviewBounds, {0, 0}, 12) == (Left | Top) &&
                review_resize_grip(reviewBounds, {799, 599}, 12) == (Right | Bottom) &&
                review_resize_grip(reviewBounds, {400, 4}, 12) == Top &&
                review_resize_grip(reviewBounds, {4, 300}, 12) == Left &&
                review_resize_grip(reviewBounds, {400, 300}, 12) == 0,
            "review edges and corners provide resize grips");
    auto resized = resize_review_window({-800, 20, 0, 620}, {500, 500}, Left | Top, 480, 360);
    require(resized.l == -480 && resized.t == 260 && resized.r == 0 && resized.b == 620,
            "review resizing preserves anchored edges and minimum size");
    resized = resize_review_window({-800, 20, 0, 620}, {120, 80}, Right | Bottom, 480, 360);
    require(resized.l == -800 && resized.t == 20 && resized.r == 120 && resized.b == 700,
            "review bottom-right resizing follows the pointer");
    auto wide = centered_video({0, 0, 1000, 600}, 16, 9);
    require(wide.l == 0 && wide.r == 1000 && wide.t == 19 && wide.b == 581, "wide video centered vertically");
    auto tall = centered_video({0, 0, 1000, 600}, 9, 16);
    require(tall.l == 331 && tall.r == 668 && tall.t == 0 && tall.b == 600,
            "tall video centered horizontally");
    Box display{-1920, -200, 0, 880}, work{-1920, -200, 0, 840};
    auto review = centered_review_window(display, work, 980, 720);
    require(review.l == -1450 && review.t == -20 && review.width() == 980 && review.height() == 720,
            "review opens at the center of a secondary display");
    review = centered_review_window(display, work, 980, 1080);
    require(review.t == work.t && review.b == work.b, "review fits above the taskbar");
    for (int dpi : {96, 120, 144, 192}) {
        for (int time : {170, 173}) {
            ReviewTimelineLayout timeline({100, 0, 200, 80}, 170, 173, time, dpi);
            require(timeline.trimStart.r == 170 && timeline.trimEnd.l == 173,
                    "trim handles mark the range with their inside edges");
            require(timeline.playhead.y == (timeline.track.t + timeline.track.b) / 2,
                    "playhead stays centered on the track");
            int handleY = timeline.playhead.y - timeline.hoverRadius - 1;
            require(timeline.hit({169, handleY}) == TrimStart &&
                        timeline.hit({171, handleY}) == TimelineTrack &&
                        timeline.hit({173, handleY}) == TrimEnd &&
                        timeline.hit(timeline.playhead) == Playhead,
                    "each handle and the selected track can be grabbed independently");
        }
    }
    auto badge = centered_badge(display, 100);
    require(badge.l == -1010 && badge.t == 290, "countdown centered on selected display");
    auto dock = stop_bar_bounds(display, work, 76, 38, 8);
    require(dock.t == work.t + 8 && dock.l == -998, "full screen stop stays inside work area");
    dock = stop_bar_bounds({-1800, 0, -1600, 200}, work, 76, 38, 8);
    require(dock.b == -8, "stop outside region when space above");
    dock = stop_bar_bounds({-30, -200, 10, -140}, work, 76, 38, 8);
    require(dock.t == -132 && dock.r == work.r, "stop below region and inside monitor");
    Box limits{-1920, -100, 2560, 1440}, box{-20, -10, 120, 60};
    for (int dpi : {96, 144, 192}) {
        SelectionHandles handles({-200, -100, 200, 180}, dpi);
        for (const auto& h : handles.handles) {
            for (auto p : {h.first, h.bend, h.last}) {
                require(handles.hit(p) == h.grip, "full handle resizes on the indicated axes");
                auto gesture = handles.gesture(p, true);
                require(gesture.grip == h.grip && !gesture.ink, "drawing tools leave resize handles active");
            }
        }
        require(handles.hit({0, -100 - 9 * dpi / 96}) == Top, "edge bar hit padding");
        require(handles.hit({80, 179}) == Bottom, "resize between visible handles");
        require(handles.hit({0, 40}) == Move && handles.hit({-260, -140}) == New, "move and new selection");
        require(handles.gesture({0, 40}, true).ink && !handles.gesture({0, 40}, false).ink,
                "drawing tools draw inside the selection and Select moves it");
        auto outside = handles.gesture({-260, -140}, true);
        require(outside.grip == New && !outside.ink, "drawing tools allow a new region outside a selection");
    }
    SelectionHandles small({0, 0, 15, 13}, 192);
    require(small.hit({7, 6}) == Move && small.hit({14, 12}) == (Right | Bottom),
            "small region center and corner");
    require(SelectionHandles({}, 96).hit({0, 0}) == New, "empty selection");
    auto b = dragged(box, {20, 20}, {-2500, 1700}, Move, limits);
    require(b.l == -1920 && b.b == 1440 && b.width() == 140 && b.height() == 70, "clamped move");
    b = dragged(box, {-20, -10}, {500, 500}, Left | Top, limits);
    require(b.width() == 1 && b.height() == 1, "edge crossing");
    b = dragged({}, {40, 60}, {-90, -80}, New, limits);
    require(b.l == -90 && b.b == 60, "reverse selection");
    auto p = plan({100, 24, 1919, 1079, true}, 100, upload_limit, .94);
    require(p.fps <= 24 && p.width % 2 == 0 && p.height % 2 == 0, "even size and original frame rate");
    require(p.audio_kbps + p.video_kbps <= 1504, "combined bitrate");
    require(quote_arg(L"a b\\") == L"\"a b\\\\\"", "Windows argument quoting");
}
static void encode() {
    auto dir = new_job();
    auto input = dir / L"Source.mp4";
    std::atomic_bool cancel{};
    try {
        run_ffmpeg({L"-hide_banner", L"-loglevel",
                    L"error",        L"-y",
                    L"-f",           L"lavfi",
                    L"-i",           L"testsrc2=size=960x540:rate=30,noise=alls=60:allf=t+u",
                    L"-f",           L"lavfi",
                    L"-i",           L"sine=frequency=400:sample_rate=48000",
                    L"-t",           L"3",
                    L"-c:v",         L"libx264",
                    L"-preset",      L"ultrafast",
                    L"-qp",          L"0",
                    L"-c:a",         L"aac",
                    input.wstring()},
                   dir, L"fixture.log", cancel);
        auto bytes = fs::file_size(input);
        require(bytes >= upload_limit, "fixture must exceed 20 MB");
        auto output = fit(input, dir, {}, cancel);
        auto media = probe(output, dir);
        require(fs::file_size(output) < upload_limit && media.audio && std::abs(media.seconds - 3) < 0.1,
                "finished cap and duration");
        require(fs::file_size(input) == bytes, "original retained");
        std::cout << "Original " << bytes << " bytes, export " << fs::file_size(output) << " bytes.\n";
        fs::create_directory(dir / L"trim");
        auto trimmed = fit(input, dir / L"trim", {0.5, 2.0}, cancel, 160000);
        auto t = probe(trimmed, dir / L"trim");
        require(fs::file_size(trimmed) < 160000 && std::abs(t.seconds - 1.5) < 0.15 && t.audio,
                "tight budget trim");
        auto small = dir / L"small";
        fs::create_directory(small);
        int progressCalls = 0;
        auto recompressed = fit(trimmed, small, {}, cancel, upload_limit, nullptr,
                                [&](const wchar_t*, int) { ++progressCalls; });
        require(recompressed != trimmed && fs::file_size(recompressed) < upload_limit && progressCalls > 0,
                "small files are compressed and report progress");
        std::cout << "Trim " << fs::file_size(trimmed) << " bytes, " << t.seconds << " s.\n";
        auto smooth = dir / L"smooth";
        fs::create_directory(smooth);
        auto smoothSource = smooth / L"Source.mp4";
        run_ffmpeg({L"-v", L"error", L"-f", L"lavfi", L"-i", L"testsrc2=size=320x180:rate=60", L"-t", L"3",
                    L"-c:v", L"libx264", L"-preset", L"ultrafast", L"-qp", L"0", smoothSource.wstring()},
                   smooth, L"fixture.log", cancel);
        auto smoothOutput = fit(smoothSource, smooth, {}, cancel);
        auto smoothMedia = probe(smoothOutput, smooth);
        require(smoothMedia.fps > 59 && fs::file_size(smoothOutput) < fs::file_size(smoothSource) / 2,
                "quality export preserves 60 fps and compresses short clips");
        auto sparse = dir / L"sparse";
        fs::create_directory(sparse);
        auto longClip = sparse / L"Source.mp4";
        run_ffmpeg({L"-v", L"error", L"-f", L"lavfi", L"-i", L"testsrc2=size=96x64:rate=5", L"-f", L"lavfi",
                    L"-i", L"sine=frequency=600", L"-t", L"16", L"-c:v", L"libx264", L"-c:a", L"aac",
                    longClip.wstring()},
                   sparse, L"fixture.log", cancel);
        bool silent = false;
        auto tiny = fit(longClip, sparse, {}, cancel, 11000, &silent);
        auto low = probe(tiny, sparse);
        require(fs::file_size(tiny) < 11000 && std::abs(low.seconds - 16) < .2 && low.audio != silent,
                "full duration at extreme budget");
        fs::remove_all(dir);
    } catch (...) {
        std::wcerr << L"Test artifacts: " << dir << L"\n";
        throw;
    }
}
int main(int argc, char** argv) {
    try {
        contracts();
        if (argc == 2 && std::string(argv[1]) == "--encode")
            encode();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
