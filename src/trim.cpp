#include "trim.h"
#include "capture_chrome.h"
#include "resource.h"
#include "review_timeline.h"
#include "review_video.h"
#include <mfapi.h>
#include <mfmediaengine.h>
#include <shlwapi.h>
#include <commctrl.h>
#include <shellscalingapi.h>
#include <dwmapi.h>
#include <windowsx.h>
#include <wrl/client.h>
#include <wrl/implements.h>
#include <atomic>
#include <cmath>
#include <memory>

namespace cc {
using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;
namespace {
constexpr UINT media_event = WM_APP + 1;
constexpr int play_id = 1, mute_id = 2, copy_id = 3, save_id = 4;
constexpr int minimize_id = 5, close_id = 7;
constexpr int title_height = 46, caption_button_width = 46, caption_button_count = 2;
constexpr COLORREF background = RGB(23, 23, 23), text_color = RGB(236, 236, 236);
constexpr COLORREF window_border = RGB(40, 40, 40), title_divider = RGB(15, 15, 15);
constexpr COLORREF dock_background = RGB(25, 28, 31);

class Notify : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IMFMediaEngineNotify> {
  public:
    std::atomic<HWND> target{};
    HRESULT STDMETHODCALLTYPE EventNotify(DWORD event, DWORD_PTR, DWORD) override {
        if (auto h = target.load())
            PostMessageW(h, media_event, event, 0);
        return S_OK;
    }
};

Box review_bounds(HMONITOR monitor, int width, int height) {
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(monitor, &info)) {
        Box screen{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        return centered_review_window(screen, screen, width, height);
    }
    const auto& screen = info.rcMonitor;
    const auto& work = info.rcWork;
    return centered_review_window({screen.left, screen.top, screen.right, screen.bottom},
                                  {work.left, work.top, work.right, work.bottom}, width, height);
}

struct Review {
    HWND window{}, owner{}, video{};
    HWND* windowSlot{};
    HWND play{}, mute{}, copy{}, save{};
    HWND minimize{}, close{}, hoveredCaption{};
    HFONT font{}, smallFont{};
    HDC paintBuffer{};
    HBITMAP paintBitmap{};
    SIZE paintCapacity{};
    RECT videoBounds{};
    ReviewVideo frames;
    std::unique_ptr<ReviewThumbnails> thumbnails;
    ReviewPreview preview;
    ComPtr<IMFMediaEngine> engine;
    ComPtr<Notify> notify;
    fs::path source;
    double duration{}, start{}, end{};
    TimelineHit drag{}, hovered{};
    std::optional<double> hoverTime;
    int resizeEdge{};
    RECT resizeOrigin{};
    POINT resizeCursor{};
    bool initialFit{true}, userAdjusted{}, openingOnTop{true};
    bool mfStarted{}, resumeAfterDrag{}, resumeWhenReady{}, seeking{}, pendingSeek{}, framePending{};
    int dragAnchorX{};
    double dragAnchorTime{}, requestedTime{}, submittedTime{};
    ULONGLONG seekStarted{};
    double lastPaintTime{-1};
    std::wstring message;

