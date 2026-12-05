#pragma once
#include "capture_target.h"
#include "audio_options.h"
#include "ink.h"
#include "ink_popover.h"
#include <string>
namespace cc {
enum Control {
    RegionButton = 101,
    WindowButton,
    ScreenButton,
    OutlineButton,
    FillButton,
    UndoButton,
    SaveButton,
    AcceptButton,
    CancelButton,
    CountdownButton,
    StopButton,
    MicButton,
    DesktopAudioButton,
    FirstToolButton = 200,
    LastToolButton = FirstToolButton + int(Tool::Arrow)
};
struct Tools {
    Mode mode{Mode::Region};
    Tool tool{Tool::Select};
    InkStyle ink;
    int delay{};
    unsigned audio{DesktopAudio};
};
inline const wchar_t* audio_button_name(int id, unsigned audio) {
    if (id == MicButton)
        return (audio & Microphone) ? L"Microphone on" : L"Microphone off";
    return (audio & DesktopAudio) ? L"Desktop audio on" : L"Desktop audio off";
}
class Toolbar {
    HWND parent{};
    HWND popup{};
    HFONT font{};
    HWND tips{}, hovered{};
    std::vector<HWND> buttons;
    bool video{}, bottom{}, copyError{};
    bool selectionVisible{};
    const Tools* current{};
    InkPopover popover;
    Box panel{}, status{}, errorBadge{}, monitor{};
    double scale{1};
    static LRESULT CALLBACK track(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    static LRESULT CALLBACK popup_proc(HWND, UINT, WPARAM, LPARAM);

  public:
    ~Toolbar();
    void create(HWND, bool, unsigned audio);
    void place(Box monitor, bool bottom);
    void show();
    bool owns(HWND h) const {
        return popup && (h == popup || IsChild(popup, h));
    }
    bool configure(int id, Tools&, CustomColors&);
    bool close_palette() {
        return popover.close();
    }
    bool palette_visible() const {
        return popover.visible();
    }
    bool palette_input(MSG& msg) {
        return popover.navigate(msg);
    }
    bool palette_owns(HWND h) const {
        return popover.owns(h);
    }
    void update(const Tools&, bool selected, bool ink);
    void draw(const DRAWITEMSTRUCT&) const;
    void paint_frame(HDC, Box selection) const;
    void show_selection(bool visible);
    void copy_failed();
};
} // namespace cc
