#include "ink_popover.h"
#include "capture_chrome.h"
#include "child_process.h"
#include <commctrl.h>
#include <commdlg.h>
#include <cmath>
#include <iterator>

namespace cc {
namespace {
enum { Swatch = 1000, Custom = 1100, Opacity, Thickness };
struct Choice {
    const wchar_t* name;
    COLORREF rgb;
};
constexpr Choice choices[]{{L"None", 0},
                           {L"White", RGB(255, 255, 255)},
                           {L"Silver", RGB(177, 185, 196)},
                           {L"Slate", RGB(81, 93, 110)},
                           {L"Black", RGB(0, 0, 0)},
                           {L"Red", RGB(255, 65, 78)},
                           {L"Orange", RGB(255, 145, 50)},
                           {L"Yellow", RGB(255, 218, 76)},
                           {L"Lime", RGB(169, 222, 64)},
                           {L"Green", RGB(45, 181, 108)},
                           {L"Mint", RGB(128, 232, 210)},
                           {L"Cyan", RGB(34, 190, 228)},
                           {L"Blue", RGB(60, 125, 250)},
                           {L"Violet", RGB(139, 103, 244)},
                           {L"Pink", RGB(241, 96, 168)},
                           {L"Brown", RGB(155, 96, 63)}};
constexpr COLORREF textColor = RGB(235, 235, 235);
void solid(HDC dc, RECT rect, COLORREF color) {
    SetDCBrushColor(dc, color);
    FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}
} // namespace
InkPaint& InkPopover::paint() {
    return part == PaintPart::Fill ? ink->fill : ink->outline;
}
int InkPopover::px(int n) const {
    return int(std::lround(n * scale));
}
void InkPopover::open(HWND canvas, HWND button, Box toolbar, Box monitor, double dpiScale, PaintPart which,
                      InkStyle& style, CustomColors& colors) {
    bool toggle = visible() && which == part;
    close();
    if (toggle)
        return;
    ink = &style;
    customColors = &colors;
    part = which;
    anchor = button;
    INITCOMMONCONTROLSEX controlsInit{sizeof(controlsInit), ICC_BAR_CLASSES};
    if (!InitCommonControlsEx(&controlsInit))
        throw Error("Cannot load the ink sliders.");
    int height = part == PaintPart::Outline ? 280 : 230;
    scale = std::min({dpiScale, (monitor.width() - 8.) / 264, (monitor.height() - 8.) / height});
    int w = px(264), h = px(height);
    buffer = std::make_unique<Surface>(w, h);
    RECT a{};
    GetWindowRect(button, &a);
    MapWindowPoints(nullptr, canvas, reinterpret_cast<POINT*>(&a), 2);
    int left = std::clamp(int(a.right) - w, monitor.l + 2, monitor.r - w - 2);
    int top = toolbar.b + px(6);
    if (top + h > monitor.b - 2)
        top = toolbar.t - h - px(6);
    top = std::clamp(top, monitor.t + 2, monitor.b - h - 2);
    window = CreateDialogParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(102), canvas, proc,
                                reinterpret_cast<LPARAM>(this));
    if (!window)
        throw Error("Cannot open the ink palette.");
    font = CreateFontW(-px(13), 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                       L"Segoe UI Variable Text");
    controls();
    HRGN shape = CreateRoundRectRgn(0, 0, w + 1, h + 1, px(20), px(20));
    if (shape && !SetWindowRgn(window, shape, FALSE))
        DeleteObject(shape);
    SetWindowPos(window, HWND_TOP, left, top, w, h, SWP_SHOWWINDOW);
    sync();
    SetFocus(GetDlgItem(window, Opacity));
}
bool InkPopover::close() {
    if (!window)
        return false;
    HWND parent = GetParent(window);
    DestroyWindow(window);
    SetFocus(parent);
    return true;
}
bool InkPopover::navigate(MSG& msg) {
    if (!owns(msg.hwnd))
        return false;
    if (msg.message == WM_KEYDOWN && (msg.wParam == VK_ESCAPE || msg.wParam == VK_RETURN)) {
        close();
        return true;
    }
    return IsDialogMessageW(window, &msg) != FALSE;
}
void InkPopover::controls() {
    auto add = [&](int id, const wchar_t* cls, const wchar_t* name, DWORD style, int x, int y, int w, int h) {
        HWND c =
            CreateWindowW(cls, name, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, px(x), px(y), px(w), px(h),
                          window, reinterpret_cast<HMENU>(INT_PTR(id)), GetModuleHandleW(nullptr), nullptr);
        if (!c)
            throw Error("Cannot create ink palette controls.");
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        return c;
    };
    add(Custom, L"BUTTON", L"Custom color…", BS_OWNERDRAW, 156, 6, 94, 26);
    for (int i = 0; i < int(std::size(choices)); ++i)
        add(Swatch + i, L"BUTTON", choices[i].name, BS_OWNERDRAW, 13 + i % 8 * 30, 40 + i / 8 * 30, 27, 27);
    auto slider = [&](int id, const wchar_t* name, int low, int high, int y) {
        HWND c = add(id, TRACKBAR_CLASSW, name, TBS_HORZ | TBS_NOTICKS, 12, y, 240, 25);
        SendMessageW(c, TBM_SETRANGE, TRUE, MAKELPARAM(low, high));
        SendMessageW(c, TBM_SETPAGESIZE, 0, id == Opacity ? 10 : 4);
    };
    slider(Opacity, L"Opacity", 0, 100, 125);
    if (part == PaintPart::Outline)
        slider(Thickness, L"Thickness", 1, 32, 175);
    int y = part == PaintPart::Outline ? 207 : 157;
    sample = {px(14), px(y), px(250), px(y + 59)};
}
void InkPopover::sync() {
    const auto& p = paint();
    SendDlgItemMessageW(window, Opacity, TBM_SETPOS, TRUE, p.enabled ? p.opacity : 0);
    if (part == PaintPart::Outline)
        SendDlgItemMessageW(window, Thickness, TBM_SETPOS, TRUE, ink->width);
    for (int i = 0; i < int(std::size(choices)); ++i)
        InvalidateRect(GetDlgItem(window, Swatch + i), nullptr, FALSE);
    InvalidateRect(window, nullptr, FALSE);
    InvalidateRect(anchor, nullptr, FALSE);
}
void InkPopover::choose(int id) {
    auto& p = paint();
    if (id == Custom) {
        CHOOSECOLORW c{sizeof(c)};
        c.hwndOwner = window;
        c.lpCustColors = customColors->data();
        c.rgbResult = p.color;
        c.Flags = CC_RGBINIT | CC_FULLOPEN;
        if (!ChooseColorW(&c))
            return;
        p.color = c.rgbResult;
        p.enabled = true;
    } else if (id >= Swatch && id < Swatch + int(std::size(choices))) {
        int index = id - Swatch;
        p.enabled = index != 0;
        if (p.enabled)
            p.color = choices[index].rgb;
    } else
        return;
    sync();
}
void InkPopover::draw_button(const DRAWITEMSTRUCT& d) {
    Box b{d.rcItem.left, d.rcItem.top, d.rcItem.right, d.rcItem.bottom};
    HDC dc = d.hDC;
    solid(dc, d.rcItem, chrome::panel);
    if (d.CtlID == Custom) {
        chrome::plate(dc, b, px(6), RGB(52, 52, 52),
                      (d.itemState & ODS_FOCUS) ? chrome::accent : chrome::edge);
        auto old = SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, textColor);
        RECT r = d.rcItem;
        DrawTextW(dc, L"Custom color…", -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, old);
        return;
    }
    int i = int(d.CtlID) - Swatch;
    if (i < 0 || i >= int(std::size(choices)))
        return;
    auto& p = paint();
    bool active = i ? p.enabled && p.color == choices[i].rgb : !p.enabled;
    if (active || (d.itemState & ODS_FOCUS))
        chrome::plate(dc, b, px(7), chrome::panel, active ? chrome::accent : textColor);
    int pad = px(3);
    b = {b.l + pad, b.t + pad, b.r - pad, b.b - pad};
    chrome::plate(dc, b, px(4), i ? choices[i].rgb : chrome::panel, chrome::edge);
    if (!i) {
        HPEN pen = CreatePen(PS_SOLID, std::max(1, px(2)), RGB(255, 115, 125));
        auto old = SelectObject(dc, pen);
        MoveToEx(dc, b.l + px(3), b.b - px(4), nullptr);
        LineTo(dc, b.r - px(3), b.t + px(3));
        SelectObject(dc, old);
        DeleteObject(pen);
    }
}
void InkPopover::draw(HDC dc) {
    RECT r{};
    GetClientRect(window, &r);
    solid(dc, r, chrome::panel);
    chrome::plate(dc, {0, 0, r.right, r.bottom}, px(10), chrome::panel, chrome::edge);
    auto old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, textColor);
    auto label = [&](const wchar_t* name, int y, bool right = false) {
        RECT line{px(14), px(y), px(250), px(y + 20)};
        DrawTextW(dc, name, -1, &line, DT_SINGLELINE | DT_VCENTER | (right ? DT_RIGHT : DT_LEFT));
    };
    label(part == PaintPart::Outline ? L"Outline" : L"Fill", 9);
    const auto& p = paint();
    label(L"Opacity", 104);
    label((std::to_wstring(p.enabled ? p.opacity : 0) + L"%").c_str(), 104, true);
    if (part == PaintPart::Outline) {
        label(L"Thickness", 154);
        label((std::to_wstring(ink->width) + L" px").c_str(), 154, true);
    }
    SelectObject(dc, old);
    int cell = std::max(1, px(8));
    for (int y = sample.t; y < sample.b; y += cell)
        for (int x = sample.l; x < sample.r; x += cell) {
            bool light = (((x - sample.l) / cell + (y - sample.t) / cell) % 2) == 0;
            solid(dc, {x, y, std::min(x + cell, sample.r), std::min(y + cell, sample.b)},
                  light ? RGB(185, 185, 185) : RGB(142, 142, 142));
        }
    draw_ink_sample(dc, sample, *ink, part == PaintPart::Fill);
}
INT_PTR CALLBACK InkPopover::proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    auto self = reinterpret_cast<InkPopover*>(GetWindowLongPtrW(h, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        self = reinterpret_cast<InkPopover*>(l);
        self->window = h;
        SetWindowLongPtrW(h, DWLP_USER, l);
        return TRUE;
    }
    if (!self)
        return FALSE;
    switch (msg) {
    case WM_ERASEBKGND:
        return TRUE;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(h, &ps);
        if (self->buffer) {
            self->draw(self->buffer->dc);
            RECT r = ps.rcPaint;
            BitBlt(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, self->buffer->dc, r.left, r.top,
                   SRCCOPY);
        }
        EndPaint(h, &ps);
        return TRUE;
    }
    case WM_NOTIFY: {
        auto notice = reinterpret_cast<NMHDR*>(l);
        if (notice->code != NM_CUSTOMDRAW || (notice->idFrom != Opacity && notice->idFrom != Thickness))
            return FALSE;
        auto& d = *reinterpret_cast<NMCUSTOMDRAW*>(l);
        LRESULT result = CDRF_DODEFAULT;
        if (d.dwDrawStage == CDDS_PREPAINT) {
            RECT r{};
            GetClientRect(notice->hwndFrom, &r);
            solid(d.hdc, r, chrome::panel);
            result = CDRF_NOTIFYITEMDRAW;
        } else if (d.dwDrawStage == CDDS_ITEMPREPAINT) {
            RECT thumb{};
            SendMessageW(notice->hwndFrom, TBM_GETTHUMBRECT, 0, reinterpret_cast<LPARAM>(&thumb));
            int cx = (thumb.left + thumb.right) / 2, cy = (thumb.top + thumb.bottom) / 2;
            if (d.dwItemSpec == TBCD_CHANNEL) {
                const int thickness = std::max(2, self->px(3));
                int y = cy - thickness / 2;
                solid(d.hdc, {d.rc.left, y, d.rc.right, y + thickness}, chrome::edge);
                solid(d.hdc, {d.rc.left, y, cx, y + thickness}, chrome::accent);
                result = CDRF_SKIPDEFAULT;
            } else if (d.dwItemSpec == TBCD_THUMB) {
                int radius = std::max(3, self->px(6));
                chrome::plate(d.hdc, {cx - radius, cy - radius, cx + radius + 1, cy + radius + 1}, radius,
                              chrome::accent, GetFocus() == notice->hwndFrom ? textColor : chrome::accent);
                result = CDRF_SKIPDEFAULT;
            }
        }
        SetWindowLongPtrW(h, DWLP_MSGRESULT, result);
        return TRUE;
    }
    case WM_CTLCOLORSTATIC:
        SetDCBrushColor(reinterpret_cast<HDC>(w), chrome::panel);
        return reinterpret_cast<INT_PTR>(GetStockObject(DC_BRUSH));
    case WM_COMMAND:
        if (LOWORD(w) == IDCANCEL || LOWORD(w) == IDOK)
            self->close();
        else if (HIWORD(w) == BN_CLICKED)
            self->choose(LOWORD(w));
        return TRUE;
    case WM_DRAWITEM:
        self->draw_button(*reinterpret_cast<DRAWITEMSTRUCT*>(l));
        return TRUE;
    case WM_HSCROLL: {
        auto control = reinterpret_cast<HWND>(l);
        if (!control)
            return FALSE;
        int pos = int(SendMessageW(control, TBM_GETPOS, 0, 0));
        bool opacity = GetDlgCtrlID(control) == Opacity, wasEnabled = self->paint().enabled;
        if (opacity) {
            self->paint().opacity = pos;
            self->paint().enabled = true;
        } else
            self->ink->width = pos;
        if (opacity && !wasEnabled)
            self->sync();
        else {
            RECT value{self->px(175), self->px(opacity ? 104 : 154), self->px(251),
                       self->px(opacity ? 124 : 174)};
            auto preview = rect(self->sample);
            InvalidateRect(h, &value, FALSE);
            InvalidateRect(h, &preview, FALSE);
            InvalidateRect(self->anchor, nullptr, FALSE);
        }
        return TRUE;
    }
    case WM_NCDESTROY:
        if (self->font)
            DeleteObject(self->font);
        self->font = nullptr;
        self->buffer.reset();
        self->window = nullptr;
        break;
    }
    return FALSE;
}
} // namespace cc
