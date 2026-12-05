#pragma once
#include <windows.h>
namespace cc {
enum class TrayState { Idle, Recording, Encoding };
class TrayIcons {
    HICON icons[3]{};

  public:
    TrayIcons();
    ~TrayIcons();
    HICON get(TrayState state) const {
        return icons[int(state)];
    }
};
} // namespace cc
