#include "toolbar.h"
#include "capture_chrome.h"
#include "child_process.h"
#include "countdown.h"
#include <commdlg.h>
#include <commctrl.h>
#include <shellscalingapi.h>
#include <array>
#include <cmath>

namespace cc {
static constexpr const wchar_t* hints[]{
    L"Region (1)",  L"Window (2)",    L"Screen (3)",          L"Outline",
    L"Fill",        L"Undo (Ctrl+Z)", L"Save screenshot (S)", L"Copy screenshot (Enter)",
    L"Cancel (Esc)"};
static constexpr const wchar_t* toolHints[]{
    L"Select / move (V)", L"Pen (P)",  L"Rectangle (R) · Shift for square", L"Ellipse (E) · Shift for circle",
    L"Line (L)",          L"Arrow (A)"};
Toolbar::~Toolbar() {
    if (font)
        DeleteObject(font);
}
LRESULT CALLBACK Toolbar::popup_proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(h, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto bar = reinterpret_cast<Toolbar*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!bar)
        return DefWindowProcW(h, msg, w, l);
    switch (msg) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_COMMAND:
        return SendMessageW(GetWindow(h, GW_OWNER), msg, w, l);
    case WM_DRAWITEM:
        bar->draw(*reinterpret_cast<DRAWITEMSTRUCT*>(l));
        return TRUE;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(h, &ps);
        bar->paint_frame(dc, bar->selectionVisible ? bar->panel : Box{});
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, msg, w, l);
}
void Toolbar::create(HWND window, bool movie, unsigned audio) {
    parent = window;
    video = movie;
    if (video) {
        static const ATOM atom = [] {
            WNDCLASSW wc{};
            wc.lpfnWndProc = popup_proc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.lpszClassName = L"ClipCam.VideoPickerTools";
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            return RegisterClassW(&wc);
        }();
        popup = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, MAKEINTATOM(atom), L"",
                                WS_POPUP | WS_CLIPCHILDREN, 0, 0, 1, 1, window, nullptr,
                                GetModuleHandleW(nullptr), this);
        if (!popup)
            throw Error("Cannot open the recording tools.");
        parent = popup;
    }
    tips = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr,
                           WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0, 0, 0, parent, nullptr,
                           GetModuleHandleW(nullptr), nullptr);
    auto add = [&](int id, const wchar_t* hint) {
        HWND button = CreateWindowW(L"BUTTON", hint, WS_CHILD | BS_OWNERDRAW, 0, 0, 0, 0, parent,
                                    reinterpret_cast<HMENU>(INT_PTR(id)), GetModuleHandleW(nullptr), nullptr);
        if (!button)
            throw Error("Cannot create the capture tools.");
        buttons.push_back(button);
        SetWindowSubclass(button, track, 1, reinterpret_cast<DWORD_PTR>(this));
        TOOLINFOW tool{sizeof(tool)};
        tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        tool.hwnd = parent;
        tool.uId = reinterpret_cast<UINT_PTR>(button);
        tool.lpszText = const_cast<wchar_t*>(hint);
        SendMessageW(tips, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
    };
    for (int id = RegionButton; id <= CancelButton; ++id)
        if (!movie || id <= ScreenButton || id >= AcceptButton)
            add(id, movie && id == AcceptButton ? L"Start recording (Enter)" : hints[id - RegionButton]);
    if (movie) {
        add(CountdownButton, L"Recording countdown");
        add(MicButton, L"Toggle microphone");
        add(DesktopAudioButton, L"Toggle desktop audio");
        for (int id : {MicButton, DesktopAudioButton})
            SetWindowTextW(GetDlgItem(parent, id), audio_button_name(id, audio));
    } else
        for (int id = FirstToolButton; id <= LastToolButton; ++id)
            add(id, toolHints[id - FirstToolButton]);
}
LRESULT CALLBACK Toolbar::track(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    auto& bar = *reinterpret_cast<Toolbar*>(data);
    if (msg == WM_MOUSEMOVE && bar.hovered != h) {
        bar.hovered = h;
        TRACKMOUSEEVENT e{sizeof(e), TME_LEAVE, h, 0};
        TrackMouseEvent(&e);
        InvalidateRect(h, nullptr, FALSE);
    } else if (msg == WM_MOUSELEAVE) {
        if (bar.hovered == h)
            bar.hovered = nullptr;
        InvalidateRect(h, nullptr, FALSE);
    } else if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(h, track, id);
    return DefSubclassProc(h, msg, w, l);
}
void Toolbar::place(Box m, bool atBottom) {
    monitor = m;
    bottom = atBottom;
    const int width = video ? 460 : 362, height = video ? 48 : 93;
    UINT dpi = GetDpiForWindow(parent);
    POINT origin{};
    if (popup) {
        ClientToScreen(GetWindow(popup, GW_OWNER), &origin);
        RECT screen = rect(m.shifted(origin.x, origin.y));
        UINT xDpi{}, yDpi{};
        if (SUCCEEDED(GetDpiForMonitor(MonitorFromRect(&screen, MONITOR_DEFAULTTONEAREST), MDT_EFFECTIVE_DPI,
                                       &xDpi, &yDpi)))
            dpi = xDpi;
    }
    scale = std::min(dpi / 96.0, (m.width() - 8.0) / width);
    auto px = [&](int n) { return int(std::lround(n * scale)); };
    int left = m.l + (m.width() - px(width)) / 2, top = bottom ? m.b - px(height + 16) : m.t + px(16);
    if (popup) {
        SetWindowPos(popup, HWND_TOPMOST, origin.x + left, origin.y + top, px(width), px(height),
                     SWP_NOACTIVATE);
        auto rounded = CreateRoundRectRgn(0, 0, px(width) + 1, px(height) + 1, px(26), px(26));
        if (rounded && !SetWindowRgn(popup, rounded, FALSE))
            DeleteObject(rounded);
        left = top = 0;
    }
    panel = {left, top, left + px(width), top + px(height)};
    int actionsStart = width - (video ? 86 : 123);
    status = {left + px(video ? 273 : 119), top + px(7), left + px(actionsStart - 4), top + px(41)};
    int errorY = bottom ? top - px(34) : panel.b + px(6);
    errorBadge = {panel.l, errorY, panel.r, errorY + px(27)};
    auto next = CreateFontW(-std::max(9, px(12)), 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                            CLEARTYPE_QUALITY, 0, L"Segoe UI Variable Text");
    auto placeButton = [&](int id, int x, int y, int w = 34) {
        HWND b = GetDlgItem(parent, id);
        SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(next), FALSE);
        SetWindowPos(b, nullptr, left + px(x), top + px(y), px(w), px(34),
                     SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);
    };
    for (int id = RegionButton; id <= ScreenButton; ++id)
        placeButton(id, 7 + (id - RegionButton) * 37, 7);
    if (video) {
        placeButton(CountdownButton, 119, 7, 76);
        placeButton(MicButton, 199, 7);
        placeButton(DesktopAudioButton, 236, 7);
    } else
        placeButton(SaveButton, actionsStart, 7);
    placeButton(AcceptButton, width - 86, 7, 42);
    placeButton(CancelButton, width - 40, 7);
    if (!video) {
        for (int id = FirstToolButton; id <= LastToolButton; ++id)
            placeButton(id, 7 + (id - FirstToolButton) * 37, 52);
        placeButton(OutlineButton, 238, 52);
        placeButton(FillButton, 275, 52);
        placeButton(UndoButton, 322, 52);
    }
    if (font)
        DeleteObject(font);
    font = next;
}
void Toolbar::show() {
    if (popup)
        SetWindowPos(popup, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}
bool Toolbar::configure(int id, Tools& s, CustomColors& colors) {
    if (video && (id == MicButton || id == DesktopAudioButton)) {
        s.audio ^= id == MicButton ? Microphone : DesktopAudio;
        SetWindowTextW(GetDlgItem(parent, id), audio_button_name(id, s.audio));
    }
    if (id == CountdownButton && video) {
        RECT b{};
        GetWindowRect(GetDlgItem(parent, id), &b);
        int gap = int(std::lround(5 * scale));
        int choice =
            show_menu(parent, countdown_menu(s.delay, 1), {b.left, bottom ? b.top - gap : b.bottom + gap},
                      bottom ? TPM_BOTTOMALIGN : TPM_TOPALIGN);
        if (choice)
            s.delay = choice - 1;
    }
    if (id >= FirstToolButton && id <= LastToolButton) {
        s.tool = Tool(id - FirstToolButton);
        return false;
    }
    if (id >= RegionButton && id <= ScreenButton) {
        auto next = Mode(id - RegionButton);
        if (next != s.mode) {
            s.mode = next;
            s.tool = Tool::Select;
            return true;
        }
    }
    if (id == OutlineButton || id == FillButton)
        popover.open(parent, GetDlgItem(parent, id), panel, monitor, scale,
                     id == OutlineButton ? PaintPart::Outline : PaintPart::Fill, s.ink, colors);
    return false;
}
void Toolbar::update(const Tools& s, bool selected, bool ink) {
    current = &s;
    for (int id : {OutlineButton, FillButton, SaveButton, AcceptButton})
        EnableWindow(GetDlgItem(parent, id), selected);
    EnableWindow(GetDlgItem(parent, UndoButton), ink);
    if (!video)
        for (int id = FirstToolButton; id <= LastToolButton; ++id)
            EnableWindow(GetDlgItem(parent, id), selected);
    for (auto b : buttons)
        InvalidateRect(b, nullptr, FALSE);
}
void Toolbar::draw(const DRAWITEMSTRUCT& d) const {
    if (current)
        chrome::button(d, *current, scale, hovered == d.hwndItem, video);
}
void Toolbar::show_selection(bool visible) {
    selectionVisible = visible;
    auto r = rect(status);
    InvalidateRect(parent, &r, FALSE);
}
void Toolbar::copy_failed() {
    copyError = true;
    auto r = rect(errorBadge);
    InvalidateRect(parent, &r, FALSE);
}
void Toolbar::paint_frame(HDC dc, Box selection) const {
    if (!panel.valid() || !current)
        return;
    auto px = [&](int n) { return int(std::lround(n * scale)); };
    auto r = rect(panel);
    if (RectVisible(dc, &r)) {
        chrome::plate(dc, panel, px(13), chrome::panel, chrome::edge);
        SetDCBrushColor(dc, chrome::edge);
        if (!video) {
            auto brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
            RECT row{panel.l + px(8), panel.t + px(46), panel.r - px(8), panel.t + px(46) + 1};
            FillRect(dc, &row, brush);
            for (int x : {231, 315}) {
                RECT line{panel.l + px(x), panel.t + px(59), panel.l + px(x) + 1, panel.t + px(79)};
                FillRect(dc, &line, brush);
            }
        }
    }
    int saved = SaveDC(dc);
    SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    auto errorRect = rect(errorBadge);
    if (copyError && RectVisible(dc, &errorRect)) {
        chrome::plate(dc, errorBadge, px(10), chrome::panel, chrome::edge);
        SetTextColor(dc, RGB(255, 202, 175));
        DrawTextW(dc, L"Copy failed. Retry Copy or choose Save.", -1, &errorRect,
                  DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    }
    if (!selection.valid() && current->mode != Mode::Region) {
        auto labelRect = rect(status);
        const wchar_t* label = current->mode == Mode::Window ? L"Click a window" : L"Click a screen";
        SetTextColor(dc, RGB(190, 190, 190));
        DrawTextW(dc, label, -1, &labelRect, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    }
    RestoreDC(dc, saved);
}
} // namespace cc
