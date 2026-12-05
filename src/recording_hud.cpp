#include "recording_hud.h"
#include "recording_outline.h"
#include "capture_chrome.h"
#include <dwmapi.h>
#include <commctrl.h>
#include <shellscalingapi.h>

namespace cc {
namespace {
enum class Part : LONG_PTR { WhiteBorder = 1, RedBorder, Bar, Countdown };
bool is_border(Part part) {
    return part == Part::WhiteBorder || part == Part::RedBorder;
}
Box box(RECT r) {
    return {r.left, r.top, r.right, r.bottom};
}
Box live_bounds(Target t) {
    if (!t.window)
        return t.desktop;
    if (IsIconic(t.window) || !IsWindowVisible(t.window))
        return {};
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(t.window, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r))) &&
        !GetWindowRect(t.window, &r))
        return {};
    return box(r);
}
HMONITOR monitor_for(Box b) {
    RECT r = rect(b);
    return MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST);
}
UINT monitor_dpi(HMONITOR monitor) {
    UINT x{}, y{};
    return SUCCEEDED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &x, &y)) ? x : 96;
}
LRESULT CALLBACK hud_proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(h, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto part = Part(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (msg == WM_MOUSEACTIVATE)
        return MA_NOACTIVATE;
    if (msg == WM_NCHITTEST && part != Part::Bar)
        return HTTRANSPARENT;
    if (msg == WM_ERASEBKGND)
        return 1;
    if (msg == WM_COMMAND && LOWORD(w) == StopButton && HIWORD(w) == BN_CLICKED) {
        PostMessageW(GetWindow(h, GW_OWNER), stop_recording_msg, 0, 0);
        return 0;
    }
    if (msg == WM_COMMAND && HIWORD(w) == BN_CLICKED &&
        (LOWORD(w) == MicButton || LOWORD(w) == DesktopAudioButton)) {
        SendMessageW(GetWindow(h, GW_OWNER), toggle_audio_msg,
                     LOWORD(w) == MicButton ? Microphone : DesktopAudio, 0);
        return 0;
    }
    if (msg == WM_DRAWITEM && (w == StopButton || w == MicButton || w == DesktopAudioButton)) {
        Tools state;
        state.audio = unsigned(GetWindowLongPtrW(h, 0));
        chrome::button(*reinterpret_cast<DRAWITEMSTRUCT*>(l), state, GetDpiForWindow(h) / 96.0, false, true);
        return TRUE;
    }
    if (msg == WM_SETTEXT && part == Part::Countdown) {
        auto result = DefWindowProcW(h, msg, w, l);
        InvalidateRect(h, nullptr, FALSE);
        return result;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(h, &ps);
        RECT r{};
        GetClientRect(h, &r);
        if (is_border(part))
            draw_recording_outline(dc, r, GetDpiForWindow(h), part == Part::RedBorder);
        else {
            SetDCBrushColor(dc, chrome::panel);
            FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        }
        if (part == Part::Countdown) {
            wchar_t digits[8]{};
            GetWindowTextW(h, digits, 8);
            HFONT font =
                CreateFontW(-(r.bottom * 3 / 5), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                            0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI Variable Display");
            auto old = SelectObject(dc, font);
            SetTextColor(dc, chrome::accent);
            SetBkMode(dc, TRANSPARENT);
            DrawTextW(dc, digits, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dc, old);
            DeleteObject(font);
        }
        EndPaint(h, &ps);
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}
HWND popup(HWND owner, Part part, Box b) {
    static const ATOM atom = [] {
        WNDCLASSW wc{};
        wc.lpfnWndProc = hud_proc;
        wc.cbWndExtra = sizeof(LONG_PTR);
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"ClipCam.RecordingHud";
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        return RegisterClassW(&wc);
    }();
    DWORD style = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST;
    if (part != Part::Bar)
        style |= WS_EX_LAYERED | WS_EX_TRANSPARENT;
    HWND h = CreateWindowExW(style, MAKEINTATOM(atom), L"", WS_POPUP | WS_CLIPCHILDREN, b.l, b.t, b.width(),
                             b.height(), owner, nullptr, GetModuleHandleW(nullptr),
                             reinterpret_cast<void*>(static_cast<LONG_PTR>(part)));
    if (!h)
        throw Error("Cannot create the recording controls.");
    if (part != Part::Bar)
        SetLayeredWindowAttributes(h, 0, 255, is_border(part) ? LWA_COLORKEY | LWA_ALPHA : LWA_ALPHA);
    SetWindowDisplayAffinity(h, WDA_EXCLUDEFROMCAPTURE);
    return h;
}
void shape(HWND h, HRGN region) {
    if (region && !SetWindowRgn(h, region, FALSE))
        DeleteObject(region);
}
bool same(Box a, Box b) {
    return a.l == b.l && a.t == b.t && a.r == b.r && a.b == b.b;
}
void position(HWND h, Box b) {
    SetWindowPos(h, HWND_TOPMOST, b.l, b.t, b.width(), b.height(), SWP_NOACTIVATE | SWP_SHOWWINDOW);
}
} // namespace

HWND recording_countdown(HWND owner, Target target) {
    auto b = live_bounds(target);
    auto monitor = monitor_for(b.valid() ? b : target.desktop);
    MONITORINFO info{sizeof(info)};
    GetMonitorInfoW(monitor, &info);
    int size = MulDiv(100, monitor_dpi(monitor), 96);
    HWND h = popup(owner, Part::Countdown, centered_badge(box(info.rcMonitor), size));
    shape(h, CreateRoundRectRgn(0, 0, size + 1, size + 1, size / 3, size / 3));
    return h;
}
void RecordingHud::preview(HWND owner, Target capture) {
    target = capture;
    border = popup(owner, Part::WhiteBorder, {});
    refresh();
}
void RecordingHud::show(HWND owner, Target capture, unsigned audio) {
    target = capture;
    if (!border)
        border = popup(owner, Part::RedBorder, {});
    else {
        SetWindowLongPtrW(border, GWLP_USERDATA, static_cast<LONG_PTR>(Part::RedBorder));
        InvalidateRect(border, nullptr, FALSE);
    }
    bar = popup(owner, Part::Bar, {});
    button =
        CreateWindowW(L"BUTTON", L"Stop recording", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 0, 0, bar,
                      reinterpret_cast<HMENU>(INT_PTR(StopButton)), GetModuleHandleW(nullptr), nullptr);
    if (!button)
        throw Error("Cannot create the Stop button.");
    HWND tips = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr,
                                WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0, 0, 0, bar, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    if (tips)
        SetWindowDisplayAffinity(tips, WDA_EXCLUDEFROMCAPTURE);
    for (int id : {MicButton, DesktopAudioButton}) {
        HWND control =
            CreateWindowW(L"BUTTON", nullptr, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 0, 0, bar,
                          reinterpret_cast<HMENU>(INT_PTR(id)), GetModuleHandleW(nullptr), nullptr);
        if (!control)
            throw Error("Cannot create recording audio controls.");
        TOOLINFOW tool{sizeof(tool)};
        tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        tool.hwnd = bar;
        tool.uId = reinterpret_cast<UINT_PTR>(control);
        tool.lpszText =
            const_cast<wchar_t*>(id == MicButton ? L"Toggle microphone" : L"Toggle desktop audio");
        SendMessageW(tips, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
    }
    set_audio(audio);
    dpi = 0;
    refresh();
}
void RecordingHud::set_audio(unsigned audio) {
    if (!bar)
        return;
    SetWindowLongPtrW(bar, 0, audio);
    for (int id : {MicButton, DesktopAudioButton}) {
        auto control = GetDlgItem(bar, id);
        SetWindowTextW(control, audio_button_name(id, audio));
        InvalidateRect(control, nullptr, FALSE);
    }
}
void RecordingHud::refresh() {
    if (!border)
        return;
    Box area = live_bounds(target);
    auto monitor = monitor_for(area.valid() ? area : last.valid() ? last : target.desktop);
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(monitor, &info))
        return;
    UINT nextDpi = monitor_dpi(monitor);
    auto px = [nextDpi](int n) { return MulDiv(n, nextDpi, 96); };
    bool rescale = nextDpi != dpi;
    dpi = nextDpi;
    if (area.valid()) {
        if (rescale || area.width() != last.width() || area.height() != last.height()) {
            int w = area.width(), h = area.height(), stroke = px(2);
            auto ring = CreateRectRgn(0, 0, w, h);
            if (w > 2 * stroke && h > 2 * stroke) {
                auto hole = CreateRectRgn(stroke, stroke, w - stroke, h - stroke);
                CombineRgn(ring, ring, hole, RGN_DIFF);
                DeleteObject(hole);
            }
            shape(border, ring);
            InvalidateRect(border, nullptr, FALSE);
        }
        if (rescale || !same(area, last) || !IsWindowVisible(border))
            position(border, area);
        last = area;
    } else if (IsWindowVisible(border))
        ShowWindow(border, SW_HIDE);
    if (!bar)
        return;
    Box anchor = area.valid() ? area : last.valid() ? last : target.desktop;
    auto next = stop_bar_bounds(anchor, box(info.rcWork), px(148), px(38), px(8));
    if (rescale) {
        shape(bar, CreateRoundRectRgn(0, 0, next.width() + 1, next.height() + 1, px(16), px(16)));
        auto nextFont = CreateFontW(-px(13), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0,
                                    CLEARTYPE_QUALITY, 0, L"Segoe UI Variable Text");
        SendMessageW(button, WM_SETFONT, reinterpret_cast<WPARAM>(nextFont), FALSE);
        if (font)
            DeleteObject(font);
        font = nextFont;
        SetWindowPos(GetDlgItem(bar, MicButton), nullptr, px(3), px(3), px(32), px(32),
                     SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowPos(GetDlgItem(bar, DesktopAudioButton), nullptr, px(39), px(3), px(32), px(32),
                     SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowPos(button, nullptr, px(75), px(3), px(70), next.height() - 2 * px(3),
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (rescale || !same(next, dock)) {
        position(bar, next);
        dock = next;
    }
}
void RecordingHud::close() {
    if (bar)
        DestroyWindow(bar);
    if (border)
        DestroyWindow(border);
    if (font)
        DeleteObject(font);
    *this = {};
}
} // namespace cc
