#pragma once
#include "desktop.h"
#include <array>
namespace cc {
using CustomColors = std::array<COLORREF, 16>;
enum class Tool { Select, Pen, Rectangle, Ellipse, Line, Arrow };
struct InkPaint {
    COLORREF color;
    int opacity{100};
    bool enabled{true};
    bool operator==(const InkPaint&) const = default;
    BYTE alpha() const {
        return enabled ? BYTE((opacity * 255 + 50) / 100) : 0;
    }
};
struct InkStyle {
    InkPaint outline{RGB(255, 65, 78)};
    InkPaint fill{RGB(255, 65, 78), 100, false};
    int width{4};
    bool operator==(const InkStyle&) const = default;
};
struct Stroke {
    Tool tool;
    InkStyle style;
    std::vector<Point> points;
    bool incremental() const {
        return tool == Tool::Pen && style.outline.alpha() == 255;
    }
};
void draw_ink(HDC dc, const std::vector<Stroke>& strokes, Point origin, Box clip);
void draw_stroke(HDC, const Stroke&, Box clip);
void draw_segment(HDC, Point from, Point to, COLORREF, int width);
void draw_ink_sample(HDC, Box, const InkStyle&, bool fill);
std::unique_ptr<Surface> crop(const Surface&, Box, const std::vector<Stroke>&);
} // namespace cc
