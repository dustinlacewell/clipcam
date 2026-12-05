#pragma once
#include "geometry.h"
#include <windows.h>

namespace cc {
enum class Mode { Region, Window, Screen };
struct Target {
    Box desktop;
    HWND window{};
    Mode mode{Mode::Region};
};
} // namespace cc
