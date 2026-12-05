#pragma once
#include "geometry.h"
#include <array>

namespace cc {
struct ResizeHandle {
    int grip;
    Point first, bend, last; // Straight bars start at the bend.
};
struct SelectionGesture {
    int grip;
    bool ink;
};

struct SelectionHandles {
    Box area;
    int thickness, reach;
    std::array<ResizeHandle, 8> handles;

    SelectionHandles(Box b, int dpi) : area(b) {
        auto px = [dpi](int n) { return std::max(1, (n * dpi + 48) / 96); };
        int w = std::max(0, b.width() - 1), h = std::max(0, b.height() - 1);
        int l = b.l, t = b.t, r = l + w, bottom = t + h;
        int cx = l + w / 2, cy = t + h / 2;
        // Shorten the grips on small snips to preserve a gap between neighboring controls.
        int armX = std::min(px(19), w / 5), armY = std::min(px(19), h / 5);
        int barX = std::min(px(16), w / 8), barY = std::min(px(16), h / 8);
        thickness = std::clamp(std::min(w, h) / 7, 1, px(6));
        reach = px(11);
        handles = {{{Left | Top, {l + armX, t}, {l, t}, {l, t + armY}},
                    {Right | Top, {r - armX, t}, {r, t}, {r, t + armY}},
                    {Left | Bottom, {l, bottom - armY}, {l, bottom}, {l + armX, bottom}},
                    {Right | Bottom, {r, bottom - armY}, {r, bottom}, {r - armX, bottom}},
                    {Top, {cx - barX, t}, {cx - barX, t}, {cx + barX, t}},
                    {Bottom, {cx - barX, bottom}, {cx - barX, bottom}, {cx + barX, bottom}},
                    {Left, {l, cy - barY}, {l, cy - barY}, {l, cy + barY}},
                    {Right, {r, cy - barY}, {r, cy - barY}, {r, cy + barY}}}};
    }
    int hit(Point p) const {
        if (!area.valid())
            return New;
        auto dx = std::min(std::abs(p.x - area.l), std::abs(p.x - (area.r - 1)));
        auto dy = std::min(std::abs(p.y - area.t), std::abs(p.y - (area.b - 1)));
        bool inside = area.contains(p);
        int rx = inside ? std::min(reach, (area.width() - 1) / 3) : reach;
        int ry = inside ? std::min(reach, (area.height() - 1) / 3) : reach;
        if (dx > rx && dy > ry)
            return inside ? Move : New;
        int best = reach * reach + 1, result = New;
        auto consider = [&](int grip, Point a, Point b) {
            Point nearest =
                bounded(p, {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)});
            int x = std::abs(nearest.x - p.x), y = std::abs(nearest.y - p.y);
            if (x > rx || y > ry)
                return;
            int distance = x * x + y * y;
            if (distance < best) {
                best = distance;
                result = grip;
            }
        };
        for (const auto& h : handles) {
            consider(h.grip, h.first, h.bend);
            consider(h.grip, h.bend, h.last);
        }
        if (result != New)
            return result;
        // The thin border between handles also accepts single-axis resizing.
        if (p.y >= area.t && p.y < area.b && dx <= rx)
            return p.x < area.l + area.width() / 2 ? Left : Right;
        if (p.x >= area.l && p.x < area.r && dy <= ry)
            return p.y < area.t + area.height() / 2 ? Top : Bottom;
        return inside ? Move : New;
    }
    SelectionGesture gesture(Point p, bool drawingTool) const {
        int grip = hit(p);
        return {grip, drawingTool && grip == Move};
    }
};
} // namespace cc
