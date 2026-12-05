#include "tray_icon.h"
#include <objidl.h>
#include <gdiplus.h>
#include <initializer_list>
namespace cc {
TrayIcons::TrayIcons() {
    using namespace Gdiplus;
    for (int i = 0; i < 3; ++i) {
        Bitmap icon(32, 32, PixelFormat32bppARGB);
        {
            Graphics g(&icon);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            SolidBrush base(Color(255, 24, 34, 44));
            g.FillEllipse(&base, 0, 0, 32, 32);
            Pen corners(Color(255, 229, 244, 251), 2.5f);
            for (int x : {7, 25})
                for (int y : {7, 25}) {
                    g.DrawLine(&corners, x, y, x < 16 ? x + 6 : x - 6, y);
                    g.DrawLine(&corners, x, y, x, y < 16 ? y + 6 : y - 6);
                }
            SolidBrush dot(i == 1   ? Color(255, 255, 76, 74)
                           : i == 2 ? Color(255, 255, 197, 65)
                                    : Color(255, 79, 209, 234));
            g.FillEllipse(&dot, 11, 11, 10, 10);
        }
        icon.GetHICON(&icons[i]);
    }
}
TrayIcons::~TrayIcons() {
    for (auto icon : icons)
        if (icon)
            DestroyIcon(icon);
}
} // namespace cc
