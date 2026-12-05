#pragma once
#include "record.h"
namespace cc {
// False permits another backend only when no usable frame has been written.
bool capture_gpu(Target, const fs::path&, const std::atomic_bool& stop, const std::atomic_bool& cancel);
} // namespace cc