    ~Review() {
        thumbnails.reset();
        if (notify)
            notify->target = nullptr;
        if (engine)
            engine->Shutdown();
        engine.Reset();
        notify.Reset();
        if (mfStarted)
            MFShutdown();
        if (font)
            DeleteObject(font);
        if (smallFont)
            DeleteObject(smallFont);
        if (paintBitmap)
            DeleteObject(paintBitmap);
        if (paintBuffer)
            DeleteDC(paintBuffer);
    }
    int px(int value) const {
        return MulDiv(value, GetDpiForWindow(window), 96);
    }
    bool prepare_paint_buffer(HDC screen, int width, int height) {
        if (!paintBuffer)
            paintBuffer = CreateCompatibleDC(screen);
        if (!paintBuffer)
            return false;
        if (width <= paintCapacity.cx && height <= paintCapacity.cy)
            return true;
        auto grow = [](long current, int needed) { return std::max(current, ((needed + 255L) / 256) * 256); };
        SIZE capacity{grow(paintCapacity.cx, width), grow(paintCapacity.cy, height)};
        auto bitmap = CreateCompatibleBitmap(screen, capacity.cx, capacity.cy);
        if (!bitmap)
            return false;
        if (paintBitmap)
            DeleteObject(paintBitmap);
        paintBitmap = bitmap;
        paintCapacity = capacity;
        return true;
    }
    int resize_grip(POINT point) const {
        RECT client{};
        GetClientRect(window, &client);
        return review_resize_grip({int(client.left), int(client.top), int(client.right), int(client.bottom)},
                                  {int(point.x), int(point.y)}, px(12));
    }
    void update_fonts() {
        auto next = CreateFontW(-px(14), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0,
                                CLEARTYPE_QUALITY, 0, L"Segoe UI Variable Text");
        auto secondaryFont = CreateFontW(-px(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0,
                                         0, CLEARTYPE_QUALITY, 0, L"Segoe UI Variable Text");
        if (font)
            DeleteObject(font);
        if (smallFont)
            DeleteObject(smallFont);
        font = next;
        smallFont = secondaryFont;
    }
    ReviewTimelineLayout timeline() const {
        RECT client{};
        GetClientRect(window, &client);
        return {{px(30), client.bottom - px(121), client.right - px(30), client.bottom - px(65)},
                duration, start, end, current(), int(GetDpiForWindow(window))};
    }
    double current() const {
        if (drag || seeking || pendingSeek)
            return requestedTime;
        auto time = engine ? engine->GetCurrentTime() : 0;
        return std::isfinite(time) ? std::clamp(time, 0.0, duration) : 0;
    }
    void invalidate_timeline() const {
        RECT area{};
        GetClientRect(window, &area);
        area.top = area.bottom - px(review_timeline_height);
        InvalidateRect(window, &area, FALSE);
    }
    void refresh_preview() {
        if (hoverTime && thumbnails && IsWindowVisible(window) && !IsIconic(window)) {
            auto marks = timeline();
            preview.show(window, marks, marks.x_at(*hoverTime), *hoverTime, thumbnails->preview());
        }
    }
    void skim(TimelineHit hit, std::optional<double> time = {}) {
        if (hit == hovered && time == hoverTime)
            return;
        hovered = hit;
        hoverTime = time;
        if (thumbnails)
            thumbnails->request_preview(time);
        if (time)
            refresh_preview();
        else
            preview.hide();
        invalidate_timeline();
    }
    void hover_at(POINT p) {
        auto marks = timeline();
        auto hit = marks.hit({p.x, p.y});
        if (hit) {
            double time = hit == TrimStart ? start : hit == TrimEnd ? end : marks.time_at(p.x);
            skim(hit, time);
        } else
            skim(NoTimelineHit);
    }
    void submit_seek() {
        if (!engine || seeking || !pendingSeek ||
            engine->GetReadyState() < MF_MEDIA_ENGINE_READY_HAVE_METADATA)
            return;
        pendingSeek = false;
        submittedTime = requestedTime;
        if (SUCCEEDED(engine->SetCurrentTime(submittedTime))) {
            seeking = true;
            seekStarted = GetTickCount64();
        } else
            resume_playback();
    }
    void seek(double time) {
        requestedTime = std::clamp(time, 0.0, duration);
        pendingSeek = !seeking || requestedTime != submittedTime;
        submit_seek();
        invalidate_timeline();
    }
    void resume_playback() {
        if (resumeWhenReady) {
            resumeWhenReady = false;
            if (requestedTime >= start && requestedTime < end && engine)
                engine->Play();
        }
    }
    void seek_complete() {
        render_video(true);
        seeking = false;
        if (pendingSeek)
            submit_seek();
        else
            resume_playback();
        invalidate_timeline();
    }
    void drag_to(int x) {
        auto marks = timeline();
        double time = marks.time_at(x);
        if (drag != Playhead) {
            time = dragAnchorTime + (x - dragAnchorX) * duration / std::max(1, marks.track.width());
            double gap = std::min(0.05, duration / 2);
            if (drag == TrimStart)
                time = start = std::clamp(time, 0.0, end - gap);
            else
                time = end = std::clamp(time, start + gap, duration);
        }
        if (time != requestedTime)
            seek(time);
        skim(drag, time);
    }
    void finish_drag() {
        drag = NoTimelineHit;
        resumeWhenReady = resumeAfterDrag;
        resumeAfterDrag = false;
        if (!seeking && !pendingSeek)
            resume_playback();
        invalidate_timeline();
    }
    TimelineHit hit_timeline(POINT p) const {
        return timeline().hit({p.x, p.y});
    }
    void render_video(bool refresh = false) {
        framePending |= refresh;
        if (!engine || !IsWindowVisible(window) || IsIconic(window))
            return;
        LONGLONG time{};
        framePending |= engine->OnVideoStreamTick(&time) == S_OK;
        if (framePending && frames.present(video, *engine.Get()) == S_OK)
            framePending = false;
    }
    void fit_initial_window() {
        if (!initialFit || !engine)
            return;
        DWORD width{}, height{};
        if (FAILED(engine->GetVideoAspectRatio(&width, &height)) || !width || !height)
            return;
        initialFit = false;
        if (userAdjusted)
            return;
        RECT bounds{};
        GetWindowRect(window, &bounds);
        int currentWidth = bounds.right - bounds.left, currentHeight = bounds.bottom - bounds.top;
        Box available{px(12), px(title_height) + 1, currentWidth - px(12),
                      currentHeight - px(review_timeline_height + 8)};
        auto fitted = centered_video(available, int(width), int(height));
        int nextWidth = std::min(currentWidth, std::max(px(480), fitted.width() + px(24)));
        int nextHeight = std::min(currentHeight, std::max(px(360),
            fitted.height() + px(title_height + review_timeline_height + 8) + 1));
        auto next = review_bounds(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), nextWidth, nextHeight);
        SetWindowPos(window, nullptr, next.l, next.t, next.width(), next.height(), SWP_NOZORDER | SWP_NOACTIVATE);
    }
    void resize_to_cursor() {
        POINT cursor{};
        GetCursorPos(&cursor);
        Box initial{int(resizeOrigin.left), int(resizeOrigin.top), int(resizeOrigin.right),
                    int(resizeOrigin.bottom)};
        Point delta{int(cursor.x - resizeCursor.x), int(cursor.y - resizeCursor.y)};
        auto bounds = resize_review_window(initial, delta, resizeEdge, px(480), px(360));
        RECT current{}, next{bounds.l, bounds.t, bounds.r, bounds.b};
        GetWindowRect(window, &current);
        if (EqualRect(&current, &next))
            return;
        SetWindowPos(window, nullptr, bounds.l, bounds.t, bounds.width(), bounds.height(),
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    void layout() {
        skim(NoTimelineHit);
        RECT c{};
        GetClientRect(window, &c);
        int barHeight = px(title_height);
        Box available{px(12), barHeight + 1, std::max(px(13), int(c.right) - px(12)),
                      std::max(barHeight + 2, int(c.bottom) - px(review_timeline_height + 8))};
        DWORD x{}, y{};
        if (engine)
            engine->GetVideoAspectRatio(&x, &y);
        auto fitted = centered_video(available, int(x), int(y));
        videoBounds = {fitted.l, fitted.t, fitted.r, fitted.b};
        struct Placement {
            HWND control;
            int x, y, width, height;
        };
        int row = c.bottom - px(52), button = px(38);
        int captionWidth = px(caption_button_width);
        int captionsLeft = c.right - caption_button_count * captionWidth;
        const Placement positions[]{
            {video, fitted.l, fitted.t, fitted.width(), fitted.height()},
            {play, px(14), row, button, button},
            {mute, px(60), row, button, button},
            {save, c.right - px(52), row, button, button},
            {copy, c.right - px(98), row, button, button},
            {minimize, captionsLeft, 0, captionWidth, barHeight},
            {close, captionsLeft + captionWidth, 0, captionWidth, barHeight},
        };
        constexpr UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
        HDWP layout = BeginDeferWindowPos(int(std::size(positions)));
        for (auto [control, left, top, width, height] : positions) {
            if (!layout)
                break;
            layout = DeferWindowPos(layout, control, nullptr, left, top, width, height, flags);
        }
        if (!layout || !EndDeferWindowPos(layout))
            for (auto [control, left, top, width, height] : positions)
                SetWindowPos(control, nullptr, left, top, width, height, flags);
        if (thumbnails)
            thumbnails->set_strip_size(timeline().tile_count());
        InvalidateRect(window, nullptr, FALSE);
    }
    void export_range(bool saveFile) {
        auto request = std::make_unique<ReviewExport>(ReviewExport{source, duration, {start, end}, saveFile});
        if (PostMessageW(owner, review_export_msg, 0, reinterpret_cast<LPARAM>(request.get())))
            request.release();
    }
};

void color_rect(HDC dc, RECT r, COLORREF color) {
    SetDCBrushColor(dc, color);
    FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}
void draw_button(const DRAWITEMSTRUCT& item, Review& review) {
    HDC dc = item.hDC;
    RECT r = item.rcItem;
    bool primary = item.CtlID == copy_id;
    bool caption = item.CtlID >= minimize_id;
    bool pressed = (item.itemState & ODS_SELECTED) != 0;
    bool focus = (item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT);
    if (caption) {
        bool hot = review.hoveredCaption == item.hwndItem;
        auto fill = background;
        if (item.CtlID == close_id && (hot || pressed))
            fill = pressed ? RGB(169, 31, 43) : RGB(196, 43, 54);
        else if (pressed || hot)
            fill = pressed ? RGB(62, 62, 62) : RGB(46, 46, 46);
        color_rect(dc, r, fill);
        color_rect(dc, {r.left, r.top, r.right, r.top + 1}, window_border);
        color_rect(dc, {r.left, r.bottom - 1, r.right, r.bottom}, title_divider);
        if (item.CtlID == close_id)
            color_rect(dc, {r.right - 1, r.top, r.right, r.bottom}, window_border);
        if (focus) {
            RECT outline = r;
            InflateRect(&outline, -review.px(3), -review.px(3));
            DrawFocusRect(dc, &outline);
        }
    } else {
        auto fill = primary ? RGB(224, 224, 224) : RGB(40, 40, 40);
        if (pressed)
            fill = primary ? RGB(190, 190, 190) : RGB(62, 62, 62);
        color_rect(dc, r, dock_background);
        chrome::plate(dc, {r.left + 1, r.top + 1, r.right - 1, r.bottom - 1}, review.px(9), fill,
                      focus ? RGB(205, 205, 205) : primary ? fill : RGB(70, 70, 70));
    }
    auto icon = chrome::ReviewIcon::Close;
    switch (item.CtlID) {
    case play_id:
        icon = review.engine && !review.engine->IsPaused() ? chrome::ReviewIcon::Pause
                                                           : chrome::ReviewIcon::Play;
        break;
    case mute_id:
        icon = review.engine && review.engine->GetMuted() ? chrome::ReviewIcon::Muted
                                                          : chrome::ReviewIcon::Volume;
        break;
    case copy_id:
        icon = chrome::ReviewIcon::Copy;
        break;
    case save_id:
        icon = chrome::ReviewIcon::Save;
        break;
    case minimize_id:
        icon = chrome::ReviewIcon::Minimize;
        break;
    }
    int size = review.px(caption ? 14 : 18), x = (r.right - size) / 2, y = (r.bottom - size) / 2;
    chrome::review_icon(dc, {x, y, x + size, y + size}, icon, primary ? RGB(30, 30, 30) : text_color);
}
void paint(Review& review) {
    PAINTSTRUCT ps{};
    HDC screen = BeginPaint(review.window, &ps);
    int dirtyWidth = ps.rcPaint.right - ps.rcPaint.left, dirtyHeight = ps.rcPaint.bottom - ps.rcPaint.top;
    if (dirtyWidth <= 0 || dirtyHeight <= 0) {
        EndPaint(review.window, &ps);
        return;
    }
    bool buffered = review.prepare_paint_buffer(screen, dirtyWidth, dirtyHeight);
    HDC dc = buffered ? review.paintBuffer : screen;
    int state = buffered ? SaveDC(dc) : 0;
    if (buffered) {
        SelectObject(dc, review.paintBitmap);
        SetViewportOrgEx(dc, -ps.rcPaint.left, -ps.rcPaint.top, nullptr);
        IntersectClipRect(dc, ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right, ps.rcPaint.bottom);
    }
    RECT client{};
    GetClientRect(review.window, &client);
    color_rect(dc, client, background);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, text_color);
    auto titleFont = SelectObject(dc, review.font);
    int captionsLeft = client.right - caption_button_count * review.px(caption_button_width);
    int barHeight = review.px(title_height);
    RECT title{review.px(20), 0, captionsLeft, barHeight};
    DrawTextW(dc, L"Clipcam", -1, &title, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(dc, titleFont);
    RECT border = review.videoBounds;
    InflateRect(&border, 1, 1);
    SetDCBrushColor(dc, RGB(102, 102, 102));
    FrameRect(dc, &border, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    RECT dock{client.left, client.bottom - review.px(review_timeline_height), client.right, client.bottom};
    auto old = SelectObject(dc, review.smallFont);
    if (RectVisible(dc, &dock)) {
        color_rect(dc, dock, dock_background);
        color_rect(dc, {dock.left, dock.top, dock.right, dock.top + 1}, RGB(50, 55, 60));
        auto layout = review.timeline();
        std::optional<int> hoverX;
        if (review.hoverTime)
            hoverX = layout.x_at(*review.hoverTime);
        draw_review_timeline(dc, layout, review.drag ? review.drag : review.hovered, hoverX,
                             review.thumbnails ? review.thumbnails->strip() : std::vector<ReviewThumbnailPtr>{});

        auto elapsed = time_text(review.current(), true) + L" / " + time_text(review.duration, true);
        auto kept = time_text(review.end - review.start, true) + L" kept";
        auto range = time_text(review.start, true) + L"  \u2013  " + time_text(review.end, true) + L"    \u00b7    " + kept;
        RECT elapsedRect{review.px(110), client.bottom - review.px(52), client.right - review.px(110),
                         client.bottom - review.px(14)};
        RECT selectionRect = elapsedRect;
        RECT measure{};
        DrawTextW(dc, elapsed.c_str(), -1, &measure, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        selectionRect.left += measure.right + review.px(16);
        measure = {};
        DrawTextW(dc, range.c_str(), -1, &measure, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        SetTextColor(dc, text_color);
        DrawTextW(dc, elapsed.c_str(), -1, &elapsedRect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        if (selectionRect.right > selectionRect.left) {
            SetTextColor(dc, RGB(154, 230, 211));
            auto& label = measure.right <= selectionRect.right - selectionRect.left ? range : kept;
            DrawTextW(dc, label.c_str(), -1, &selectionRect,
                      DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        }
    }
    SetTextColor(dc, RGB(180, 180, 180));
    RECT messageRect{client.left + review.px(170), 0, captionsLeft - review.px(12), barHeight};
    if (messageRect.right > messageRect.left)
        DrawTextW(dc, review.message.c_str(), -1, &messageRect,
                  DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    SelectObject(dc, old);
    color_rect(dc, {client.left, barHeight - 1, client.right, barHeight}, title_divider);
    SetDCBrushColor(dc, window_border);
    FrameRect(dc, &client, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    if (buffered) {
        BitBlt(screen, ps.rcPaint.left, ps.rcPaint.top, dirtyWidth, dirtyHeight, dc, ps.rcPaint.left,
               ps.rcPaint.top, SRCCOPY);
        RestoreDC(dc, state);
    }
    EndPaint(review.window, &ps);
}
void initialize_engine(Review& review) {
    if (FAILED(MFStartup(MF_VERSION)))
        throw Error("Cannot start video playback.");
    review.mfStarted = true;
    ComPtr<IMFMediaEngineClassFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))))
        throw Error("Cannot create the video player.");
    ComPtr<IMFAttributes> attributes;
    if (FAILED(MFCreateAttributes(&attributes, 3)))
        throw Error("Cannot configure video playback.");
    review.notify = Make<Notify>();
    if (!review.notify)
        throw Error("Cannot create the video player callback.");
    review.notify->target = review.window;
    if (FAILED(attributes->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, review.notify.Get())) ||
        FAILED(review.frames.configure(*attributes.Get())) ||
        FAILED(factory->CreateInstance(0, attributes.Get(), &review.engine)))
        throw Error("Cannot initialize video playback.");
    wchar_t url[32768]{};
    DWORD length = DWORD(std::size(url));
    if (FAILED(UrlCreateFromPathW(review.source.c_str(), url, &length, 0)))
        throw Error("Cannot open the recording path.");
    BSTR source = SysAllocString(url);
    if (!source)
        throw Error("Cannot allocate the recording path.");
    review.engine->SetAutoPlay(TRUE);
    HRESULT result = review.engine->SetSource(source);
    SysFreeString(source);
    if (FAILED(result))
        throw Error("Cannot load the recording.");
}
LRESULT CALLBACK review_proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCCREATE) {
        auto holder =
            reinterpret_cast<std::unique_ptr<Review>*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        auto data = holder->release();
        data->window = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(data));
    }
    auto review = reinterpret_cast<Review*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!review)
        return DefWindowProcW(h, msg, w, l);
    switch (msg) {
    case WM_NCCALCSIZE:
    case WM_NCPAINT:
        return 0;
    case WM_NCACTIVATE:
        return DefWindowProcW(h, msg, w, IsIconic(h) ? l : -1);
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE)
            review->skim(NoTimelineHit);
        if (LOWORD(w) == WA_INACTIVE && review->openingOnTop && IsWindowVisible(h)) {
            review->openingOnTop = false;
            SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        break;
    case WM_NCHITTEST: {
        POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ScreenToClient(h, &point);
        if (review->resize_grip(point))
            return HTCLIENT;
        auto child = ChildWindowFromPointEx(h, point, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED);
        if ((child && child != h && child != review->video) || review->hit_timeline(point))
            return HTCLIENT;
        return HTCAPTION;
    }
    case WM_NCLBUTTONDBLCLK:
        if (w == HTCAPTION)
            return 0;
        break;
    case WM_ENTERSIZEMOVE:
        review->skim(NoTimelineHit);
        review->userAdjusted = true;
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        if (w == SIZE_MINIMIZED)
            review->skim(NoTimelineHit);
        else if (review->video)
            review->layout();
        return 0;
    case WM_GETFONT:
        return reinterpret_cast<LRESULT>(review->smallFont);
    case WM_DPICHANGED: {
        auto suggested = reinterpret_cast<RECT*>(l);
        review->update_fonts();
        SetWindowPos(h, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                     suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_TIMER:
        review->render_video();
        if (review->seeking && GetTickCount64() - review->seekStarted > 100 && review->engine &&
            !review->engine->IsSeeking())
            review->seek_complete();
        if (!review->drag) {
            double time = review->current();
            if (!review->seeking && !review->pendingSeek && review->engine && !review->engine->IsPaused() &&
                time >= review->end) {
                review->engine->Pause();
                review->seek(review->end);
            }
            if (std::abs(time - review->lastPaintTime) > 0.02) {
                review->lastPaintTime = time;
                review->invalidate_timeline();
            }
        }
        return 0;
    case review_thumbnails_msg:
        review->invalidate_timeline();
        review->refresh_preview();
        return 0;
    case media_event:
        if (w == MF_MEDIA_ENGINE_EVENT_LOADEDMETADATA) {
            review->fit_initial_window();
            review->layout();
        }
        if (w == MF_MEDIA_ENGINE_EVENT_CANPLAY)
            review->submit_seek();
        if (w == MF_MEDIA_ENGINE_EVENT_FIRSTFRAMEREADY)
            review->render_video(true);
        if (w == MF_MEDIA_ENGINE_EVENT_SEEKED && review->seeking && !review->engine->IsSeeking())
            review->seek_complete();
        if (w == MF_MEDIA_ENGINE_EVENT_ERROR) {
            review->seeking = review->pendingSeek = review->resumeWhenReady = false;
            review->framePending = false;
            review->message = L"Unable to play this recording";
            InvalidateRect(h, nullptr, FALSE);
        }
        if (w == MF_MEDIA_ENGINE_EVENT_PLAY || w == MF_MEDIA_ENGINE_EVENT_PAUSE ||
            w == MF_MEDIA_ENGINE_EVENT_ENDED)
            SetWindowTextW(review->play, review->engine && !review->engine->IsPaused() ? L"Pause" : L"Play");
        return 0;
    case WM_DRAWITEM:
        draw_button(*reinterpret_cast<DRAWITEMSTRUCT*>(l), *review);
        return TRUE;
    case WM_PAINT:
        paint(*review);
        return 0;
    case WM_COMMAND:
        if (HIWORD(w) != BN_CLICKED)
            return 0;
        if (LOWORD(w) == play_id && review->engine) {
            if (review->engine->IsPaused()) {
                if (review->current() < review->start || review->current() >= review->end) {
                    review->resumeWhenReady = true;
                    review->seek(review->start);
                } else if (review->seeking || review->pendingSeek)
                    review->resumeWhenReady = true;
                else
                    review->engine->Play();
            } else
                review->engine->Pause();
        } else if (LOWORD(w) == mute_id && review->engine) {
            BOOL muted = !review->engine->GetMuted();
            review->engine->SetMuted(muted);
            SetWindowTextW(review->mute, muted ? L"Unmute" : L"Mute");
        } else if (LOWORD(w) == copy_id || LOWORD(w) == save_id)
            review->export_range(LOWORD(w) == save_id);
        else if (LOWORD(w) == minimize_id)
            ShowWindow(h, SW_MINIMIZE);
        else if (LOWORD(w) == close_id)
            DestroyWindow(h);
        return 0;
    case WM_LBUTTONDOWN: {
        POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        int resize = review->resize_grip(p);
        if (resize) {
            review->skim(NoTimelineHit);
            review->userAdjusted = true;
            review->resizeEdge = resize;
            GetWindowRect(h, &review->resizeOrigin);
            GetCursorPos(&review->resizeCursor);
            SetCapture(h);
            return 0;
        }
        auto hit = review->hit_timeline(p);
        if (hit) {
            review->requestedTime = review->current();
            review->drag = hit == TimelineTrack ? Playhead : hit;
            review->dragAnchorX = p.x;
            review->dragAnchorTime = hit == TrimStart ? review->start : review->end;
            review->resumeWhenReady = false;
            review->resumeAfterDrag = review->engine && !review->engine->IsPaused();
            if (review->resumeAfterDrag)
                review->engine->Pause();
            SetCapture(h);
            review->drag_to(p.x);
            review->invalidate_timeline();
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (review->resizeEdge) {
            review->resize_to_cursor();
        } else if (review->drag) {
            review->drag_to(GET_X_LPARAM(l));
        } else {
            POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            if (!review->resize_grip(point) && review->hit_timeline(point)) {
                review->hover_at(point);
                TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, h, 0};
                TrackMouseEvent(&tracking);
            } else
                review->skim(NoTimelineHit);
        }
        return 0;
    case WM_NCMOUSEMOVE:
        if (!review->drag)
            review->skim(NoTimelineHit);
        break;
    case WM_LBUTTONUP:
        if (review->resizeEdge) {
            review->resizeEdge = 0;
            ReleaseCapture();
            return 0;
        }
        if (review->drag) {
            review->drag_to(GET_X_LPARAM(l));
            review->finish_drag();
            ReleaseCapture();
            review->hover_at({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
        }
        return 0;
    case WM_CAPTURECHANGED:
        review->resizeEdge = 0;
        if (review->drag) {
            review->finish_drag();
            review->skim(NoTimelineHit);
        }
        return 0;
    case WM_MOUSELEAVE:
        if (!review->drag)
            review->skim(NoTimelineHit);
        return 0;
    case WM_SETCURSOR: {
        if (reinterpret_cast<HWND>(w) != h)
            break;
        POINT point{};
        GetCursorPos(&point);
        ScreenToClient(h, &point);
        int resize = review->resizeEdge ? review->resizeEdge : review->resize_grip(point);
        if (resize) {
            LPCWSTR cursor = resize == (Left | Top) || resize == (Right | Bottom)   ? IDC_SIZENWSE
                             : resize == (Right | Top) || resize == (Left | Bottom) ? IDC_SIZENESW
                             : resize & (Left | Right)                              ? IDC_SIZEWE
                                                                                    : IDC_SIZENS;
            SetCursor(LoadCursorW(nullptr, cursor));
            return TRUE;
        }
        auto hit = review->drag ? review->drag : review->hit_timeline(point);
        if (hit) {
            SetCursor(LoadCursorW(nullptr, hit == TrimStart || hit == TrimEnd ? IDC_SIZEWE : IDC_HAND));
            return TRUE;
        }
        return DefWindowProcW(h, msg, w, l);
    }
    case WM_KEYDOWN:
        if (w == VK_SPACE)
            SendMessageW(h, WM_COMMAND, MAKEWPARAM(play_id, BN_CLICKED), 0);
        else if (w == VK_LEFT || w == VK_RIGHT)
            review->seek(review->current() + (w == VK_LEFT ? -1.0 : 1.0));
        else if (w == VK_ESCAPE)
            DestroyWindow(h);
        return 0;
    case WM_CLOSE:
        DestroyWindow(h);
        return 0;
    case WM_NCDESTROY:
        SetWindowLongPtrW(h, GWLP_USERDATA, 0);
        if (review->windowSlot)
            *review->windowSlot = nullptr;
        delete review;
        break;
    }
    return DefWindowProcW(h, msg, w, l);
}
HWND make_button(HWND parent, int id, const wchar_t* text) {
    return CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 1, 1,
                         parent, reinterpret_cast<HMENU>(INT_PTR(id)), GetModuleHandleW(nullptr), nullptr);
}
LRESULT CALLBACK caption_button_proc(HWND h, UINT message, WPARAM w, LPARAM l, UINT_PTR id,
                                     DWORD_PTR context) {
    auto& review = *reinterpret_cast<Review*>(context);
    if (message == WM_MOUSEMOVE && review.hoveredCaption != h) {
        review.hoveredCaption = h;
        TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, h, 0};
        TrackMouseEvent(&tracking);
        InvalidateRect(h, nullptr, FALSE);
    } else if (message == WM_MOUSELEAVE) {
        if (review.hoveredCaption == h)
            review.hoveredCaption = nullptr;
        InvalidateRect(h, nullptr, FALSE);
    } else if (message == WM_NCDESTROY)
        RemoveWindowSubclass(h, caption_button_proc, id);
    return DefSubclassProc(h, message, w, l);
}
LRESULT CALLBACK video_proc(HWND h, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR context) {
    if (message == WM_NCHITTEST)
        return HTTRANSPARENT;
    if (message == WM_LBUTTONDOWN) {
        POINT cursor{};
        GetCursorPos(&cursor);
        ReleaseCapture();
        SendMessageW(GetParent(h), WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(cursor.x, cursor.y));
        return 0;
    }
    if (message == WM_ERASEBKGND)
        return 1;
    if (message == WM_PAINT) {
        auto review = reinterpret_cast<Review*>(context);
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(h, &ps);
        if (!review->frames.has_frame())
            color_rect(dc, ps.rcPaint, background);
        EndPaint(h, &ps);
        return 0;
    }
    return DefSubclassProc(h, message, w, l);
}
} // namespace

void ReviewWindow::open(HWND owner, const fs::path& source, double duration, HMONITOR monitorHandle) {
    if (!(duration > 0) || !std::isfinite(duration))
        throw Error("The recording has no playable duration.");
    close();
    static const ATOM atom = [] {
        WNDCLASSW wc{};
        wc.lpfnWndProc = review_proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"ClipCam.Review";
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(IDI_CLIPCAM));
        return RegisterClassW(&wc);
    }();
    auto data = std::make_unique<Review>();
    data->owner = owner;
    data->windowSlot = &window;
    data->source = source;
    data->duration = data->end = duration;
    auto raw = data.get();
    MONITORINFO monitor{sizeof(monitor)};
    if (!GetMonitorInfoW(monitorHandle, &monitor)) {
        POINT cursor{};
        GetCursorPos(&cursor);
        monitorHandle = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    }
    UINT dpi = 96, yDpi = 96;
    GetDpiForMonitor(monitorHandle, MDT_EFFECTIVE_DPI, &dpi, &yDpi);
    auto bounds = review_bounds(monitorHandle, MulDiv(980, dpi, 96), MulDiv(720, dpi, 96));
    // Edge resizing belongs to the review window, which draws its own frame.
    window = CreateWindowExW(WS_EX_APPWINDOW | WS_EX_TOPMOST, MAKEINTATOM(atom), L"Clipcam",
                             WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
                             bounds.l, bounds.t, bounds.width(), bounds.height(), owner, nullptr,
                             GetModuleHandleW(nullptr), &data);
    if (!window)
        throw Error("Cannot open the recording review window.");
    const DWORD noBorder = DWMWA_COLOR_NONE;
    DwmSetWindowAttribute(window, DWMWA_BORDER_COLOR, &noBorder, sizeof(noBorder));
    const DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_ROUND;
    DwmSetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
    try {
        raw->video = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_BLACKRECT, 0, 0, 1, 1, window,
                                   nullptr, GetModuleHandleW(nullptr), nullptr);
        raw->play = make_button(window, play_id, L"Pause");
        raw->mute = make_button(window, mute_id, L"Mute");
        raw->copy = make_button(window, copy_id, L"Copy");
        raw->save = make_button(window, save_id, L"Save");
        raw->minimize = make_button(window, minimize_id, L"Minimize");
        raw->close = make_button(window, close_id, L"Close");
        if (!raw->video || !raw->play || !raw->mute || !raw->copy || !raw->save || !raw->minimize || !raw->close)
            throw Error("Cannot create playback controls.");
        for (auto button : {raw->minimize, raw->close})
            if (!SetWindowSubclass(button, caption_button_proc, 1, reinterpret_cast<DWORD_PTR>(raw)))
                throw Error("Cannot initialize the title bar controls.");
        if (!SetWindowSubclass(raw->video, video_proc, 1, reinterpret_cast<DWORD_PTR>(raw)))
            throw Error("Cannot initialize the video surface.");
        raw->update_fonts();
        HWND tips = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr,
                                    WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0, 0, 0, window, nullptr,
                                    GetModuleHandleW(nullptr), nullptr);
        if (tips) {
            SetWindowDisplayAffinity(tips, WDA_EXCLUDEFROMCAPTURE);
            for (auto [control, label] :
                 {std::pair{raw->play, L"Play or pause"}, std::pair{raw->mute, L"Mute or unmute"},
                  std::pair{raw->copy, L"Copy selection"}, std::pair{raw->save, L"Save selection"},
                  std::pair{raw->minimize, L"Minimize"}, std::pair{raw->close, L"Close"}}) {
                TOOLINFOW tool{sizeof(tool)};
                tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
                tool.hwnd = window;
                tool.uId = reinterpret_cast<UINT_PTR>(control);
                tool.lpszText = const_cast<wchar_t*>(label);
                SendMessageW(tips, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
            }
        }
        raw->thumbnails = std::make_unique<ReviewThumbnails>(window, source, duration);
        raw->layout();
        initialize_engine(*raw);
        if (!SetTimer(window, 1, 16, nullptr))
            throw Error("Cannot start the video preview.");
        SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        SetForegroundWindow(window);
        UpdateWindow(window);
    } catch (...) {
        DestroyWindow(window);
        window = nullptr;
        throw;
    }
}
void ReviewWindow::close() {
    if (window && IsWindow(window))
        DestroyWindow(window);
    window = nullptr;
}
void ReviewWindow::status(const wchar_t* text) {
    if (window && IsWindow(window)) {
        auto review = reinterpret_cast<Review*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (review) {
            review->message = text;
            InvalidateRect(window, nullptr, FALSE);
        }
    }
}
bool ReviewWindow::translate(MSG& message) const {
    return window && IsWindow(window) && GetAncestor(message.hwnd, GA_ROOT) == window &&
           IsDialogMessageW(window, &message);
}
} // namespace cc
