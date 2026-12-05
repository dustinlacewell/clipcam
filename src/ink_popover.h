#pragma once
#include "ink.h"

namespace cc {
enum class PaintPart { Outline, Fill };
class InkPopover {
  public:
    void open(HWND canvas, HWND anchor, Box toolbar, Box monitor, double dpiScale, PaintPart part,
              InkStyle& style, CustomColors& colors);
    bool close();
    bool visible() const {
        return window != nullptr;
    }
    bool owns(HWND h) const {
        return window && (window == h || IsChild(window, h));
    }
    bool navigate(MSG& msg);

  private:
    HWND window{}, anchor{};
    HFONT font{};
    std::unique_ptr<Surface> buffer;
    InkStyle* ink{};
    CustomColors* customColors{};
    PaintPart part{};
    double scale{};
    Box sample{};
    InkPaint& paint();
    int px(int n) const;
    void controls();
    void sync();
    void draw(HDC);
    void draw_button(const DRAWITEMSTRUCT&);
    void choose(int id);
    static INT_PTR CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
};
} // namespace cc
