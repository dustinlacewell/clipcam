#pragma once
#include "fit.h"
#include <windows.h>

namespace cc {
inline constexpr UINT review_export_msg = WM_APP + 8;
struct ReviewExport {
    fs::path source;
    double duration{};
    Range range;
    bool save{};
};

class ReviewWindow {
    HWND window{};

  public:
    void open(HWND owner, const fs::path& source, double duration, HMONITOR monitor);
    HMONITOR monitor() const {
        return window ? MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) : nullptr;
    }
    void close();
    void status(const wchar_t* text);
    bool translate(MSG& message) const;
};
} // namespace cc
