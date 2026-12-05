#include "ink.h"
#include "child_process.h"
#include <objidl.h>
#include <gdiplus.h>
#include <cmath>

namespace cc {
using namespace Gdiplus;
// The two mask channels describe disjoint subpixel areas. Blend each paint with
// the screenshot once, including along the antialiased inside edge of the stroke.
static ARGB shape_pixel(unsigned border, unsigned interior, const InkStyle& ink) {
    unsigned a = border * ink.outline.alpha(), b = interior * ink.fill.alpha();
    auto channel = [&](unsigned outline, unsigned fill) { return (a * outline + b * fill + 32512) / 65025; };
    auto o = ink.outline.color, f = ink.fill.color;
    return ((a + b + 127) / 255 << 24) | (channel(GetRValue(o), GetRValue(f)) << 16) |
           (channel(GetGValue(o), GetGValue(f)) << 8) | channel(GetBValue(o), GetBValue(f));
}
static void fill_and_outline(Graphics& scene, GraphicsPath& path, Box box, const InkStyle& ink) {
    Rect clip;
    scene.GetVisibleClipBounds(&clip);
    const int margin = (ink.width + 1) / 2 + 1;
    Rect region(box.l - margin, box.t - margin, box.width() + 2 * margin, box.height() + 2 * margin);
    if (!region.Intersect(clip))
        return;
    const auto borderPixel = shape_pixel(255, 0, ink), fillPixel = shape_pixel(0, 255, ink);
    const bool borderConsumesInterior = ink.width >= std::min(box.width(), box.height());
    SolidBrush interior(borderConsumesInterior ? Color(255, 255, 0, 0) : Color(255, 0, 255, 0));
    Pen border(Color(255, 255, 0, 0), float(ink.width));
    border.SetLineJoin(LineJoinRound);
    // Reuse one strip of scratch space even for a full-monitor shape.
    const int rows = std::min(128, region.Height);
    auto pixels = std::make_unique_for_overwrite<ARGB[]>(size_t(region.Width) * rows);
    for (int y = region.Y; y < region.GetBottom(); y += rows) {
        int height = std::min(rows, region.GetBottom() - y);
        auto bytes = reinterpret_cast<BYTE*>(pixels.get());
        {
            Bitmap mask(region.Width, height, region.Width * 4, PixelFormat32bppPARGB, bytes);
            Graphics paint(&mask);
            if (paint.Clear(Color(0, 0, 0, 0)) != Ok)
                throw Error("Cannot prepare the shape layer.");
            paint.TranslateTransform(float(-region.X), float(-y));
            paint.SetSmoothingMode(SmoothingModeAntiAlias);
            if (paint.FillPath(&interior, &path) != Ok || paint.DrawPath(&border, &path) != Ok)
                throw Error("Cannot render the shape.");
        }
        for (size_t i = 0; i < size_t(region.Width) * height; ++i) {
            auto& pixel = pixels[i];
            unsigned red = (pixel >> 16) & 255, green = (pixel >> 8) & 255;
            if (red == 255)
                pixel = borderPixel;
            else if (green == 255)
                pixel = fillPixel;
            else if (red || green)
                pixel = shape_pixel(red, green, ink);
            else
                pixel = 0;
        }
        Bitmap layer(region.Width, height, region.Width * 4, PixelFormat32bppPARGB, bytes);
        if (scene.DrawImage(&layer, Rect(region.X, y, region.Width, height), 0, 0, region.Width, height,
                            UnitPixel) != Ok)
            throw Error("Cannot composite the shape.");
    }
}
static void render(Graphics& g, const Stroke& s) {
    if (s.points.empty())
        return;
    const auto& outline = s.style.outline;
    const auto& fill = s.style.fill;
    int width = s.style.width;
    Color color(outline.alpha(), GetRValue(outline.color), GetGValue(outline.color),
                GetBValue(outline.color));
    Pen pen(color, float(width));
    pen.SetLineJoin(LineJoinRound);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    Point a = s.points.front(), b = s.points.back();
    Box box = between(a, b);
    if (a.x == b.x && a.y == b.y && s.points.size() <= 2) {
        SolidBrush brush(color);
        g.FillEllipse(&brush, a.x - width / 2, a.y - width / 2, width, width);
        return;
    }
    if (s.tool == Tool::Rectangle || s.tool == Tool::Ellipse) {
        GraphicsPath path;
        Rect rect(box.l, box.t, box.width(), box.height());
        if (s.tool == Tool::Rectangle)
            path.AddRectangle(rect);
        else
            path.AddEllipse(rect);
        const bool translucentBorder = outline.alpha() < 255 && fill.alpha();
        if (box.valid() && outline.alpha() &&
            (translucentBorder || width >= std::min(box.width(), box.height()))) {
            fill_and_outline(g, path, box, s.style);
            return;
        }
        if (fill.alpha()) {
            SolidBrush brush(
                Color(fill.alpha(), GetRValue(fill.color), GetGValue(fill.color), GetBValue(fill.color)));
            g.FillPath(&brush, &path);
        }
        if (outline.alpha())
            g.DrawPath(&pen, &path);
        return;
    }
    if (s.tool == Tool::Pen) {
        // Point storage uses native integer coordinates. Draw it as a single joined path.
        GraphicsPath path;
        for (size_t i = 1; i < s.points.size(); ++i)
            path.AddLine(s.points[i - 1].x, s.points[i - 1].y, s.points[i].x, s.points[i].y);
        g.DrawPath(&pen, &path);
        return;
    }
    GraphicsPath path;
    path.AddLine(a.x, a.y, b.x, b.y);
    if (s.tool == Tool::Arrow) {
        double angle = std::atan2(double(b.y - a.y), double(b.x - a.x));
        double length = std::min(std::hypot(b.x - a.x, b.y - a.y) * 0.48, 8.0 + 2.2 * width);
        path.StartFigure();
        path.AddLine(int(b.x - length * std::cos(angle - .48)), int(b.y - length * std::sin(angle - .48)),
                     b.x, b.y);
        path.AddLine(b.x, b.y, int(b.x - length * std::cos(angle + .48)),
                     int(b.y - length * std::sin(angle + .48)));
    }
    g.DrawPath(&pen, &path);
}
void draw_ink(HDC dc, const std::vector<Stroke>& strokes, Point origin, Box clip) {
    if (strokes.empty())
        return;
    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.TranslateTransform(float(-origin.x), float(-origin.y));
    g.SetClip(Rect(clip.l, clip.t, clip.width(), clip.height()));
    for (auto& stroke : strokes)
        render(g, stroke);
}
void draw_stroke(HDC dc, const Stroke& s, Box clip) {
    if (!clip.valid())
        return;
    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetClip(Rect(clip.l, clip.t, clip.width(), clip.height()));
    render(g, s);
}
void draw_segment(HDC dc, Point from, Point to, COLORREF c, int width) {
    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    Pen pen(Color(255, GetRValue(c), GetGValue(c), GetBValue(c)), float(width));
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    g.DrawLine(&pen, from.x, from.y, to.x, to.y);
}
void draw_ink_sample(HDC dc, Box b, const InkStyle& style, bool fill) {
    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetClip(Rect(b.l, b.t, b.width(), b.height()));
    const auto& paint = fill ? style.fill : style.outline;
    Color color(paint.alpha(), GetRValue(paint.color), GetGValue(paint.color), GetBValue(paint.color));
    float mid = (b.t + b.b) * .5f, x = b.l + b.width() * .1f, w = b.width() * .8f,
          amplitude = b.height() * .35f;
    GraphicsPath path;
    auto wave = [&](float y) {
        path.AddBezier(x, y, x + w * .17f, y - amplitude, x + w * .32f, y - amplitude, x + w * .5f, y);
        path.AddBezier(x + w * .5f, y, x + w * .68f, y + amplitude, x + w * .83f, y + amplitude, x + w, y);
    };
    if (fill) {
        float half = b.height() * .13f;
        wave(mid - half);
        path.Reverse();
        path.AddLine(x, mid - half, x, mid + half);
        wave(mid + half);
        path.CloseFigure();
        SolidBrush brush(color);
        g.FillPath(&brush, &path);
    } else {
        wave(mid);
        Pen pen(color, float(style.width));
        pen.SetStartCap(LineCapRound);
        pen.SetEndCap(LineCapRound);
        g.DrawPath(&pen, &path);
    }
}
std::unique_ptr<Surface> crop(const Surface& source, Box b, const std::vector<Stroke>& ink) {
    auto out = std::make_unique<Surface>(b.width(), b.height());
    if (!BitBlt(out->dc, 0, 0, out->width, out->height, source.dc, b.l, b.t, SRCCOPY))
        throw Error("Cannot crop the screenshot.");
    draw_ink(out->dc, ink, {b.l, b.t}, b);
    GdiFlush();
    return out;
}
} // namespace cc
