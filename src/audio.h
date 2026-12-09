#pragma once
#include "audio_options.h"
#include "child_process.h"
#include <atomic>
#include <thread>

namespace cc {
struct AudioDevice {
    std::wstring id, name;
    bool isDefault{};
};
std::vector<AudioDevice> audio_devices(AudioInput);

struct AudioSwitch {
    // Odd generations are on. A quick mute/unmute still invalidates the old stream.
    std::atomic_uint generation{};
    Handle changed{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
    std::wstring deviceId; // Set before the recording starts. Empty uses the Windows default.
    void set(bool on);
};
struct AudioControls {
    AudioSwitch desktop, mic;
    void set(unsigned mask);
};

struct AudioTrack {
    fs::path file;
    int channels{};
    bool recorded{}, failed{};
};
class RecordingAudio {
    Handle stopped{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    int64_t start{}, end{};
    std::thread desktopThread, micThread;
    void run(AudioTrack&, const AudioSwitch&, AudioInput);

  public:
    AudioTrack desktop, mic;
    RecordingAudio(const fs::path& work, const AudioControls&);
    ~RecordingAudio();
    void finish();
    double seconds() const {
        return (end - start) / 1e7;
    }
};
void mux_capture(const fs::path& input, const fs::path& output, const AudioTrack& desktop,
                 const AudioTrack& mic, double offset, double seconds, const std::atomic_bool& cancel);
} // namespace cc
