#pragma once
#include <windows.h>
#include <string>

namespace cc {
inline constexpr UINT toast_action_msg = WM_APP + 9;
enum class ToastAction : WPARAM { None, SaveCapture, ReviewVideo };

class CompressionProgress {
    HWND window{}, owner{};
    std::wstring title, body;
    ToastAction action{ToastAction::None};
    int percent{-1};
    int hovered{}, pressed{};
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    bool create(HWND owner);

  public:
    void show(HWND owner, const std::wstring& title, const std::wstring& body,
              ToastAction action = ToastAction::None, UINT timeout = 12000);
    void update(HWND owner, bool analyzing, int percent);
    void close();
};
} // namespace cc
