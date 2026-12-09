#pragma once
#include <windows.h>
#include <string>
#include "ink.h"
#include "capture_target.h"
#include "audio_options.h"
namespace cc {
struct CapturePreferences {
    int delay{};
    unsigned audio{DesktopAudio};
    Mode screenshotMode{Mode::Region}, videoMode{Mode::Region};
    Tool drawingTool{Tool::Select};
    InkStyle ink;
    CustomColors customColors{};
    bool toolbarBottom{};
    bool operator==(const CapturePreferences&) const = default;
};
CapturePreferences load_preferences();
void save_preferences(const CapturePreferences&);
std::wstring load_audio_device(AudioInput);
void save_audio_device(AudioInput, const std::wstring& id);
DWORD setting(const wchar_t* name, DWORD fallback);
void set_setting(const wchar_t* name, DWORD value);
bool autostart();
void set_autostart(bool enabled);
} // namespace cc
