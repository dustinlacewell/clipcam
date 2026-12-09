#include "settings.h"
#include "child_process.h"
namespace cc {
static constexpr auto settings = L"Software\\ClipCam";
static constexpr auto runKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
namespace {
// Fixed-width fields give this version a stable disk layout, independent of UI structs.
struct StoredPaint {
    DWORD color, opacity, enabled;
};
struct StoredPreferences {
    DWORD delay, audio, screenshotMode, videoMode, drawingTool, toolbarBottom, width;
    StoredPaint outline, fill;
    CustomColors customColors;
};
constexpr auto preferencesKey = L"CapturePreferences.v1";
int valid_delay(DWORD value) {
    return value == 3 || value == 5 || value == 10 ? int(value) : 0;
}
InkPaint read_paint(StoredPaint p, InkPaint fallback) {
    if (p.color <= 0xffffff)
        fallback.color = p.color;
    if (p.opacity <= 100)
        fallback.opacity = int(p.opacity);
    if (p.enabled <= 1)
        fallback.enabled = p.enabled != 0;
    return fallback;
}
StoredPaint store_paint(const InkPaint& p) {
    return {p.color, DWORD(p.opacity), DWORD(p.enabled)};
}
const wchar_t* audio_device_key(AudioInput source) {
    return source == DesktopAudio ? L"DesktopAudioDevice" : L"MicrophoneDevice";
}
} // namespace
CapturePreferences load_preferences() {
    CapturePreferences p;
    StoredPreferences s{};
    DWORD bytes = sizeof(s);
    if (RegGetValueW(HKEY_CURRENT_USER, settings, preferencesKey, RRF_RT_REG_BINARY, nullptr, &s, &bytes) !=
            ERROR_SUCCESS ||
        bytes != sizeof(s)) {
        p.delay = valid_delay(setting(L"Delay", 0));
        return p;
    }
    p.delay = valid_delay(s.delay);
    if (s.audio <= (DesktopAudio | Microphone))
        p.audio = s.audio;
    if (s.screenshotMode <= DWORD(Mode::Screen))
        p.screenshotMode = Mode(s.screenshotMode);
    if (s.videoMode <= DWORD(Mode::Screen))
        p.videoMode = Mode(s.videoMode);
    if (s.drawingTool <= DWORD(Tool::Arrow))
        p.drawingTool = Tool(s.drawingTool);
    p.toolbarBottom = s.toolbarBottom == 1;
    if (s.width >= 1 && s.width <= 32)
        p.ink.width = int(s.width);
    p.ink.outline = read_paint(s.outline, p.ink.outline);
    p.ink.fill = read_paint(s.fill, p.ink.fill);
    for (size_t i = 0; i < s.customColors.size(); ++i)
        if (s.customColors[i] <= 0xffffff)
            p.customColors[i] = s.customColors[i];
    return p;
}
void save_preferences(const CapturePreferences& p) {
    StoredPreferences s{DWORD(p.delay),          p.audio,
                        DWORD(p.screenshotMode), DWORD(p.videoMode),
                        DWORD(p.drawingTool),    DWORD(p.toolbarBottom),
                        DWORD(p.ink.width),      store_paint(p.ink.outline),
                        store_paint(p.ink.fill), p.customColors};
    if (RegSetKeyValueW(HKEY_CURRENT_USER, settings, preferencesKey, REG_BINARY, &s, sizeof(s)) !=
        ERROR_SUCCESS)
        throw Error("Cannot save capture preferences.");
}
std::wstring load_audio_device(AudioInput source) {
    const auto* name = audio_device_key(source);
    DWORD bytes{};
    if (RegGetValueW(HKEY_CURRENT_USER, settings, name, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) !=
        ERROR_SUCCESS)
        return {};
    std::wstring id(bytes / sizeof(wchar_t) + 1, L'\0');
    bytes = DWORD(id.size() * sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, settings, name, RRF_RT_REG_SZ, nullptr, id.data(), &bytes) !=
        ERROR_SUCCESS)
        return {};
    id.resize(std::char_traits<wchar_t>::length(id.c_str()));
    return id;
}
void save_audio_device(AudioInput source, const std::wstring& id) {
    if (RegSetKeyValueW(HKEY_CURRENT_USER, settings, audio_device_key(source), REG_SZ, id.c_str(),
                        DWORD((id.size() + 1) * sizeof(wchar_t))) != ERROR_SUCCESS)
        throw Error("Cannot save the audio device.");
}
DWORD setting(const wchar_t* name, DWORD fallback) {
    DWORD n{}, bytes = sizeof(n);
    return RegGetValueW(HKEY_CURRENT_USER, settings, name, RRF_RT_REG_DWORD, nullptr, &n, &bytes) ==
                   ERROR_SUCCESS
               ? n
               : fallback;
}
void set_setting(const wchar_t* name, DWORD n) {
    if (RegSetKeyValueW(HKEY_CURRENT_USER, settings, name, REG_DWORD, &n, sizeof(n)) != ERROR_SUCCESS)
        throw Error("Cannot save the setting.");
}
bool autostart() {
    return RegGetValueW(HKEY_CURRENT_USER, runKey, L"ClipCam", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) ==
           ERROR_SUCCESS;
}
void set_autostart(bool enabled) {
    if (!enabled) {
        auto status = RegDeleteKeyValueW(HKEY_CURRENT_USER, runKey, L"ClipCam");
        if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND)
            throw Error("Cannot disable start at sign-in.");
        return;
    }
    wchar_t exe[32768]{};
    GetModuleFileNameW(nullptr, exe, 32768);
    auto cmd = quote_arg(exe);
    if (RegSetKeyValueW(HKEY_CURRENT_USER, runKey, L"ClipCam", REG_SZ, cmd.c_str(),
                        DWORD((cmd.size() + 1) * sizeof(wchar_t))) != ERROR_SUCCESS)
        throw Error("Cannot enable start at sign-in.");
}
} // namespace cc
