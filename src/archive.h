#pragma once
#include "child_process.h"
namespace cc {
// Completed exports are disposable cache. Failed jobs never receive a marker.
void mark_exported(const fs::path& job);
void expire_exports(const fs::path& source, const fs::path& latest) noexcept;
struct LastRecording {
    fs::path source, output;
    double seconds{};
};
LastRecording read_recording();
void remember_recording(const LastRecording&);
} // namespace cc
