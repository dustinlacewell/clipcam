#pragma once
#include "capture_target.h"
#include <dwmapi.h>

namespace cc {
inline Box window_frame(HWND window) {
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r))) &&
        !GetWindowRect(window, &r))
        return {};
    return {r.left, r.top, r.right, r.bottom};
}
} // namespace cc
