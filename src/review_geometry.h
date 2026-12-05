#pragma once
#include "geometry.h"
#include <cmath>
#include <cstdint>

namespace cc {
enum TimelineHit { NoTimelineHit, TrimStart, TrimEnd, Playhead, TimelineTrack };

struct ReviewTimelineLayout {
    Box track, ruler, trimStart, trimEnd, playheadHit;
    int start, end, playhead, dpi;
    double duration;

    ReviewTimelineLayout(Box lane, double length, double in, double out, double current, int scale)
        : track(lane), dpi(scale), duration(length) {
        start = x_at(in);
        end = x_at(out);
        playhead = x_at(current);
        ruler = {lane.l, lane.t - px(26), lane.r, lane.t};
        trimStart = {start - px(13), lane.t, start, lane.b};
        trimEnd = {end, lane.t, end + px(13), lane.b};
        playheadHit = {playhead - px(5), lane.t - px(8), playhead + px(6), lane.b};
    }
    int px(int value) const {
        return (value * dpi + 48) / 96;
    }
    int x_at(double seconds) const {
        return track.l + int(std::lround(track.width() * std::clamp(seconds / duration, 0.0, 1.0)));
    }
    double time_at(int x) const {
        return std::clamp((x - double(track.l)) / std::max(1, track.width()), 0.0, 1.0) * duration;
    }
    int tile_count() const {
        return std::clamp((track.width() + px(47)) / px(96), 1, 32);
    }
    TimelineHit hit(Point p) const {
        // The trim gates stay draggable when the playhead sits on a trim boundary.
        if (trimStart.contains(p))
            return TrimStart;
        if (trimEnd.contains(p))
            return TrimEnd;
        if (playheadHit.contains(p) && p.x >= track.l && p.x <= track.r)
            return Playhead;
        return track.contains(p) || ruler.contains(p) ? TimelineTrack : NoTimelineHit;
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
