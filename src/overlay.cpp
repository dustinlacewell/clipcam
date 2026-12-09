#include "overlay.h"
#include "toolbar.h"
#include "capture_chrome.h"
#include "chrome_content.h"
#include <windowsx.h>
#include <shellscalingapi.h>
#include <cstdint>
#include <exception>

namespace cc {
class Overlay {
  public:
    Desktop desktop;
    bool video;
    Selection run(POINT origin);
    Overlay(Desktop d, bool v, CapturePreferences& prefs, const CopyScreenshot& publish)
        : desktop(std::move(d)), video(v), preferences(prefs), copy(publish) {
        tools.delay = prefs.delay;
        tools.audio = prefs.audio;
        tools.ink = prefs.ink;
        tools.mode = video ? prefs.videoMode : prefs.screenshotMode;
        bottom = prefs.toolbarBottom;
    }
    ~Overlay() {
        if (updateRegion)
            DeleteObject(updateRegion);
    }

  private:
    HWND hwnd{}, livePreview{};
    CapturePreferences& preferences;
    Tools tools;
    Toolbar bar;
    const CopyScreenshot& copy;
    Selection result;
    std::unique_ptr<Surface> black, back, marked;
    HRGN updateRegion{};
    std::vector<Stroke> strokes;
    Box bounds{}, area{}, original{}, dockMonitor{};
    HWND target{};
    Box windowCrop{};
    HWND surveyedContentWindow{};
    Box surveyedContentFrame{}, contentBounds{};
    ULONGLONG nextContentSurvey{};
    Point anchor{};
    int handle{};
    int handleDpi{96};
    ULONGLONG nextWindowSurvey{};
    void scale_handles(Box local) {
        RECT r = rect(local.shifted(desktop.bounds.l, desktop.bounds.t));
        UINT x{}, y{};
        handleDpi = SUCCEEDED(GetDpiForMonitor(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST),
                                               MDT_EFFECTIVE_DPI, &x, &y))
                        ? int(x)
                        : 96;
    }
    int frame_margin() const {
        return std::max(10, MulDiv(5, handleDpi, 96) + 2);
    }
    bool dragging{}, inking{}, locked{}, ended{}, bottom{};
    std::exception_ptr error;
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT message(UINT, WPARAM, LPARAM);
    void paint();
    void paint_live(RECT dirty);
    void paint_selection_frame(HDC);
    void hover(Point, bool updateWindows = false);
    void down(Point);
    void motion(Point);
    void up(Point);
    void lock_region();
    void command(int);
    void key(WPARAM);
    void redraw(Box);
    void refresh();
    void selection_changed(Box before, Box after);
    void accept(bool save);
    void set_mode(Mode);
    void dock_to(Box local);
    void dock_at(Point p) {
        dock_to({p.x, p.y, p.x + 1, p.y + 1});
    }
    void rebuild_ink();
};
static Point cursor(HWND w) {
    POINT p{};
    GetCursorPos(&p);
    ScreenToClient(w, &p);
    return {p.x, p.y};
}
void Overlay::dock_to(Box local) {
    RECT screen = rect(local.shifted(desktop.bounds.l, desktop.bounds.t));
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(MonitorFromRect(&screen, MONITOR_DEFAULTTONEAREST), &info))
        return;
    Box next{info.rcMonitor.left, info.rcMonitor.top, info.rcMonitor.right, info.rcMonitor.bottom};
    next = next.shifted(-desktop.bounds.l, -desktop.bounds.t);
    if (next == dockMonitor)
        return;
    dockMonitor = next;
    bar.place(dockMonitor, bottom);
    if (!video)
        InvalidateRect(hwnd, nullptr, FALSE);
}
Selection Overlay::run(POINT origin) {
    bounds = {0, 0, desktop.bounds.width(), desktop.bounds.height()};
    back = std::make_unique<Surface>(bounds.r, bounds.b);
    if (!video) {
        black = std::make_unique<Surface>(1, 1);
        updateRegion = CreateRectRgn(0, 0, 0, 0);
        PatBlt(black->dc, 0, 0, 1, 1, BLACKNESS);
    }
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"ClipCam.Canvas";
    wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    RegisterClassW(&wc);
    auto d = desktop.bounds;
    DWORD style = WS_EX_TOPMOST | WS_EX_TOOLWINDOW;
    if (video)
        style |= WS_EX_LAYERED;
    hwnd = CreateWindowExW(style, wc.lpszClassName, L"ClipCam",
                           WS_POPUP | WS_CLIPCHILDREN, d.l, d.t, d.width(), d.height(), nullptr, nullptr,
                           wc.hInstance, this);
    if (!hwnd)
        throw Error("Cannot open the capture canvas.");
    try {
        if (video) {
            // The solid hit area stays usable even where the preview is fully transparent.
            if (!SetLayeredWindowAttributes(hwnd, 0, 8, LWA_ALPHA))
                throw Error("Cannot open the live recording picker.");
            livePreview = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
                                             WS_EX_LAYERED | WS_EX_TRANSPARENT,
                                         L"STATIC", nullptr, WS_POPUP, d.l, d.t, d.width(), d.height(),
                                         hwnd, nullptr, wc.hInstance, nullptr);
            if (!livePreview)
                throw Error("Cannot open the recording selection preview.");
        }
        bar.create(hwnd, video, tools.audio);
        dock_at({origin.x - d.l, origin.y - d.t});
        if (tools.mode != Mode::Region)
            hover(cursor(hwnd), true);
        refresh();
        if (video)
            paint_live(rect(bounds));
    } catch (...) {
        DestroyWindow(hwnd);
        throw;
    }
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    if (livePreview)
        ShowWindow(livePreview, SW_SHOWNOACTIVATE);
    bar.show();
    MSG msg{};
    while (!ended) {
        auto status = GetMessageW(&msg, nullptr, 0, 0);
        if (status <= 0) {
            if (status == 0)
                PostQuitMessage(int(msg.wParam));
            break;
        }
        if (bar.palette_input(msg))
            continue;
        if (msg.message == WM_KEYDOWN && !bar.palette_owns(msg.hwnd) &&
            (msg.hwnd == hwnd || IsChild(hwnd, msg.hwnd) || bar.owns(msg.hwnd))) {
            SendMessageW(hwnd, WM_KEYDOWN, msg.wParam, msg.lParam);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    DestroyWindow(hwnd);
    if (!video)
        preferences.ink = tools.ink;
    if (error)
        std::rethrow_exception(error);
    return std::move(result);
}
LRESULT CALLBACK Overlay::proc(HWND window, UINT msg, WPARAM w, LPARAM l) {
    Overlay* self = reinterpret_cast<Overlay*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        self = static_cast<Overlay*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        self->hwnd = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self)
        return DefWindowProcW(window, msg, w, l);
    try {
        return self->message(msg, w, l);
    } catch (...) {
        self->error = std::current_exception();
        self->ended = true;
        return 0;
    }
}
LRESULT Overlay::message(UINT msg, WPARAM w, LPARAM l) {
    Point p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    switch (msg) {
    case WM_PAINT:
        paint();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_DRAWITEM:
        if (auto item = reinterpret_cast<DRAWITEMSTRUCT*>(l); item && item->CtlType == ODT_BUTTON) {
            bar.draw(*item);
            return TRUE;
        }
        break;
    case WM_CLOSE:
    case WM_DISPLAYCHANGE:
        ended = true;
        return 0;
    case WM_COMMAND:
        if (HIWORD(w) == BN_CLICKED)
            command(LOWORD(w));
        return 0;
    case WM_KEYDOWN:
        key(w);
        return 0;
    case WM_LBUTTONDOWN:
        down(p);
        return 0;
    case WM_MOUSEMOVE:
        motion(p);
        return 0;
    case WM_LBUTTONUP:
        up(p);
        return 0;
    case WM_CAPTURECHANGED:
        if (!dragging && !inking)
            return 0;
        if (inking) {
            strokes.pop_back();
            rebuild_ink();
        }
        if (dragging)
            lock_region();
        dragging = false;
        inking = false;
        refresh();
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT && (HWND)w == hwnd) {
            int g = New;
            if (tools.mode == Mode::Region) {
                auto hit = SelectionHandles(area, handleDpi).gesture(cursor(hwnd), tools.tool != Tool::Select);
                if (!hit.ink)
                    g = hit.grip;
            }
            LPCWSTR id = IDC_CROSS;
            if (g == Move)
                id = IDC_SIZEALL;
            else if (g == Left || g == Right)
                id = IDC_SIZEWE;
            else if (g == Top || g == Bottom)
                id = IDC_SIZENS;
            else if (g == (Top | Left) || g == (Bottom | Right))
                id = IDC_SIZENWSE;
            else if (g)
                id = IDC_SIZENESW;
            SetCursor(LoadCursorW(nullptr, id));
            return TRUE;
        }
        break;
    }
    return DefWindowProcW(hwnd, msg, w, l);
}
void Overlay::redraw(Box a) {
    int pad = frame_margin();
    RECT r{a.l - pad, a.t - pad, a.r + pad + 1, a.b + pad + 1};
    InvalidateRect(hwnd, &r, FALSE);
}
void Overlay::selection_changed(Box before, Box after) {
    if (before.valid() != after.valid())
        bar.redraw_status();
    if (!before.valid() || !after.valid()) {
        redraw(before);
        redraw(after);
        return;
    }
    auto common = intersect(before, after);
    int pad = frame_margin();
    Box inside{common.l + pad, common.t + pad, common.r - pad, common.b - pad};
    if (!inside.valid()) {
        redraw(before);
        redraw(after);
        return;
    }
    Box outer{std::min(before.l, after.l) - pad, std::min(before.t, after.t) - pad,
              std::max(before.r, after.r) + pad + 1, std::max(before.b, after.b) + pad + 1};
    RECT strips[]{{outer.l, outer.t, outer.r, inside.t},
                  {outer.l, inside.b, outer.r, outer.b},
                  {outer.l, inside.t, inside.l, inside.b},
                  {inside.r, inside.t, outer.r, inside.b}};
    for (auto& strip : strips)
        InvalidateRect(hwnd, &strip, FALSE);
}
void Overlay::refresh() {
    bar.update(tools, area.valid() && locked, !strokes.empty());
    bar.redraw_status();
    InvalidateRect(hwnd, nullptr, FALSE);
}
void Overlay::paint_selection_frame(HDC dc) {
    RECT border = rect(area);
    SetDCBrushColor(dc, chrome::accent);
    FrameRect(dc, &border, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    if (tools.mode == Mode::Region)
        chrome::resize_handles(dc, SelectionHandles(area, handleDpi));
}
void Overlay::paint_live(RECT dirty) {
    if (IsRectEmpty(&dirty))
        return;
    HDC dc = back->dc;
    PatBlt(dc, dirty.left, dirty.top, dirty.right - dirty.left, dirty.bottom - dirty.top, BLACKNESS);
    if (area.valid()) {
        int state = SaveDC(dc);
        IntersectClipRect(dc, dirty.left, dirty.top, dirty.right, dirty.bottom);
        paint_selection_frame(dc);
        RestoreDC(dc, state);
    }
    GdiFlush();
    auto pixels = reinterpret_cast<uint32_t*>(back->pixels);
    for (int y = dirty.top; y < dirty.bottom; ++y) {
        auto row = pixels + size_t(y) * back->width;
        for (int x = dirty.left; x < dirty.right; ++x) {
            uint32_t color = row[x] & 0x00ffffff;
            row[x] = color ? 0xff000000 | color : area.contains({x, y}) ? 0 : 0x7d000000;
        }
    }
    POINT origin{};
    SIZE size{back->width, back->height};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UPDATELAYEREDWINDOWINFO update{sizeof(update), nullptr, nullptr, &size, dc, &origin, 0, &blend,
                                   ULW_ALPHA, &dirty};
    if (!UpdateLayeredWindowIndirect(livePreview, &update))
        throw Error("Cannot draw the live recording picker.");
}
void Overlay::paint() {
    bool clipped = updateRegion && GetUpdateRgn(hwnd, updateRegion, FALSE) != ERROR;
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    auto r = ps.rcPaint;
    if (video) {
        FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        EndPaint(hwnd, &ps);
        if (!livePreview)
            return;
        paint_live(r);
        return;
    }
    int state = SaveDC(back->dc);
    IntersectClipRect(back->dc, r.left, r.top, r.right, r.bottom);
    if (clipped)
        ExtSelectClipRgn(back->dc, updateRegion, RGN_AND);
    BitBlt(back->dc, r.left, r.top, r.right - r.left, r.bottom - r.top, desktop.image->dc, r.left, r.top,
           SRCCOPY);
    int outside = SaveDC(back->dc);
    if (area.valid())
        ExcludeClipRect(back->dc, area.l, area.t, area.r, area.b);
    AlphaBlend(back->dc, r.left, r.top, r.right - r.left, r.bottom - r.top, black->dc, 0, 0, 1, 1,
               {AC_SRC_OVER, 0, 125, 0});
    RestoreDC(back->dc, outside);
    if (area.valid()) {
        if (marked)
            BitBlt(back->dc, area.l, area.t, area.width(), area.height(), marked->dc, area.l, area.t,
                   SRCCOPY);
        if (inking && !strokes.back().incremental())
            draw_stroke(back->dc, strokes.back(), intersect(area, {r.left, r.top, r.right, r.bottom}));
        paint_selection_frame(back->dc);
    }
    bar.paint_frame(back->dc, area);
    BitBlt(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, back->dc, r.left, r.top, SRCCOPY);
    RestoreDC(back->dc, state);
    EndPaint(hwnd, &ps);
}
void Overlay::hover(Point p, bool updateWindows) {
    Box next{}, crop{};
    HWND window{};
    if (tools.mode == Mode::Window) {
        if (video) {
            auto now = GetTickCount64();
            if (updateWindows || now >= nextWindowSurvey) {
                desktop.refresh_windows(hwnd);
                nextWindowSurvey = now + 80;
            }
        }
        for (auto& w : desktop.windows)
            if (w.bounds.contains(p)) {
                next = w.bounds;
                window = w.handle;
                auto now = GetTickCount64();
                if (updateWindows || window != surveyedContentWindow || w.frame != surveyedContentFrame ||
                    now >= nextContentSurvey) {
                    contentBounds = intersect(chrome_content_bounds(window), w.frame);
                    surveyedContentWindow = window;
                    surveyedContentFrame = w.frame;
                    nextContentSurvey = GetTickCount64() + 250;
                }
                auto pane = contentBounds.shifted(-desktop.bounds.l, -desktop.bounds.t);
                if (pane.contains(p)) {
                    next = intersect(pane, w.bounds);
                    crop = contentBounds.shifted(-w.frame.l, -w.frame.t);
                }
                break;
            }
    } else if (tools.mode == Mode::Screen) {
        for (auto b : desktop.screens)
            if (b.contains(p)) {
                next = b;
                break;
            }
    }
    if (next == area && target == window && crop == windowCrop)
        return;
    selection_changed(area, next);
    area = next;
    target = window;
    windowCrop = crop;
}
void Overlay::down(Point p) {
    bar.close_palette();
    SetFocus(hwnd);
    auto gesture = SelectionHandles(area, handleDpi).gesture(p, locked && tools.tool != Tool::Select);
    bool draw = tools.mode == Mode::Region ? gesture.ink
                                          : locked && tools.tool != Tool::Select && area.contains(p);
    if (draw) {
        if (!marked) {
            marked = std::make_unique<Surface>(bounds.r, bounds.b);
            rebuild_ink();
        }
        strokes.push_back({tools.tool, tools.ink, {p, p}});
        if (strokes.back().incremental())
            draw_stroke(marked->dc, strokes.back(), bounds);
        anchor = p;
        inking = true;
        SetCapture(hwnd);
        redraw(area);
        return;
    }
    if (tools.mode != Mode::Region) {
        hover(p, true);
        locked = area.valid();
        if (locked)
            dock_to(area);
        if (locked && !video)
            tools.tool = preferences.drawingTool;
        refresh();
        return;
    }
    original = area;
    anchor = p;
    handle = gesture.grip;
    dragging = true;
    SetCapture(hwnd);
    if (handle == New) {
        dock_at(p);
        redraw(area);
        scale_handles({p.x, p.y, p.x + 1, p.y + 1});
        area = {p.x, p.y, p.x, p.y};
    }
    locked = true;
    refresh();
}
void Overlay::motion(Point p) {
    if (inking) {
        auto& s = strokes.back();
        p = bounded(p, area);
        auto previous = s.points.back();
        if (p.x == previous.x && p.y == previous.y)
            return;
        if (s.tool == Tool::Pen) {
            s.points.push_back(p);
            if (s.incremental())
                draw_segment(marked->dc, previous, p, s.style.outline.color, s.style.width);
        } else {
            if ((GetKeyState(VK_SHIFT) & 0x8000) && (s.tool == Tool::Rectangle || s.tool == Tool::Ellipse)) {
                int dx = p.x - anchor.x, dy = p.y - anchor.y, side = std::min(std::abs(dx), std::abs(dy));
                p = {anchor.x + (dx < 0 ? -side : side), anchor.y + (dy < 0 ? -side : side)};
            }
            s.points.back() = p;
        }
        if (s.tool == Tool::Pen) {
            auto b = between(previous, p);
            int pad = s.style.width;
            redraw({b.l - pad, b.t - pad, b.r + pad, b.b + pad});
        } else {
            const int pad = s.style.width + 2;
            for (Point end : {previous, p}) {
                auto b = between(anchor, end);
                redraw({b.l - pad, b.t - pad, b.r + pad, b.b + pad});
            }
        }
    } else if (dragging) {
        auto next = dragged(original, anchor, p, handle, bounds);
        selection_changed(area, next);
        area = next;
    } else if (!locked) {
        dock_at(p);
        if (tools.mode != Mode::Region)
            hover(p);
    }
}
void Overlay::up(Point p) {
    if (!dragging && !inking)
        return;
    motion(p);
    if (dragging)
        lock_region();
    if (inking && !strokes.back().incremental())
        draw_stroke(marked->dc, strokes.back(), bounds);
    dragging = false;
    inking = false;
    ReleaseCapture();
    refresh();
}
void Overlay::lock_region() {
    locked = area.valid();
    if (locked) {
        dock_to(area);
        scale_handles(area);
        if (!video)
            tools.tool = preferences.drawingTool;
    }
}
void Overlay::rebuild_ink() {
    BitBlt(marked->dc, 0, 0, bounds.r, bounds.b, desktop.image->dc, 0, 0, SRCCOPY);
    draw_ink(marked->dc, strokes, {}, bounds);
}
void Overlay::set_mode(Mode mode) {
    tools.mode = mode;
    (video ? preferences.videoMode : preferences.screenshotMode) = mode;
    tools.tool = Tool::Select;
    area = {};
    target = nullptr;
    windowCrop = {};
    locked = false;
    if (mode != Mode::Region)
        hover(cursor(hwnd), true);
    refresh();
}
void Overlay::accept(bool save) {
    if (!area.valid() || !locked)
        return;
    Box captureBounds = area.shifted(desktop.bounds.l, desktop.bounds.t);
    if (video && tools.mode == Mode::Window) {
        desktop.refresh_windows(hwnd);
        auto live = std::find_if(desktop.windows.begin(), desktop.windows.end(),
                                 [this](const WindowBox& w) { return w.handle == target; });
        if (live == desktop.windows.end()) {
            set_mode(tools.mode);
            return;
        }
        captureBounds = windowCrop.valid()
                            ? intersect(windowCrop.shifted(live->frame.l, live->frame.t), live->frame)
                            : live->bounds.shifted(desktop.bounds.l, desktop.bounds.t);
        if (!captureBounds.valid()) {
            set_mode(tools.mode);
            return;
        }
    }
    result.target = {captureBounds, target, tools.mode, windowCrop};
    if (!video) {
        auto image = crop(marked ? *marked : *desktop.image, area, {});
        if (!save) {
            try {
                copy(*image);
            } catch (const std::exception&) {
                result = {};
                bar.copy_failed();
                return;
            }
        }
        result.image = std::move(image);
    }
    result.save = save;
    ended = true;
}
void Overlay::command(int id) {
    if (id != OutlineButton && id != FillButton)
        bar.close_palette();
    if (id == CancelButton) {
        ended = true;
        return;
    }
    if (id == AcceptButton || id == SaveButton) {
        accept(id == SaveButton);
        return;
    }
    if (id == UndoButton && !strokes.empty()) {
        strokes.pop_back();
        if (strokes.empty())
            marked.reset();
        else
            rebuild_ink();
    } else if (bar.configure(id, tools, preferences.customColors))
        set_mode(tools.mode);
    if (id >= FirstToolButton && id <= LastToolButton)
        preferences.drawingTool = tools.tool;
    if (id == CountdownButton)
        preferences.delay = tools.delay;
    if (id == MicButton || id == DesktopAudioButton)
        preferences.audio = tools.audio;
    refresh();
    if (!bar.palette_visible())
        SetFocus(hwnd);
}
void Overlay::key(WPARAM w) {
    if (bar.palette_visible()) {
        bar.close_palette();
        if (w == VK_ESCAPE || w == VK_RETURN)
            return;
    }
    if (w == VK_ESCAPE) {
        ended = true;
        return;
    }
    if (inking || dragging)
        return;
    if (w == VK_RETURN || (w == 'C' && (GetKeyState(VK_CONTROL) & 0x8000))) {
        accept(false);
        return;
    }
    if (w == VK_TAB) {
        bottom = !bottom;
        preferences.toolbarBottom = bottom;
        bar.place(dockMonitor, bottom);
        refresh();
        return;
    }
    if (w >= '1' && w <= '3') {
        set_mode(Mode(w - '1'));
        return;
    }
    if (video)
        return;
    if (w == 'Z' && (GetKeyState(VK_CONTROL) & 0x8000)) {
        command(UndoButton);
        return;
    }
    if (w == 'S') {
        accept(true);
        return;
    }
    if (!locked)
        return;
    switch (w) {
    case 'V':
        tools.tool = Tool::Select;
        break;
    case 'P':
        tools.tool = Tool::Pen;
        break;
    case 'R':
        tools.tool = Tool::Rectangle;
        break;
    case 'E':
        tools.tool = Tool::Ellipse;
        break;
    case 'L':
        tools.tool = Tool::Line;
        break;
    case 'A':
        tools.tool = Tool::Arrow;
        break;
    default:
        return;
    }
    preferences.drawingTool = tools.tool;
    refresh();
}
Selection select_capture(Desktop d, bool video, POINT origin, CapturePreferences& preferences,
                         const CopyScreenshot& copy) {
    return Overlay(std::move(d), video, preferences, copy).run(origin);
}
} // namespace cc
