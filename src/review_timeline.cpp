#include "review_timeline.h"
#include "capture_chrome.h"
#include <dwmapi.h>

namespace cc {
namespace {
constexpr COLORREF well = RGB(12, 14, 16), trim = RGB(121, 224, 199), trimHot = RGB(173, 250, 230);
constexpr COLORREF playhead = RGB(248, 250, 251), skimmer = RGB(255, 184, 112);

void fill(HDC dc, Box box, COLORREF color) {
    if (box.valid()) {
        RECT r{box.l, box.t, box.r, box.b};
        SetDCBrushColor(dc, color);
        FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
}
void polygon(HDC dc, const POINT* points, int count, COLORREF color) {
    auto pen = SelectObject(dc, GetStockObject(NULL_PEN));
    auto brush = SelectObject(dc, GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc, color);
    Polygon(dc, points, count);
    SelectObject(dc, brush);
    SelectObject(dc, pen);
}
void draw_frame(HDC dc, Box area, const ReviewThumbnail& frame, bool cover) {
    int width = frame.width, height = frame.height;
    int left = 0, top = 0;
    if (cover) {
        if (int64_t(width) * area.height() > int64_t(height) * area.width()) {
            width = std::max(1, height * area.width() / area.height());
            left = (frame.width - width) / 2;
        } else {
            height = std::max(1, width * area.height() / area.width());
            top = (frame.height - height) / 2;
        }
    } else
        area = centered_video(area, width, height);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = frame.width;
    info.bmiHeader.biHeight = -frame.height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    int mode = SetStretchBltMode(dc, HALFTONE);
    POINT origin{};
    SetBrushOrgEx(dc, 0, 0, &origin);
    StretchDIBits(dc, area.l, area.t, area.width(), area.height(), left, top, width, height,
                  frame.pixels.data(), &info, DIB_RGB_COLORS, SRCCOPY);
    SetStretchBltMode(dc, mode);
    SetBrushOrgEx(dc, origin.x, origin.y, nullptr);
}
void dim_ends(HDC dc, Box track, int start, int end) {
    if (start == track.l && end == track.r)
        return;
    auto mask = CreateCompatibleDC(dc);
    if (!mask)
        return;
    auto bitmap = CreateCompatibleBitmap(dc, 1, 1);
    if (bitmap) {
        auto old = SelectObject(mask, bitmap);
        SetPixelV(mask, 0, 0, RGB(8, 10, 12));
        const BLENDFUNCTION blend{AC_SRC_OVER, 0, 181, 0};
        for (auto area : {Box{track.l, track.t, start, track.b}, Box{end, track.t, track.r, track.b}})
            if (area.valid())
                AlphaBlend(dc, area.l, area.t, area.width(), area.height(), mask, 0, 0, 1, 1, blend);
        SelectObject(mask, old);
        DeleteObject(bitmap);
    }
    DeleteDC(mask);
}
void draw_ruler(HDC dc, const ReviewTimelineLayout& marks) {
    auto r = marks.ruler;
    double desired = std::max(0.05, marks.duration * marks.px(75) / std::max(1, r.width()));
    double power = std::pow(10.0, std::floor(std::log10(desired)));
    double units = desired / power;
    double step = power * (units <= 1.0 ? 1.0 : units <= 2.0 ? 2.0 : units <= 5.0 ? 5.0 : 10.0);
    if (desired >= 10.0)
        for (double interval : {10., 15., 30., 60., 120., 300., 600., 900., 1800., 3600.})
            if (interval >= desired) {
                step = interval;
                break;
            }
    SetTextColor(dc, RGB(157, 163, 169));
    for (int index = 0; index * step / 5 <= marks.duration; ++index) {
        double time = index * step / 5;
        int x = marks.x_at(time);
        bool major = index % 5 == 0;
        fill(dc, {x, r.b - marks.px(major ? 7 : 4), x + 1, r.b},
             major ? RGB(103, 112, 122) : RGB(60, 66, 72));
        if (major && x <= r.r - marks.px(48)) {
            auto label = time_text(time, step < 1.0);
            RECT text{x, r.t, r.r, r.b - marks.px(8)};
            DrawTextW(dc, label.c_str(), -1, &text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
    }
}
} // namespace

std::wstring time_text(double seconds, bool precise) {
    auto hundredths = std::max(0LL, std::llround(seconds * 100));
    auto total = hundredths / 100;
    wchar_t buffer[48]{};
    if (total >= 3600)
        swprintf_s(buffer, L"%lld:%02lld:%02lld", total / 3600, (total / 60) % 60, total % 60);
    else
        swprintf_s(buffer, L"%lld:%02lld", total / 60, total % 60);
    std::wstring result = buffer;
    if (precise) {
        swprintf_s(buffer, L".%02lld", hundredths % 100);
        result += buffer;
    }
    return result;
}

void draw_review_timeline(HDC dc, const ReviewTimelineLayout& layout, TimelineHit active,
                          std::optional<int> hoverX, const std::vector<ReviewThumbnailPtr>& tiles) {
    auto px = [&](int value) { return layout.px(value); };
    auto lane = layout.track;
    if (!lane.valid())
        return;
    draw_ruler(dc, layout);
    chrome::plate(dc, {lane.l - 1, lane.t - 1, lane.r + 1, lane.b + 1}, px(4), well, RGB(58, 64, 68));
    int count = layout.tile_count();
    for (int i = 0; i < count; ++i) {
        int left = lane.l + i * lane.width() / count;
        int right = lane.l + (i + 1) * lane.width() / count;
        Box tile{left, lane.t + px(2), right - 1, lane.b - px(2)};
        if (!tile.valid())
            continue;
        if (size_t(i) < tiles.size() && tiles[i])
            draw_frame(dc, tile, *tiles[i], true);
        else
            fill(dc, tile, RGB(35, 40, 45));
    }
    dim_ends(dc, lane, layout.start, layout.end);
    for (int y : {lane.t, lane.b - px(2)})
        fill(dc, {layout.start, y, layout.end, y + px(2)}, trim);
    for (auto [hit, gate] : {std::pair{TrimStart, layout.trimStart}, std::pair{TrimEnd, layout.trimEnd}}) {
        auto color = hit == active ? trimHot : trim;
        chrome::plate(dc, gate, px(4), color, color);
        // Square the inner edge where the gate meets the selected filmstrip.
        int inner = hit == TrimStart ? gate.r - px(4) : gate.l;
        fill(dc, {inner, gate.t, inner + px(4), gate.b}, color);
        int center = (gate.l + gate.r) / 2, middle = (gate.t + gate.b) / 2;
        for (int grip : {center - px(2), center + px(1)})
            fill(dc, {grip, middle - px(6), grip + px(1), middle + px(6)}, RGB(37, 99, 88));
    }
    int x = layout.playhead;
    fill(dc, {x - px(1), lane.t, x + px(2), lane.b}, RGB(21, 23, 25));
    fill(dc, {x, lane.t - px(5), x + px(1), lane.b + px(3)}, playhead);
    const POINT cap[]{{x - px(5), lane.t - px(8)},
                      {x + px(6), lane.t - px(8)},
                      {x + px(6), lane.t - px(4)},
                      {x, lane.t + 1},
                      {x - px(5), lane.t - px(4)}};
    polygon(dc, cap, int(std::size(cap)), playhead);
    if (hoverX && *hoverX != x)
        fill(dc, {*hoverX, lane.t - px(4), *hoverX + px(1), lane.b}, skimmer);
}

ReviewPreview::~ReviewPreview() {
    if (window)
        DestroyWindow(window);
    if (bitmap)
        DeleteObject(bitmap);
    if (buffer)
        DeleteDC(buffer);
}
void ReviewPreview::hide() {
    if (window && IsWindowVisible(window))
        ShowWindow(window, SW_HIDE);
    frame.reset();
}
void ReviewPreview::show(HWND owner, const ReviewTimelineLayout& layout, int x, double time,
                         ReviewThumbnailPtr image) {
    if (!image)
        return;
    if (!window) {
        static const ATOM atom = [] {
            WNDCLASSW wc{};
            wc.lpfnWndProc = procedure;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.lpszClassName = L"ClipCam.ReviewPreview";
            wc.style = CS_DROPSHADOW;
            return RegisterClassW(&wc);
        }();
        if (!atom)
            return;
        window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, MAKEINTATOM(atom),
                                 L"", WS_POPUP, 0, 0, 0, 0, owner, nullptr, GetModuleHandleW(nullptr), this);
        if (!window)
            return;
        const DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_ROUND;
        DwmSetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
    }
    auto px = [&](int value) { return layout.px(value); };
    int maxHeight = std::clamp(layout.ruler.t - px(90), px(48), px(168));
    auto fitted = centered_video({0, 0, px(284), maxHeight}, image->width, image->height);
    int width = std::max(px(136), fitted.width() + px(12)), height = fitted.height() + px(36);
    POINT anchor{x, layout.ruler.t - px(6)};
    ClientToScreen(owner, &anchor);
    RECT client{};
    GetClientRect(owner, &client);
    MapWindowPoints(owner, nullptr, reinterpret_cast<POINT*>(&client), 2);
    int left = std::clamp(int(anchor.x) - width / 2, int(client.left) + px(16),
                          std::max(int(client.left) + px(16), int(client.right) - width - px(16)));
    auto nextTimestamp = time_text(time, true);
    bool repaint = frame != image || timestamp != nextTimestamp || dpi != layout.dpi;
    frame = std::move(image);
    timestamp = std::move(nextTimestamp);
    dpi = layout.dpi;
    RECT previous{};
    GetWindowRect(window, &previous);
    if (!IsWindowVisible(window) || previous.left != left || previous.bottom != anchor.y ||
        previous.right - previous.left != width || previous.bottom - previous.top != height)
        SetWindowPos(window, HWND_TOP, left, anchor.y - height, width, height,
                     SWP_SHOWWINDOW | SWP_NOACTIVATE);
    if (repaint)
        InvalidateRect(window, nullptr, FALSE);
}
void ReviewPreview::paint(HDC screen, RECT client) {
    if (!buffer)
        buffer = CreateCompatibleDC(screen);
    if (buffer && (client.right > capacity.cx || client.bottom > capacity.cy)) {
        SIZE next{std::max(client.right, capacity.cx), std::max(client.bottom, capacity.cy)};
        if (auto bitmapNext = CreateCompatibleBitmap(screen, next.cx, next.cy)) {
            if (bitmap)
                DeleteObject(bitmap);
            bitmap = bitmapNext;
            capacity = next;
        }
    }
    bool buffered = buffer && client.right <= capacity.cx && client.bottom <= capacity.cy;
    auto dc = buffered ? buffer : screen;
    auto oldBitmap = buffered ? SelectObject(dc, bitmap) : nullptr;
    auto px = [&](int value) { return MulDiv(value, dpi, 96); };
    int width = client.right, height = client.bottom;
    fill(dc, {0, 0, width, height}, RGB(17, 20, 23));
    chrome::plate(dc, {0, 0, width, height}, px(9), RGB(26, 30, 34), RGB(83, 92, 101));
    Box content{px(6), px(6), width - px(6), height - px(30)};
    fill(dc, content, well);
    if (frame && content.valid())
        draw_frame(dc, content, *frame, false);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, playhead);
    auto font = reinterpret_cast<HFONT>(SendMessageW(GetWindow(window, GW_OWNER), WM_GETFONT, 0, 0));
    auto oldFont = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    RECT label{0, height - px(30), width, height};
    DrawTextW(dc, timestamp.c_str(), -1, &label, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, oldFont);
    if (buffered) {
        BitBlt(screen, 0, 0, width, height, dc, 0, 0, SRCCOPY);
        SelectObject(dc, oldBitmap);
    }
}
LRESULT CALLBACK ReviewPreview::procedure(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(h, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto preview = reinterpret_cast<ReviewPreview*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (msg == WM_NCHITTEST)
        return HTTRANSPARENT;
    if (msg == WM_MOUSEACTIVATE)
        return MA_NOACTIVATE;
    if (msg == WM_ERASEBKGND)
        return 1;
    if (msg == WM_PAINT && preview) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(h, &ps);
        RECT client{};
        GetClientRect(h, &client);
        preview->paint(dc, client);
        EndPaint(h, &ps);
        return 0;
    }
    if (msg == WM_NCDESTROY && preview)
        preview->window = nullptr;
    return DefWindowProcW(h, msg, w, l);
}
} // namespace cc
