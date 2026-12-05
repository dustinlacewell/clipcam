#pragma once
#include "popup_menu.h"

namespace cc {
inline std::vector<MenuItem> countdown_menu(int selected, UINT first) {
    std::vector<MenuItem> menu;
    for (int seconds : {0, 3, 5, 10}) {
        auto label = seconds ? std::to_wstring(seconds) + L" seconds" : L"Off";
        menu.push_back({first + seconds, std::move(label), MenuIcon::None, true, seconds == selected});
    }
    return menu;
}
} // namespace cc
