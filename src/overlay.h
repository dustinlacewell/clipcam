#pragma once
#include "desktop.h"
#include "settings.h"
#include "record.h"
#include <functional>
namespace cc {
struct Selection {
    Target target{};
    std::unique_ptr<Surface> image;
    bool save{};
};
using CopyScreenshot = std::function<void(const Surface&)>;
Selection select_capture(Desktop desktop, bool video, POINT origin, CapturePreferences&,
                         const CopyScreenshot& copy);
} // namespace cc
