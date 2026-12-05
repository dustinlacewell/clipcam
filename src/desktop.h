#pragma once
#include <windows.h>
#include "geometry.h"
#include <memory>
#include <vector>

namespace cc {
struct Surface {
    int width, height;
    BITMAPINFO info{};
    HDC dc{};
    HBITMAP bitmap{};
    HGDIOBJ previous{};
    BYTE* pixels{};
    Surface(int width, int height);
    ~Surface();
    Surface(const Surface&) = delete;
    Surface& operator=(const Surface&) = delete;
};
struct WindowBox {
    HWND handle;
    Box bounds;
};
struct Desktop {
    Box bounds; // physical desktop coordinates. All other boxes are canvas-local.
    std::unique_ptr<Surface> image;
    std::vector<WindowBox> windows;
    std::vector<Box> screens;
    static Desktop layout();
    static Desktop freeze();
    void refresh_windows(HWND exclude = nullptr);
};
inline RECT rect(Box b) {
    return {b.l, b.t, b.r, b.b};
}
} // namespace cc
