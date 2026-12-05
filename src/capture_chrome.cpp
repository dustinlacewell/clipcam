#include "capture_chrome.h"
#include <objidl.h>
#include <gdiplus.h>
#include <cmath>

namespace cc::chrome {
using namespace Gdiplus;
namespace lucide {
struct Outline {
    const PointF* points;
    const BYTE* types;
    int count;
};
#include "../assets/lucide/paths.inc"
static const Outline& icon(int id, bool movie, unsigned audio) {
    static const Outline* const modes[]{&scan, &app_window, &monitor};
    static const Outline* const drawing[]{&mouse_pointer_2, &pencil, &square,
                                          &circle,          &slash,  &arrow_up_right};
    if (id >= RegionButton && id <= ScreenButton)
        return *modes[id - RegionButton];
    if (id >= FirstToolButton && id <= LastToolButton)
        return *drawing[id - FirstToolButton];
    switch (id) {
    case MicButton:
        return audio & Microphone ? mic : mic_off;
    case DesktopAudioButton:
        return audio & DesktopAudio ? volume_2 : volume_x;
    case CountdownButton:
        return timer;
    case StopButton:
        return circle_stop;
    case OutlineButton:
        return pen_line;
    case FillButton:
        return paint_bucket;
    case UndoButton:
        return undo_2;
    case SaveButton:
        return save;
    case AcceptButton:
        return movie ? video : copy;
    default:
        return x;
    }
}
} // namespace lucide
static Color color(COLORREF c) {
    return Color(255, GetRValue(c), GetGValue(c), GetBValue(c));
}
static void draw_icon(HDC dc, Box b, const lucide::Outline* outline, COLORREF ink) {
    if (!outline)
        return;
    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.TranslateTransform(float(b.l), float(b.t));
    g.ScaleTransform(b.width() / 24.f, b.height() / 24.f);
    Pen pen(color(ink), 2);
    pen.SetLineJoin(LineJoinRound);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    GraphicsPath path(outline->points, outline->types, outline->count);
    g.DrawPath(&pen, &path);
}
void menu_icon(HDC dc, Box b, MenuIcon icon, COLORREF ink) {
    using namespace lucide;
    static const Outline* const icons[]{nullptr,     &scan,    &video, &circle_stop, &timer,
                                        &hard_drive, &copy,    &save,  &scissors,    &folder_open,
                                        &power,      &log_out, &check};
    draw_icon(dc, b, icons[static_cast<size_t>(icon)], ink);
}
void review_icon(HDC dc, Box b, ReviewIcon icon, COLORREF ink) {
    using namespace lucide;
    static const Outline* const icons[]{&play, &pause, &volume_2, &volume_x, &copy, &save, &minus, &x};
    draw_icon(dc, b, icons[static_cast<size_t>(icon)], ink);
}
void resize_handles(HDC dc, const SelectionHandles& layout) {
    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    GraphicsPath path;
    for (const auto& h : layout.handles) {
        path.StartFigure();
        if (h.first.x != h.bend.x || h.first.y != h.bend.y)
            path.AddLine(h.first.x, h.first.y, h.bend.x, h.bend.y);
        path.AddLine(h.bend.x, h.bend.y, h.last.x, h.last.y);
    }
    Pen pen(color(panel), float(layout.thickness + std::max(2, layout.thickness / 3)));
    pen.SetLineJoin(LineJoinRound);
    pen.SetLineCap(LineCapRound, LineCapRound, DashCapFlat);
    g.DrawPath(&pen, &path);
    pen.SetColor(color(accent));
    pen.SetWidth(float(layout.thickness));
    g.DrawPath(&pen, &path);
}
void plate(HDC dc, Box b, int radius, COLORREF fill, COLORREF outline) {
    if (!b.valid())
        return;
    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    float d = float(std::min({radius * 2, b.width() - 1, b.height() - 1}));
    if (d < 1)
        return;
    float x = b.l + .5f, y = b.t + .5f, w = float(b.width() - 1), h = float(b.height() - 1);
    GraphicsPath path;
    path.AddArc(x, y, d, d, 180, 90);
    path.AddArc(x + w - d, y, d, d, 270, 90);
    path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    path.AddArc(x, y + h - d, d, d, 90, 90);
    path.CloseFigure();
    SolidBrush brush(color(fill));
    Pen pen(color(outline));
    g.FillPath(&brush, &path);
    g.DrawPath(&pen, &path);
}
void button(const DRAWITEMSTRUCT& d, const Tools& s, double scale, bool hot, bool movie) {
    int id = int(d.CtlID);
    Box b{d.rcItem.left, d.rcItem.top, d.rcItem.right, d.rcItem.bottom};
    HDC dc = d.hDC;
    SetDCBrushColor(dc, panel);
    FillRect(dc, &d.rcItem, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    bool disabled = (d.itemState & ODS_DISABLED) != 0, pressed = (d.itemState & ODS_SELECTED) != 0;
    bool active = id == RegionButton + int(s.mode) || id == FirstToolButton + int(s.tool) ||
                  (id == MicButton && (s.audio & Microphone)) ||
                  (id == DesktopAudioButton && (s.audio & DesktopAudio));
    COLORREF fill = panel, fg = RGB(232, 232, 232);
    if (id == StopButton) {
        fill = pressed ? RGB(100, 52, 61) : RGB(66, 40, 47);
        fg = RGB(255, 167, 175);
    } else if (id == AcceptButton) {
        fill = disabled ? RGB(58, 58, 58) : pressed ? RGB(190, 190, 190) : hot ? RGB(245, 245, 245) : accent;
        fg = disabled ? RGB(140, 140, 140) : RGB(25, 25, 25);
    } else if (disabled)
        fg = RGB(120, 120, 120);
    else if (active) {
        fill = RGB(57, 57, 57);
        fg = accent;
    } else if (pressed || hot)
        fill = pressed ? RGB(75, 75, 75) : RGB(52, 52, 52);
    if (fill != panel || (d.itemState & ODS_FOCUS))
        plate(dc, b, int(std::lround(7 * scale)), fill, (d.itemState & ODS_FOCUS) ? accent : fill);
    bool labeled = id == CountdownButton || id == StopButton;
    if (labeled) {
        auto label = id == StopButton ? L"Stop" : s.delay ? std::to_wstring(s.delay) + L"s" : L"Off";
        RECT text = d.rcItem;
        text.left += LONG(std::lround(29 * scale));
        if (id == CountdownButton)
            text.right -= LONG(std::lround(14 * scale));
        int saved = SaveDC(dc);
        SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(d.hwndItem, WM_GETFONT, 0, 0)));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, fg);
        DrawTextW(dc, label.c_str(), -1, &text, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        RestoreDC(dc, saved);
    }
    const auto& outline = lucide::icon(id, movie, s.audio);
    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    float size = float(std::lround(19 * scale));
    if (id == CountdownButton) {
        Pen caret(color(fg), float(scale * 1.5));
        float x = float(b.r - 10 * scale), y = float(b.t + b.height() * .5);
        PointF points[]{{x - float(3 * scale), y - float(scale)},
                        {x, y + float(2 * scale)},
                        {x + float(3 * scale), y - float(scale)}};
        g.DrawLines(&caret, points, 3);
    }
    g.TranslateTransform(b.l + (labeled ? float(7 * scale) : (b.width() - size) / 2),
                         b.t + (b.height() - size) / 2);
    g.ScaleTransform(size / 24, size / 24);
    Pen pen(color(fg), 2);
    pen.SetLineJoin(LineJoinRound);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    GraphicsPath path(outline.points, outline.types, outline.count);
    g.DrawPath(&pen, &path);
    if ((id == OutlineButton || id == FillButton) && !disabled) {
        const auto& paint = id == OutlineButton ? s.ink.outline : s.ink.fill;
        SolidBrush swatch(
            Color(paint.alpha(), GetRValue(paint.color), GetGValue(paint.color), GetBValue(paint.color)));
        Pen rim(color(panel), 1.5f);
        SolidBrush base(color(RGB(160, 166, 175)));
        g.FillEllipse(&base, 16, 16, 9, 9);
        g.FillEllipse(&swatch, 16, 16, 9, 9);
        g.DrawEllipse(&rim, 16, 16, 9, 9);
        if (!paint.alpha())
            g.DrawLine(&rim, 17, 24, 24, 17);
    }
}
} // namespace cc::chrome
