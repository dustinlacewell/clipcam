#pragma once
#include "record.h"

namespace cc {
inline Box centered_badge(Box monitor, int size) {
    int x = monitor.l + (monitor.width() - size) / 2, y = monitor.t + (monitor.height() - size) / 2;
    return {x, y, x + size, y + size};
}
inline Box stop_bar_bounds(Box target, Box work, int width, int height, int gap) {
    int x = std::clamp(target.l + (target.width() - width) / 2, work.l, std::max(work.l, work.r - width));
    int y = target.t - height - gap;
    if (y < work.t)
        y = target.b + gap + height <= work.b ? target.b + gap : std::max(work.t, target.t) + gap;
    y = std::clamp(y, work.t, std::max(work.t, work.b - height));
    return {x, y, x + width, y + height};
}
HWND recording_countdown(HWND owner, Target target);
inline constexpr UINT stop_recording_msg = WM_APP + 4;
inline constexpr UINT toggle_audio_msg = WM_APP + 5;
class RecordingHud {
    HWND border{}, bar{}, button{};
    HFONT font{};
    Target target{};
    Box last{}, dock{};
    UINT dpi{};

  public:
    void preview(HWND owner, Target capture);
    void show(HWND owner, Target capture, unsigned audio);
    void set_audio(unsigned audio);
    void refresh();
    void close();
    HMONITOR monitor() const {
        return bar ? MonitorFromWindow(bar, MONITOR_DEFAULTTONEAREST) : nullptr;
    }
};
} // namespace cc
