#pragma once
#include "review_geometry.h"
#include "review_thumbnails.h"

namespace cc {
inline constexpr int review_timeline_height = 159;

std::wstring time_text(double seconds, bool precise = false);
void draw_review_timeline(HDC dc, const ReviewTimelineLayout& layout, TimelineHit active,
                          std::optional<int> hoverX, const std::vector<ReviewThumbnailPtr>& tiles);

class ReviewPreview {
    HWND window{};
    HDC buffer{};
    HBITMAP bitmap{};
    SIZE capacity{};
    ReviewThumbnailPtr frame;
    std::wstring timestamp;
    int dpi{96};

    static LRESULT CALLBACK procedure(HWND, UINT, WPARAM, LPARAM);
    void paint(HDC, RECT);

  public:
    ReviewPreview() = default;
    ReviewPreview(const ReviewPreview&) = delete;
    ReviewPreview& operator=(const ReviewPreview&) = delete;
    ~ReviewPreview();
    void show(HWND owner, const ReviewTimelineLayout& layout, int x, double time, ReviewThumbnailPtr image);
    void hide();
};
} // namespace cc
