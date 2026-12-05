#pragma once
#include <windows.h>
#include <algorithm>

namespace cc {
inline void draw_recording_outline(HDC dc, RECT bounds, UINT dpi, bool recording) {
    // Black is the transparent color key. The window region clips painting to the perimeter.
    auto brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc, RGB(0, 0, 0));
    FillRect(dc, &bounds, brush);
    SetDCBrushColor(dc, recording ? RGB(255, 54, 68) : RGB(255, 255, 255));
    int width = bounds.right, height = bounds.bottom;
    int stroke = MulDiv(2, dpi, 96), dash = MulDiv(8, dpi, 96), step = dash + MulDiv(5, dpi, 96);
    for (int x = 0; x < width; x += step) {
        RECT top{x, 0, std::min(x + dash, width), stroke},
            bottom{top.left, height - stroke, top.right, height};
        FillRect(dc, &top, brush);
        FillRect(dc, &bottom, brush);
    }
    for (int y = 0; y < height; y += step) {
        RECT left{0, y, stroke, std::min(y + dash, height)},
            right{width - stroke, left.top, width, left.bottom};
        FillRect(dc, &left, brush);
        FillRect(dc, &right, brush);
    }
}
} // namespace cc
