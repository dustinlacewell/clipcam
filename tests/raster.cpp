#include "ink.h"
#include "recording_outline.h"
#include "capture_chrome.h"
#include "toast_chrome.h"
#include "output.h"
#include <objidl.h>
#include <gdiplus.h>
#include <iostream>
using namespace cc;
static void check(bool pass, const char* why) {
    if (!pass)
        throw Error(why);
}
static void raster() {
    Surface frozen(160, 140);
    PatBlt(frozen.dc, 0, 0, 160, 140, WHITENESS);
    Box region{20, 15, 120, 115};
    auto mark = [](Tool tool, COLORREF color, int width, std::vector<Point> points) {
        InkStyle style;
        style.outline.color = color;
        style.width = width;
        return Stroke{tool, style, std::move(points)};
    };
    std::vector<Stroke> ink{mark(Tool::Rectangle, RGB(255, 0, 0), 4, {{30, 25}, {70, 65}}),
                            mark(Tool::Ellipse, RGB(0, 255, 0), 5, {{80, 25}, {110, 55}}),
                            mark(Tool::Line, RGB(0, 0, 255), 4, {{30, 75}, {90, 75}}),
                            mark(Tool::Arrow, RGB(255, 0, 255), 5, {{35, 90}, {90, 90}}),
                            mark(Tool::Pen, RGB(0, 0, 0), 3, {{75, 100}, {80, 105}, {95, 100}})};
    auto image = crop(frozen, region, ink);
    check(image->width == 100 && image->height == 100, "crop bounds");
    check(GetPixel(image->dc, 10, 30) == RGB(255, 0, 0), "rectangle");
    check(GetPixel(image->dc, 75, 10) == RGB(0, 255, 0), "ellipse");
    check(GetPixel(image->dc, 40, 60) == RGB(0, 0, 255), "line");
    check(GetPixel(image->dc, 66, 75) == RGB(255, 0, 255), "arrow");
    check(GetPixel(image->dc, 60, 90) == RGB(0, 0, 0), "pen");
    check(GetPixel(frozen.dc, 30, 45) == RGB(255, 255, 255), "frozen source is immutable");
    auto work = new_job();
    auto path = work / L"snip.png";
    write_png(path, *image);
    {
        Gdiplus::Bitmap decoded(path.c_str());
        Gdiplus::Color color;
        check(decoded.GetWidth() == 100 && decoded.GetHeight() == 100, "PNG dimensions");
        decoded.GetPixel(40, 60, &color);
        check(color.GetBlue() == 255 && color.GetRed() == 0 && color.GetAlpha() == 255, "opaque PNG pixels");
    }
    fs::remove_all(work);
}
static void paint_settings() {
    Surface frozen(100, 100);
    const Box bounds{0, 0, 100, 100};
    PatBlt(frozen.dc, 0, 0, 100, 100, WHITENESS);
    InkStyle style;
    style.outline = {RGB(0, 0, 255), 100, true};
    style.width = 8;
    style.fill = {RGB(255, 0, 0), 50, true};
    for (auto tool : {Tool::Rectangle, Tool::Ellipse}) {
        Stroke stroke{tool, style, {{15, 15}, {85, 85}}};
        auto painted = crop(frozen, bounds, {stroke});
        auto inside = GetPixel(painted->dc, 50, 50);
        check(GetRValue(inside) == 255 && std::abs(GetGValue(inside) - 127) <= 1 &&
                  GetBValue(inside) == GetGValue(inside),
              "independent fill alpha");
        check(GetPixel(painted->dc, 15, 50) == RGB(0, 0, 255), "opaque outline");
        stroke.style.outline.opacity = 0;
        stroke.style.fill.opacity = 100;
        auto fillOnly = crop(frozen, bounds, {stroke});
        check(GetPixel(fillOnly->dc, 50, 50) == RGB(255, 0, 0) &&
                  GetPixel(fillOnly->dc, 13, 50) == RGB(255, 255, 255),
              "fill-only shape");
        stroke.style.fill.enabled = false;
        auto clear = crop(frozen, bounds, {stroke});
        check(GetPixel(clear->dc, 50, 50) == RGB(255, 255, 255), "no fill");
    }
    style.outline.opacity = 50;
    auto pen = crop(frozen, bounds, {{Tool::Pen, style, {{10, 50}, {40, 50}, {80, 50}}}});
    check(GetPixel(pen->dc, 25, 50) == GetPixel(pen->dc, 40, 50) &&
              std::abs(GetRValue(GetPixel(pen->dc, 40, 50)) - 127) <= 1,
          "pen joins preserve opacity");
    for (bool fill : {false, true}) {
        auto preview = crop(frozen, bounds, {});
        draw_ink_sample(preview->dc, bounds, style, fill);
        auto center = GetPixel(preview->dc, 50, 50);
        check(fill ? GetRValue(center) == 255 && std::abs(GetBValue(center) - 127) <= 1
                   : GetBValue(center) == 255 && std::abs(GetRValue(center) - 127) <= 1,
              "wavy preview color and opacity");
        auto paintedPixels = [&](int width) {
            PatBlt(preview->dc, 0, 0, 100, 100, WHITENESS);
            style.width = width;
            draw_ink_sample(preview->dc, bounds, style, fill);
            GdiFlush();
            int count = 0;
            for (int i = 0; i < 100 * 100; ++i) {
                const BYTE* bgr = preview->pixels + i * 4;
                if (bgr[0] < 250 || bgr[1] < 250 || bgr[2] < 250)
                    ++count;
            }
            return count;
        };
        int thin = paintedPixels(1), thick = paintedPixels(32);
        check(fill ? thin == thick : thick > thin * 4, "thickness changes only the outline preview");
    }
}
static void separate_shape_paints() {
    Surface background(132, 92);
    Box bounds{0, 0, 132, 92};
    PatBlt(background.dc, 0, 0, bounds.width(), bounds.height(), BLACKNESS);
    for (auto tool : {Tool::Rectangle, Tool::Ellipse}) {
        for (int width : {9, 16}) {
            Stroke shape{tool, {}, {{12, 12}, {120, 80}}};
            shape.style.width = width;
            shape.style.outline = {RGB(255, 0, 0), 50};
            shape.style.fill = {RGB(255, 140, 30), 100};
            auto image = crop(background, bounds, {shape});
            auto border = GetPixel(image->dc, 10, 46);
            check(GetRValue(border) >= 126 && GetRValue(border) <= 129 && !GetGValue(border),
                  "outside half of translucent outline");
            check(GetPixel(image->dc, 14, 46) == border, "fill must not tint the inside half of the outline");
            check(GetPixel(image->dc, 66, 46) == shape.style.fill.color, "opaque fill inside the border");

            // Identical translucent paints must meet without a dark seam or a double-painted pixel.
            shape.style.fill = shape.style.outline;
            auto uniform = crop(background, bounds, {shape});
            for (int y = 13; y < 80; ++y)
                for (int x = 13; x < 120; ++x) {
                    double dx = (x - 66) / 54.0, dy = (y - 46) / 34.0;
                    if (tool == Tool::Ellipse && dx * dx + dy * dy > 0.98)
                        continue;
                    check(std::abs(GetRValue(GetPixel(uniform->dc, x, y)) - 128) <= 2,
                          "uniform opacity across the inner edge");
                }
        }
        Stroke tiny{tool, {}, {{50, 40}, {55, 45}}};
        tiny.style.width = 24;
        tiny.style.outline = {RGB(255, 0, 0), 50};
        tiny.style.fill = {RGB(0, 255, 0), 100};
        auto covered = crop(background, bounds, {tiny});
        check(GetGValue(GetPixel(covered->dc, 52, 42)) == 0, "wide border consumes small interior");
    }
    Surface tall(180, 360);
    PatBlt(tall.dc, 0, 0, 180, 360, WHITENESS);
    Stroke oval{Tool::Ellipse, {}, {{25, 15}, {145, 341}}};
    oval.style.outline = {RGB(10, 40, 255), 58};
    oval.style.fill = {RGB(255, 122, 4), 73};
    oval.style.width = 13;
    auto full = crop(tall, {0, 0, 180, 360}, {oval});
    Box region{20, 95, 145, 275};
    auto snip = crop(tall, region, {oval});
    auto preview = crop(tall, {0, 0, 180, 360}, {});
    draw_stroke(preview->dc, oval, region);
    for (int y = region.t; y < region.b; ++y)
        for (int x = region.l; x < region.r; ++x) {
            auto expected = GetPixel(full->dc, x, y);
            check(expected == GetPixel(snip->dc, x - region.l, y - region.t) &&
                      expected == GetPixel(preview->dc, x, y),
                  "cropped and clipped ellipse match across strip boundaries");
        }
}
static void resize_handles() {
    Surface preview(240, 160);
    Box box{20, 20, 220, 140};
    for (int dpi : {96, 144, 192}) {
        PatBlt(preview.dc, 0, 0, preview.width, preview.height, BLACKNESS);
        SelectionHandles layout(box, dpi);
        chrome::resize_handles(preview.dc, layout);
        for (const auto& h : layout.handles)
            for (auto p : {h.first, h.bend, h.last})
                check(GetPixel(preview.dc, p.x, p.y) == chrome::accent, "continuous corner and edge grips");
        check(GetPixel(preview.dc, 120, 22) == chrome::accent, "thick horizontal grip");
        check(GetPixel(preview.dc, 22, 80) == chrome::accent, "thick vertical grip");
        check(GetPixel(preview.dc, 34, 34) == 0 && GetPixel(preview.dc, 120, 80) == 0,
              "open corners and center");
    }
}
static void toast_layouts() {
    for (UINT dpi : {96u, 144u, 192u}) {
        auto px = [dpi](int n) { return MulDiv(n, dpi, 96); };
        ToastLayout layout(px(364), px(112), dpi);
        check(layout.icon.r < layout.title.l && layout.title.r <= layout.dismiss.l &&
                  layout.detail.b <= layout.action.t && layout.progress.r <= layout.card.r &&
                  layout.action.b <= layout.card.b && layout.dismiss.r <= layout.card.r,
              "toast content stays separated at each DPI");
    }
    Surface preview(364, 112);
    PatBlt(preview.dc, 0, 0, preview.width, preview.height, WHITENESS);
    ToastLayout layout(364, 112, 96);
    const std::wstring progress = L"Compressing video", empty;
    draw_toast(preview.dc, layout, 96, {progress, empty, ToastAction::None, 64, 0});
    check(GetPixel(preview.dc, 100, 68) == chrome::accent && GetPixel(preview.dc, 320, 68) == RGB(65, 65, 65),
          "toast progress fill and remaining track");
}
int main() {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    Gdiplus::GdiplusStartup(&token, &input, nullptr);
    int status = 0;
    try {
        Surface outline(96, 64);
        RECT bounds{0, 0, 96, 64};
        for (UINT dpi : {96u, 144u}) {
            for (bool recording : {false, true}) {
                draw_recording_outline(outline.dc, bounds, dpi, recording);
                COLORREF color = recording ? RGB(255, 54, 68) : RGB(255, 255, 255);
                int gap = MulDiv(10, dpi, 96);
                check(GetPixel(outline.dc, 4, 0) == color && GetPixel(outline.dc, 95, 4) == color &&
                          GetPixel(outline.dc, 4, 63) == color && GetPixel(outline.dc, 0, 4) == color,
                      "four outline edges");
                check(GetPixel(outline.dc, gap, 0) == 0 && GetPixel(outline.dc, 0, gap) == 0 &&
                          GetPixel(outline.dc, 48, 32) == 0,
                      "transparent dash gaps and interior");
            }
        }
        raster();
        resize_handles();
        toast_layouts();
        paint_settings();
        separate_shape_paints();
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        status = 1;
    }
    Gdiplus::GdiplusShutdown(token);
    return status;
}
