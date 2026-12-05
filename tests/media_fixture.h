#pragma once

#include "child_process.h"
#include <array>

namespace cc::fixture {
struct Clip {
    int width, height, fps;
    double seconds;
    int tone{};
    bool lossless{}, noisy{}, longGop{};
};
void video(const fs::path&, Clip);
std::vector<int16_t> mono_audio(const fs::path&);
std::array<int, 3> pixel(const fs::path&, int x, int y);
} // namespace cc::fixture
