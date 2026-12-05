#include "audio.h"
#include "fit.h"
#include <cmath>
#include <fstream>
#include <iostream>
#include <numbers>
using namespace cc;

static void require(bool value, const char* msg) {
    if (!value)
        throw Error(msg);
}
static double phase(int frame, int frequency) {
    return 2 * std::numbers::pi * frame * frequency / 48000;
}
static void tone(const AudioTrack& track, int frequency) {
    std::ofstream file(track.file, std::ios::binary);
    for (int i = 0; i < 48000; ++i) {
        int16_t sample = int16_t(5000 * std::sin(phase(i, frequency)));
        for (int channel = 0; channel < track.channels; ++channel)
            file.write(reinterpret_cast<const char*>(&sample), sizeof(sample));
    }
}
static bool audible(const fs::path& path, int frequency) {
    std::ifstream in(path, std::ios::binary);
    in.seekg(9600 * sizeof(int16_t));
    double x = 0, y = 0;
    for (int i = 0; i < 9600; ++i) {
        int16_t sample{};
        require(bool(in.read(reinterpret_cast<char*>(&sample), sizeof(sample))), "short decoded audio");
        x += sample * std::cos(phase(i, frequency));
        y += sample * std::sin(phase(i, frequency));
    }
    return std::hypot(x, y) / 9600 > 300;
}
int main() {
    auto dir = new_job();
    try {
        AudioControls controls;
        controls.set(DesktopAudio);
        auto desktopGeneration = controls.desktop.generation.load();
        controls.set(DesktopAudio | Microphone);
        require(controls.desktop.generation == desktopGeneration && (controls.mic.generation.load() & 1),
                "independent toggle");
        controls.set(0);
        RecordingAudio silent(dir, controls);
        silent.finish();
        require(!silent.desktop.recorded && !silent.mic.recorded && !fs::exists(silent.mic.file) &&
                    !fs::exists(silent.desktop.file),
                "muted recording opens no audio files");
        AudioTrack desktop{dir / L"desktop.pcm", 2}, mic{dir / L"mic.pcm", 1};
        tone(desktop, 400);
        tone(mic, 1000);
        std::atomic_bool cancel{};
        for (unsigned mask = 0; mask < 4; ++mask) {
            desktop.recorded = mask & DesktopAudio;
            mic.recorded = mask & Microphone;
            Args cmd{
                L"-v", L"error", L"-y", L"-f", L"lavfi", L"-i", L"color=size=64x64:rate=20:duration=0.8"};
            auto mux = audio_mux_args(desktop, mic, .1, .8);
            cmd.insert(cmd.end(), mux.begin(), mux.end());
            auto output = dir / L"result.mp4";
            cmd.insert(cmd.end(), {L"-c:v", L"libx264", output.wstring()});
            run_ffmpeg(cmd, dir, L"mix.log", cancel);
            auto media = probe(output, dir);
            require(media.audio == bool(mask) && std::abs(media.seconds - .8) < .08,
                    "audio stream and video duration");
            if (mask) {
                auto decoded = dir / L"decoded.pcm";
                run_ffmpeg({L"-v", L"error", L"-y", L"-i", output.wstring(), L"-map", L"0:a", L"-ac", L"1",
                            L"-ar", L"48000", L"-f", L"s16le", decoded.wstring()},
                           dir, L"decode.log", cancel);
                require(audible(decoded, 400) == desktop.recorded && audible(decoded, 1000) == mic.recorded,
                        "export includes exactly the selected sources");
            }
        }
        fs::remove_all(dir);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        std::wcerr << dir << "\n";
        return 1;
    }
}
