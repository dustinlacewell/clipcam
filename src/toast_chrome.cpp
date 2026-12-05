#include "toast_chrome.h"
#include "capture_chrome.h"
#include <algorithm>

namespace cc {
ToastLayout::ToastLayout(int width, int height, UINT dpi) {
    auto px = [dpi](int n) { return MulDiv(n, dpi, 96); };
    card = {0, 0, width, height};
    icon = {px(16), px(20), px(52), px(56)};
    title = {px(68), px(16), width - px(54), px(40)};
    detail = {px(68), px(42), width - px(20), px(79)};
    progress = {px(68), px(66), width - px(20), px(72)};
    percentage = {width - px(64), px(26), width - px(20), px(48)};
    action = {px(68), px(83), width - px(20), px(104)};
    dismiss = {width - px(44), px(8), width - px(8), px(44)};
}
void draw_toast(HDC dc, const ToastLayout& layout, UINT dpi, const ToastVisual& visual) {
    auto px = [dpi](int n) { return MulDiv(n, dpi, 96); };
    constexpr COLORREF surface = RGB(27, 27, 27), border = RGB(70, 70, 70), tile = RGB(46, 46, 46);
    constexpr COLORREF foreground = RGB(240, 240, 240), muted = RGB(182, 182, 182);
    bool inProgress = visual.percent >= 0;
    bool actionable = visual.action != ToastAction::None;
    chrome::plate(dc, {layout.card.l, layout.card.t, layout.card.r - 1, layout.card.b - 1}, px(14), surface,
                  border);
    chrome::plate(dc, layout.icon, px(11), tile, tile);
    Box glyph{layout.icon.l + px(9), layout.icon.t + px(9), layout.icon.r - px(9), layout.icon.b - px(9)};
    if (actionable || inProgress || visual.title == L"Finishing recording") {
        auto icon = inProgress || !actionable                   ? MenuIcon::Video
                    : visual.action == ToastAction::SaveCapture ? MenuIcon::Screenshot
                                                                : MenuIcon::Check;
        chrome::menu_icon(dc, glyph, icon, chrome::accent);
    } else
        chrome::review_icon(dc, glyph, chrome::ReviewIcon::Close, RGB(218, 218, 218));

    auto heading = CreateFontW(-px(14), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0,
                               CLEARTYPE_QUALITY, 0, L"Segoe UI Variable Text");
    auto body = CreateFontW(-px(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0,
                            CLEARTYPE_QUALITY, 0, L"Segoe UI Variable Text");
    auto label = CreateFontW(-px(12), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0,
                             CLEARTYPE_QUALITY, 0, L"Segoe UI Variable Text");
    auto original = SelectObject(dc, heading);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, foreground);
    RECT title = rect(layout.title);
    if (inProgress) {
        title.top += px(10);
        title.bottom += px(10);
        title.right = layout.percentage.l - px(8);
    }
    DrawTextW(dc, visual.title.c_str(), -1, &title, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    if (inProgress) {
        auto value = std::to_wstring(visual.percent) + L"%";
        RECT percentage = rect(layout.percentage);
        SetTextColor(dc, chrome::accent);
        DrawTextW(dc, value.c_str(), -1, &percentage, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        chrome::plate(dc, layout.progress, px(3), RGB(65, 65, 65), RGB(65, 65, 65));
        int length = layout.progress.width() * std::clamp(visual.percent, 0, 100) / 100;
        if (length > 0) {
            Box fill = layout.progress;
            fill.r = fill.l + length;
            chrome::plate(dc, fill, px(3), chrome::accent, chrome::accent);
        }
    } else {
        SelectObject(dc, body);
        SetTextColor(dc, muted);
        RECT detail = rect(layout.detail);
        if (!actionable)
            detail.bottom = layout.card.b - px(12);
        DrawTextW(dc, visual.detail.c_str(), -1, &detail, DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS);
        if (actionable) {
            SelectObject(dc, label);
            SetTextColor(dc, visual.hovered == 1 ? RGB(255, 255, 255) : chrome::accent);
            RECT action = rect(layout.action);
            const wchar_t* text =
                visual.action == ToastAction::ReviewVideo ? L"Review recording  →" : L"Save screenshot  →";
            DrawTextW(dc, text, -1, &action, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            if (visual.hovered == 2)
                chrome::plate(dc, layout.dismiss, px(9), RGB(57, 57, 57), RGB(57, 57, 57));
            Box close{layout.dismiss.l + px(10), layout.dismiss.t + px(10), layout.dismiss.r - px(10),
                      layout.dismiss.b - px(10)};
            chrome::review_icon(dc, close, chrome::ReviewIcon::Close, muted);
        }
    }
    SelectObject(dc, original);
    DeleteObject(label);
    DeleteObject(body);
    DeleteObject(heading);
}
} // namespace cc
