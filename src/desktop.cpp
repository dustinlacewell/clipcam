#include "desktop.h"
#include "child_process.h"
#include <dwmapi.h>

namespace cc {
Surface::Surface(int w, int h) : width(w), height(h) {
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
    dc = CreateCompatibleDC(nullptr);
    bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&pixels), nullptr, 0);
    if (!dc || !bitmap) {
        if (dc)
            DeleteDC(dc);
        if (bitmap)
            DeleteObject(bitmap);
        throw Error("Cannot allocate a capture bitmap.");
    }
    previous = SelectObject(dc, bitmap);
}
Surface::~Surface() {
    SelectObject(dc, previous);
    DeleteObject(bitmap);
    DeleteDC(dc);
}
static Box local(RECT r, Box desktop) {
    return intersect({r.left, r.top, r.right, r.bottom}, desktop).shifted(-desktop.l, -desktop.t);
}
struct WindowSurvey {
    Desktop& desktop;
    HWND exclude;
};
static BOOL CALLBACK collect_window(HWND w, LPARAM param) {
    auto& survey = *reinterpret_cast<WindowSurvey*>(param);
    if (!IsWindowVisible(w) || IsIconic(w) || w == GetShellWindow() || w == GetDesktopWindow())
        return TRUE;
    if (survey.exclude && GetAncestor(w, GA_ROOTOWNER) == survey.exclude)
        return TRUE;
    DWORD cloaked = 0;
    DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    if (cloaked)
        return TRUE;
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(w, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r))) && !GetWindowRect(w, &r))
        return TRUE;
    auto& d = survey.desktop;
    Box b = local(r, d.bounds);
    if (b.valid())
        d.windows.push_back({w, b});
    return TRUE;
}
static BOOL CALLBACK collect_monitor(HMONITOR, HDC, LPRECT r, LPARAM param) {
    auto& d = *reinterpret_cast<Desktop*>(param);
    d.screens.push_back(local(*r, d.bounds));
    return TRUE;
}
void Desktop::refresh_windows(HWND exclude) {
    windows.clear();
    WindowSurvey survey{*this, exclude};
    EnumWindows(collect_window, reinterpret_cast<LPARAM>(&survey));
}
Desktop Desktop::layout() {
    Desktop d;
    int x = GetSystemMetrics(SM_XVIRTUALSCREEN), y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int w = GetSystemMetrics(SM_CXVIRTUALSCREEN), h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    d.bounds = {x, y, x + w, y + h};
    EnumDisplayMonitors(nullptr, nullptr, collect_monitor, reinterpret_cast<LPARAM>(&d));
    return d;
}
Desktop Desktop::freeze() {
    Desktop d = layout();
    auto [x, y, right, bottom] = d.bounds;
    int w = right - x, h = bottom - y;
    d.image = std::make_unique<Surface>(w, h);
    HDC display = GetDC(nullptr);
    BOOL ok = display && BitBlt(d.image->dc, 0, 0, w, h, display, x, y, SRCCOPY | CAPTUREBLT);
    if (display)
        ReleaseDC(nullptr, display);
    if (!ok)
        throw Error("Windows could not read the desktop.");
    GdiFlush();
    d.refresh_windows();
    return d;
}
} // namespace cc
