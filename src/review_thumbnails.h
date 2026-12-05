#pragma once
#include "child_process.h"
#include <windows.h>
#include <cstdint>
#include <memory>
#include <optional>

namespace cc {
inline constexpr UINT review_thumbnails_msg = WM_APP + 2;

struct ReviewThumbnail {
    int width{}, height{};
    std::vector<uint32_t> pixels;
};
using ReviewThumbnailPtr = std::shared_ptr<const ReviewThumbnail>;

class ReviewThumbnails {
    struct Worker;
    std::unique_ptr<Worker> worker;

  public:
    ReviewThumbnails(HWND window, fs::path source, double duration);
    ~ReviewThumbnails();
    void set_strip_size(int count);
    void request_preview(std::optional<double> time);
    std::vector<ReviewThumbnailPtr> strip() const;
    ReviewThumbnailPtr preview() const;
};
} // namespace cc
