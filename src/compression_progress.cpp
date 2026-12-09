#include "compression_progress.h"
#include "toast_chrome.h"
#include <shellscalingapi.h>
#include <windowsx.h>
#include <algorithm>

namespace cc {
LRESULT CALLBACK CompressionProgress::proc(HWND h, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_NCCREATE)
        SetWindowLongPtrW(h, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto toast = reinterpret_cast<CompressionProgress*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!toast)
        return DefWindowProcW(h, message, w, l);
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_NCHITTEST:
        return toast->action == ToastAction::None ? HTTRANSPARENT : HTCLIENT;
    case WM_SETCURSOR:
        if (toast->action != ToastAction::None) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE:
        if (toast->action != ToastAction::None) {
            RECT bounds{};
            GetClientRect(h, &bounds);
            ToastLayout layout(bounds.right, bounds.bottom, GetDpiForWindow(h));
            Point point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            int hovered = !layout.card.contains(point) ? 0 : layout.dismiss.contains(point) ? 2 : 1;
            if (hovered != toast->hovered) {
                toast->hovered = hovered;
                InvalidateRect(h, nullptr, FALSE);
            }
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, h, 0};
            TrackMouseEvent(&tracking);
        }
        return 0;
    case WM_MOUSELEAVE:
        toast->hovered = 0;
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN:
        if (toast->action != ToastAction::None) {
            RECT bounds{};
            GetClientRect(h, &bounds);
            ToastLayout layout(bounds.right, bounds.bottom, GetDpiForWindow(h));
            Point point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            toast->pressed = layout.dismiss.contains(point) ? 2 : 1;
            SetCapture(h);
        }
        return 0;
    case WM_LBUTTONUP:
        if (toast->action != ToastAction::None && toast->pressed) {
            RECT bounds{};
            GetClientRect(h, &bounds);
            ToastLayout layout(bounds.right, bounds.bottom, GetDpiForWindow(h));
            Point point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            int released = !layout.card.contains(point) ? 0 : layout.dismiss.contains(point) ? 2 : 1;
            int pressed = toast->pressed;
            toast->pressed = 0;
            ReleaseCapture();
            if (pressed == released) {
                if (released == 1)
                    PostMessageW(toast->owner, toast_action_msg, static_cast<WPARAM>(toast->action),
                                 reinterpret_cast<LPARAM>(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST)));
                ShowWindow(h, SW_HIDE);
                KillTimer(h, 1);
            }
        }
        return 0;
    case WM_CAPTURECHANGED:
        toast->pressed = 0;
        return 0;
    case WM_TIMER:
        KillTimer(h, 1);
        ShowWindow(h, SW_HIDE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC screen = BeginPaint(h, &ps);
        RECT r{};
        GetClientRect(h, &r);
        HDC memory = CreateCompatibleDC(screen);
        HBITMAP bitmap = memory ? CreateCompatibleBitmap(screen, r.right, r.bottom) : nullptr;
        auto old = bitmap ? SelectObject(memory, bitmap) : nullptr;
        HDC dc = bitmap ? memory : screen;
        SetDCBrushColor(dc, RGB(27, 27, 27));
        FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        UINT dpi = GetDpiForWindow(h);
        draw_toast(dc, ToastLayout(r.right, r.bottom, dpi), dpi,
                   {toast->title, toast->body, toast->action, toast->percent, toast->hovered});
        if (bitmap) {
            BitBlt(screen, 0, 0, r.right, r.bottom, memory, 0, 0, SRCCOPY);
            SelectObject(memory, old);
            DeleteObject(bitmap);
        }
        if (memory)
            DeleteDC(memory);
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, message, w, l);
}
bool CompressionProgress::create(HWND parent) {
    if (window)
        return true;
    static const ATOM atom = [] {
        WNDCLASSW wc{};
        wc.lpfnWndProc = proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"ClipCam.CompressionProgress";
        return RegisterClassW(&wc);
    }();
    owner = parent;
    window =
        CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, MAKEINTATOM(atom), L"", WS_POPUP,
                        0, 0, 0, 0, owner, nullptr, GetModuleHandleW(nullptr), this);
    if (!window)
        return false;
    SetWindowDisplayAffinity(window, WDA_EXCLUDEFROMCAPTURE);
    return true;
}
void CompressionProgress::place(HMONITOR monitorHandle) {
    MONITORINFO monitor{sizeof(monitor)};
    if (!monitorHandle || !GetMonitorInfoW(monitorHandle, &monitor)) {
        POINT cursor{};
        GetCursorPos(&cursor);
        monitorHandle = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
        if (!GetMonitorInfoW(monitorHandle, &monitor))
            return;
    }
    UINT dpi = 96, yDpi = 96;
    GetDpiForMonitor(monitorHandle, MDT_EFFECTIVE_DPI, &dpi, &yDpi);
    int width = MulDiv(364, dpi, 96), height = MulDiv(112, dpi, 96), margin = MulDiv(16, dpi, 96);
    RECT next{monitor.rcWork.right - width - margin, monitor.rcWork.bottom - height - margin,
              monitor.rcWork.right - margin, monitor.rcWork.bottom - margin};
    RECT current{};
    if (GetWindowRect(window, &current) && EqualRect(&current, &next))
        return;
    SetWindowPos(window, nullptr, next.left, next.top, width, height, SWP_NOACTIVATE | SWP_NOZORDER);
    HRGN rounded = CreateRoundRectRgn(0, 0, width + 1, height + 1, MulDiv(28, dpi, 96), MulDiv(28, dpi, 96));
    if (rounded && !SetWindowRgn(window, rounded, FALSE))
        DeleteObject(rounded);
}
void CompressionProgress::show(HWND parent, const std::wstring& heading, const std::wstring& detail,
                               ToastAction nextAction, UINT timeout, HMONITOR monitor) {
    if (!create(parent))
        return;
    place(monitor);
    title = heading;
    body = detail;
    action = nextAction;
    percent = -1;
    if (GetCapture() == window)
        ReleaseCapture();
    hovered = pressed = 0;
    KillTimer(window, 1);
    if (timeout)
        SetTimer(window, 1, timeout, nullptr);
    InvalidateRect(window, nullptr, FALSE);
    ShowWindow(window, SW_SHOWNOACTIVATE);
}
void CompressionProgress::update(HWND parent, bool analyzing, int value, HMONITOR monitor) {
    if (!create(parent))
        return;
    place(monitor);
    title = analyzing ? L"Analyzing video" : L"Compressing video";
    body.clear();
    action = ToastAction::None;
    percent = std::clamp(value, 0, 99);
    if (GetCapture() == window)
        ReleaseCapture();
    hovered = pressed = 0;
    KillTimer(window, 1);
    InvalidateRect(window, nullptr, FALSE);
    ShowWindow(window, SW_SHOWNOACTIVATE);
}
void CompressionProgress::close() {
    if (window)
        DestroyWindow(window);
    window = nullptr;
}
} // namespace cc
