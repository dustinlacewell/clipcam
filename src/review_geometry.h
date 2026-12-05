#pragma once
#include "geometry.h"
#include <cstdint>

namespace cc {
enum TimelineHit { NoTimelineHit, TrimStart, TrimEnd, Playhead, TimelineTrack };

struct ReviewTimelineLayout {
    Box bounds, track, trimStart, trimEnd, playheadHit;
    Point playhead;
    int playheadRadius, hoverRadius;

    ReviewTimelineLayout(Box lane, int start, int end, int current, int dpi) : bounds(lane) {
        auto px = [dpi](int value) { return (value * dpi + 48) / 96; };
        int center = (lane.t + lane.b) / 2;
        int handleHalfHeight = px(15), handleWidth = 2 * px(4);
        track = {lane.l, center - px(3), lane.r, center + px(3)};
        trimStart = {start - handleWidth, center - handleHalfHeight, start, center + handleHalfHeight};
        trimEnd = {end, center - handleHalfHeight, end + handleWidth, center + handleHalfHeight};
        playhead = {current, center};
        playheadRadius = px(6);
        hoverRadius = px(7);
        playheadHit = {current - hoverRadius, playhead.y - hoverRadius,
                       current + hoverRadius + 1, playhead.y + hoverRadius + 1};
        ++bounds.r;
    }

    TimelineHit hit(Point p) const {
        if (playheadHit.contains(p)) {
            int dx = p.x - playhead.x, dy = p.y - playhead.y;
            if (dx * dx + dy * dy <= hoverRadius * hoverRadius)
                return Playhead;
        }
        if (trimStart.contains(p))
            return TrimStart;
        if (trimEnd.contains(p))
            return TrimEnd;
        return bounds.contains(p) ? TimelineTrack : NoTimelineHit;
    }
};

inline int review_resize_grip(Box client, Point point, int reach) {
    if (!client.valid() || !client.contains(point) || reach <= 0)
        return 0;
    int grip = 0;
    if (point.x < client.l + reach)
        grip |= Left;
    else if (point.x >= client.r - reach)
        grip |= Right;
    if (point.y < client.t + reach)
        grip |= Top;
    else if (point.y >= client.b - reach)
        grip |= Bottom;
    return grip;
}
inline Box resize_review_window(Box initial, Point delta, int grip, int minimumWidth, int minimumHeight) {
    Box result = initial;
    if (grip & Left)
        result.l = std::min(initial.l + delta.x, initial.r - minimumWidth);
    if (grip & Right)
        result.r = std::max(initial.r + delta.x, initial.l + minimumWidth);
    if (grip & Top)
        result.t = std::min(initial.t + delta.y, initial.b - minimumHeight);
    if (grip & Bottom)
        result.b = std::max(initial.b + delta.y, initial.t + minimumHeight);
    return result;
}
inline Box centered_video(Box area, int aspectWidth, int aspectHeight) {
    if (!area.valid() || aspectWidth <= 0 || aspectHeight <= 0)
        return area;
    int width = area.width(), height = area.height();
    if (int64_t(width) * aspectHeight > int64_t(height) * aspectWidth)
        width = std::max(1, int(int64_t(height) * aspectWidth / aspectHeight));
    else
        height = std::max(1, int(int64_t(width) * aspectHeight / aspectWidth));
    int left = area.l + (area.width() - width) / 2;
    int top = area.t + (area.height() - height) / 2;
    return {left, top, left + width, top + height};
}
inline Box centered_review_window(Box screen, Box work, int width, int height) {
    width = std::min(width, work.width());
    height = std::min(height, work.height());
    int left = std::clamp(screen.l + (screen.width() - width) / 2, work.l, work.r - width);
    int top = std::clamp(screen.t + (screen.height() - height) / 2, work.t, work.b - height);
    return {left, top, left + width, top + height};
}
} // namespace cc
