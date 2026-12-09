#pragma once
#include <algorithm>
#include <cstdlib>

namespace cc {
struct Point {
    int x{}, y{};
};
struct Box {
    int l{}, t{}, r{}, b{};
    bool operator==(const Box&) const = default;
    int width() const {
        return r - l;
    }
    int height() const {
        return b - t;
    }
    bool valid() const {
        return r > l && b > t;
    }
    bool contains(Point p) const {
        return p.x >= l && p.x < r && p.y >= t && p.y < b;
    }
    Box shifted(int x, int y) const {
        return {l + x, t + y, r + x, b + y};
    }
};
inline Box between(Point a, Point b) {
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
}
inline Box intersect(Box a, Box b) {
    return {std::max(a.l, b.l), std::max(a.t, b.t), std::min(a.r, b.r), std::min(a.b, b.b)};
}
inline Point bounded(Point p, Box b) {
    return {std::clamp(p.x, b.l, b.r), std::clamp(p.y, b.t, b.b)};
}
enum Grip { New = 0, Left = 1, Right = 2, Top = 4, Bottom = 8, Move = 16 };
inline Box dragged(Box start, Point anchor, Point now, int handle, Box limits) {
    now = bounded(now, limits);
    if (handle == New)
        return between(anchor, now);
    int x = now.x - anchor.x, y = now.y - anchor.y;
    if (handle == Move)
        return start.shifted(std::clamp(x, limits.l - start.l, limits.r - start.r),
                             std::clamp(y, limits.t - start.t, limits.b - start.b));
    if (handle & Left)
        start.l = std::clamp(start.l + x, limits.l, start.r - 1);
    if (handle & Right)
        start.r = std::clamp(start.r + x, start.l + 1, limits.r);
    if (handle & Top)
        start.t = std::clamp(start.t + y, limits.t, start.b - 1);
    if (handle & Bottom)
        start.b = std::clamp(start.b + y, start.t + 1, limits.b);
    return start;
}
} // namespace cc
