#pragma once
#include "toolbar.h"
#include "popup_menu.h"
#include "selection_handles.h"
namespace cc::chrome {
constexpr COLORREF panel = RGB(31, 31, 31), edge = RGB(70, 70, 70), accent = RGB(225, 225, 225);
enum class ReviewIcon { Play, Pause, Volume, Muted, Copy, Save, Minimize, Close };
void plate(HDC, Box, int radius, COLORREF fill, COLORREF outline);
void resize_handles(HDC, const SelectionHandles&);
void button(const DRAWITEMSTRUCT&, const Tools&, double scale, bool hovered, bool video);
void menu_icon(HDC, Box, MenuIcon, COLORREF);
void review_icon(HDC, Box, ReviewIcon, COLORREF);
} // namespace cc::chrome
