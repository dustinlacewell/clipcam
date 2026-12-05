#pragma once
#include "compression_progress.h"
#include "geometry.h"

namespace cc {
struct ToastLayout {
    Box card, icon, title, detail, progress, percentage, action, dismiss;
    ToastLayout(int width, int height, UINT dpi);
};
struct ToastVisual {
    const std::wstring& title;
    const std::wstring& detail;
    ToastAction action;
    int percent;
    int hovered;
};
void draw_toast(HDC dc, const ToastLayout& layout, UINT dpi, const ToastVisual& visual);
} // namespace cc
