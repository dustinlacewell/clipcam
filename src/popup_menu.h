#pragma once
#include <windows.h>
#include <string>
#include <vector>

namespace cc {
enum class MenuIcon {
    None,
    Screenshot,
    Video,
    Stop,
    Timer,
    Size,
    Copy,
    Save,
    Trim,
    Folder,
    Login,
    Exit,
    Check
};
struct MenuItem {
    UINT command{};
    std::wstring label;
    MenuIcon icon{};
    bool enabled{true}, checked{};
    std::vector<MenuItem> children;
};
UINT show_menu(HWND owner, const std::vector<MenuItem>& items, POINT anchor, UINT alignment);
} // namespace cc
