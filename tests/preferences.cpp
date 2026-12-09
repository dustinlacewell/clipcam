#include "settings.h"
#include <iostream>
#include <stdexcept>
#include <string>
using namespace cc;

static void check(bool ok, const char* what) {
    if (!ok)
        throw std::runtime_error(what);
}
static void audio_devices_round_trip() {
    check(load_audio_device(DesktopAudio).empty() && load_audio_device(Microphone).empty(),
          "existing installs use the Windows default devices");
    const std::wstring desktop = L"{0.0.0.00000000}.{10101010-1111-2222-3333-444444444444}";
    const std::wstring mic = L"{0.0.1.00000000}.{20202020-1111-2222-3333-444444444444}";
    save_audio_device(DesktopAudio, desktop);
    save_audio_device(Microphone, mic);
    check(load_audio_device(DesktopAudio) == desktop && load_audio_device(Microphone) == mic,
          "audio device IDs are stored separately");
    save_audio_device(Microphone, L"");
    check(load_audio_device(DesktopAudio) == desktop && load_audio_device(Microphone).empty(),
          "resetting one device keeps the other selection");
}
static void round_trip() {
    CapturePreferences defaults;
    check(load_preferences() == defaults, "first-run defaults");
    set_setting(L"Delay", 5);
    defaults.delay = 5;
    check(load_preferences() == defaults, "existing countdown carried forward");
    auto chosen = defaults;
    chosen.delay = 10;
    chosen.screenshotMode = Mode::Window;
    chosen.videoMode = Mode::Screen;
    chosen.drawingTool = Tool::Arrow;
    chosen.toolbarBottom = true;
    chosen.ink.outline = {RGB(14, 40, 78), 37, false};
    chosen.ink.fill = {RGB(233, 180, 16), 0, true};
    chosen.ink.width = 17;
    for (size_t i = 0; i < chosen.customColors.size(); ++i)
        chosen.customColors[i] = RGB(i + 1, i + 50, i + 33);
    for (unsigned sources :
         {0u, unsigned(Microphone), unsigned(DesktopAudio), unsigned(Microphone | DesktopAudio)}) {
        chosen.audio = sources;
        save_preferences(chosen);
        check(load_preferences() == chosen, "saved selections, two paints, custom colors and audio");
    }
    auto invalid = chosen;
    invalid.audio = 16;
    invalid.ink.width = 100;
    invalid.ink.outline.opacity = -4;
    save_preferences(invalid);
    auto repaired = load_preferences();
    check(repaired.audio == DesktopAudio && repaired.ink.width == defaults.ink.width &&
              repaired.ink.outline.opacity == defaults.ink.outline.opacity &&
              repaired.ink.fill == chosen.ink.fill && repaired.drawingTool == chosen.drawingTool,
          "invalid fields fall back independently");
    set_setting(L"CapturePreferences.v1", 1);
    check(load_preferences() == defaults, "wrong registry type falls back to existing settings");
}
int main() {
    auto path = L"Software\\ClipCam-Preferences-Test-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                std::to_wstring(GetTickCount64());
    HKEY key{};
    DWORD created{};
    if (RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &key,
                        &created) != ERROR_SUCCESS ||
        created != REG_CREATED_NEW_KEY)
        return 1;
    int result = 1;
    if (RegOverridePredefKey(HKEY_CURRENT_USER, key) == ERROR_SUCCESS) {
        try {
            round_trip();
            audio_devices_round_trip();
            result = 0;
        } catch (const std::exception& e) {
            std::cerr << e.what() << "\n";
        }
        RegOverridePredefKey(HKEY_CURRENT_USER, nullptr);
    }
    RegCloseKey(key);
    RegDeleteTreeW(HKEY_CURRENT_USER, path.c_str());
    return result;
}
