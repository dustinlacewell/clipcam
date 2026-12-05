#pragma once
#include "capture_target.h"
#include "fit.h"
#include <functional>
namespace cc {
struct AudioControls;
struct Recording {
    fs::path source;
    unsigned missing_audio{};
};
Recording record(Target target, const fs::path& work, const AudioControls& controls,
                 const std::atomic_bool& stop, const std::atomic_bool& cancel,
                 const std::function<void()>& finalizing);
} // namespace cc
