#pragma once
#include "desktop.h"
#include "child_process.h"
namespace cc {
void copy_image(HWND, const Surface&);
void copy_video(HWND, const fs::path&);
void save_image(HWND, const Surface&);
void write_png(const fs::path&, const Surface&);
void save_video(HWND, const fs::path&);
} // namespace cc
