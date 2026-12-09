#pragma once
#include "geometry.h"
#include <windows.h>

namespace cc {
enum class Mode { Region, Window, Screen };
struct Target {
    Box desktop;
    HWND window{};
    Mode mode{Mode::Region};
    Box windowCrop{}; // Optional crop in pixels relative to the visible window frame.
};
} // namespace cc
