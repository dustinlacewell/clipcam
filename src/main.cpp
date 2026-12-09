#include "overlay.h"
#include "output.h"
#include "trim.h"
#include "archive.h"
#include "tray_icon.h"
#include "settings.h"
#include "countdown.h"
#include "recording_hud.h"
#include "audio.h"
#include "compression_progress.h"
#include <shellapi.h>
#include <objidl.h>
#include <gdiplus.h>
#include <dwmapi.h>
#include <algorithm>
#include <thread>
#include <fstream>
#include <cmath>

namespace cc {
constexpr UINT tray_msg = WM_APP + 1, finalizing_msg = WM_APP + 2, finished_msg = WM_APP + 3;
constexpr UINT compression_progress_msg = WM_APP + 6;
enum Action {
    Shot = 1,
    Movie,
    Save,
    Copy,
    OpenFolder,
    Login,
    Exit,
    DelayBase = 20,
    LimitBase = 50,
    AudioDeviceBase = 100
};
using State = TrayState;
static std::wstring wide(const char* s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    std::wstring out(n, L'\0');
    if (n) {
        MultiByteToWideChar(CP_UTF8, 0, s, -1, out.data(), n);
        out.pop_back();
    }
    return out;
}
struct Result {
    fs::path source, output, work;
    double seconds{};
    Range range;
    std::wstring error;
    unsigned missing_audio{};
    bool silentFallback{};
};
class App {
  public:
    HWND window{};
    std::thread worker;
    std::atomic_bool stop{}, cancel{};
    LRESULT event(UINT, WPARAM, LPARAM);
    void init();
    void shutdown();
    void warn(const std::wstring& msg);
    bool translate(MSG& msg) const {
        return review.translate(msg);
    }

  private:
    HWND counter{};
    int left{}, limitMB{20};
    bool delayedVideo{}, selecting{}, modal{};
    Target pending{};
    POINT screenshotOrigin{};
    HMONITOR jobMonitor{};
    State state{State::Idle};
    std::unique_ptr<Result> deferred;
    TrayIcons icons;
    RecordingHud recordingHud;
    ReviewWindow review;
    std::unique_ptr<ReviewExport> queuedReview;
    bool saveAfterExport{};
    CompressionProgress compressionProgress;
    AudioControls audioControls;
    CapturePreferences preferences, savedPreferences;
    void remember();
    std::thread cleaner;
    ULONGLONG lastCleanup{};
    NOTIFYICONDATAW tray{sizeof(tray)};
    UINT taskbar = RegisterWindowMessageW(L"TaskbarCreated");
    fs::path lastVideo, source, work;
    fs::path toastSource;
    double toastDuration{};
    fs::path lastExportSource;
    Range lastExportRange;
    double duration{};
    std::unique_ptr<Surface> lastImage;
    void icon();
    void note(const wchar_t*, const wchar_t*, ToastAction action = ToastAction::None,
              HMONITOR monitor = nullptr);
    void menu();
    void action(int);
    void start(bool);
    void select(bool, POINT origin);
    void countdown(bool, Target);
    void tick();
    void clear_timer(bool keepOutline = false);
    void stop_recording();
    void close_recording_hud();
    void launch(Target, Range, bool);
    void finish(std::unique_ptr<Result>);
    void export_review(std::unique_ptr<ReviewExport>);
    void output(bool save, HMONITOR monitor = nullptr);
};
void App::icon() {
    tray.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    tray.uCallbackMessage = tray_msg;
    tray.hIcon = icons.get(state);
    wcscpy_s(tray.szTip, state == State::Idle ? L"ClipCam  |  Screenshot: Ctrl+Alt+S  |  Record: Ctrl+Alt+R"
                         : state == State::Recording ? L"ClipCam  |  Recording  |  Ctrl+Alt+R to stop"
                                                     : L"ClipCam  |  Compressing video");
}
void App::note(const wchar_t* title, const wchar_t* body, ToastAction action, HMONITOR monitor) {
    compressionProgress.show(window, title, body, action, 12000, monitor);
}
void App::warn(const std::wstring& m) {
    note(L"ClipCam", m.c_str());
}
void App::init() {
    tray.hWnd = window;
    tray.uID = 1;
    icon();
    if (!Shell_NotifyIconW(NIM_ADD, &tray))
        throw Error("Cannot add the ClipCam tray icon.");
    bool shot = RegisterHotKey(window, Shot, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'S') != 0;
    bool rec = RegisterHotKey(window, Movie, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'R') != 0;
    savedPreferences = preferences = load_preferences();
    limitMB = int(setting(L"LimitMB", 20));
    if (limitMB != 8 && limitMB != 10 && limitMB != 20)
        limitMB = 20;
    auto saved = read_recording();
    source = saved.source;
    lastVideo = saved.output;
    duration = saved.seconds;
    if (!setting(L"Initialized", 0)) {
        set_autostart(true);
        set_setting(L"Initialized", 1);
    }
    if (!shot || !rec)
        warn(!shot && !rec ? L"Both shortcuts are in use. Use the tray menu."
             : !shot       ? L"The screenshot shortcut is in use. Use the tray menu."
                           : L"The recording shortcut is in use. Use the tray menu.");
}
void App::remember() {
    if (preferences == savedPreferences)
        return;
    try {
        save_preferences(preferences);
        savedPreferences = preferences;
    } catch (const std::exception& e) {
        warn(wide(e.what()));
    }
}
void App::shutdown() {
    remember();
    clear_timer();
    close_recording_hud();
    compressionProgress.close();
    review.close();
    cancel = true;
    stop = true;
    audioControls.set(0);
    if (worker.joinable())
        worker.join();
    if (cleaner.joinable())
        cleaner.join();
    MSG msg{};
    while (PeekMessageW(&msg, window, finished_msg, finished_msg, PM_REMOVE))
        delete reinterpret_cast<Result*>(msg.lParam);
    while (PeekMessageW(&msg, window, review_export_msg, review_export_msg, PM_REMOVE))
        delete reinterpret_cast<ReviewExport*>(msg.lParam);
    UnregisterHotKey(window, Shot);
    UnregisterHotKey(window, Movie);
    Shell_NotifyIconW(NIM_DELETE, &tray);
}
struct AudioDeviceChoice {
    AudioInput source;
    std::wstring id;
};
static MenuItem audio_device_menu(AudioInput source, const wchar_t* label,
                                  std::vector<AudioDeviceChoice>& choices) {
    auto selected = load_audio_device(source);
    auto devices = audio_devices(source);
    std::vector<MenuItem> items;
    auto add = [&](std::wstring name, const std::wstring& id) {
        auto command = AudioDeviceBase + UINT(choices.size());
        choices.push_back({source, id});
        items.push_back({command, std::move(name), MenuIcon::None, true, id == selected});
    };
    auto defaultDevice =
        std::find_if(devices.begin(), devices.end(), [](const AudioDevice& d) { return d.isDefault; });
    std::wstring defaultLabel = L"Windows default";
    if (defaultDevice != devices.end())
        defaultLabel += L" (" + defaultDevice->name + L")";
    add(std::move(defaultLabel), L"");
    bool selectedAvailable =
        selected.empty() || std::any_of(devices.begin(), devices.end(), [&](const AudioDevice& d) {
            return d.id == selected;
        });
    if (!selectedAvailable)
        items.push_back({0, L"Selected device unavailable", MenuIcon::None, false, true});
    if (devices.empty())
        items.push_back({0, L"No active devices", MenuIcon::None, false});
    else
        items.push_back({});
    size_t duplicateNumber = 1;
    for (size_t i = 0; i < devices.size(); ++i) {
        const auto& device = devices[i];
        bool sameAsPrevious = i > 0 && devices[i - 1].name == device.name;
        bool sameAsNext = i + 1 < devices.size() && devices[i + 1].name == device.name;
        duplicateNumber = sameAsPrevious ? duplicateNumber + 1 : 1;
        auto name = device.name;
        if (sameAsPrevious || sameAsNext)
            name += L" (" + std::to_wstring(duplicateNumber) + L")";
        add(std::move(name), device.id);
    }
    return {0, label, MenuIcon::None, true, false, std::move(items)};
}
void App::menu() {
    std::vector<MenuItem> sizes;
    for (int n : {8, 10, 20})
        sizes.push_back(
            {UINT(LimitBase + n), std::to_wstring(n) + L" MB", MenuIcon::None, true, limitMB == n});
    bool available = lastImage || !lastVideo.empty();
    bool recording = state == State::Recording;
    std::vector<AudioDeviceChoice> audioChoices;
    std::vector<MenuItem> items{
        {Shot, L"Screenshot\tCtrl+Alt+S", MenuIcon::Screenshot, !selecting && !recording},
        {Movie, recording ? L"Stop recording\tCtrl+Alt+R" : L"Record video\tCtrl+Alt+R",
         recording ? MenuIcon::Stop : MenuIcon::Video, !selecting && state != State::Encoding},
        {0, L"Countdown", MenuIcon::Timer, true, false, countdown_menu(preferences.delay, DelayBase)},
        {},
        {0, L"Video size limit", MenuIcon::Size, true, false, std::move(sizes)},
        audio_device_menu(DesktopAudio, L"Desktop audio device", audioChoices),
        audio_device_menu(Microphone, L"Microphone device", audioChoices),
        {},
        {Copy, L"Copy last capture", MenuIcon::Copy, available},
        {Save, L"Save last capture…", MenuIcon::Save, available && !counter},
        {OpenFolder, L"Open capture folder", MenuIcon::Folder},
        {},
        {Login, L"Start at sign-in", MenuIcon::Login, true, autostart()},
        {Exit, L"Quit ClipCam", MenuIcon::Exit, state == State::Idle && !selecting && !modal}};
    POINT p{};
    GetCursorPos(&p);
    SetForegroundWindow(window);
    UINT choice = show_menu(window, items, p, TPM_RIGHTBUTTON);
    PostMessageW(window, WM_NULL, 0, 0);
    if (choice >= AudioDeviceBase) {
        const auto& device = audioChoices.at(choice - AudioDeviceBase);
        save_audio_device(device.source, device.id);
    } else if (choice) {
        action(int(choice));
    }
}
void App::action(int id) {
    if (id >= LimitBase) {
        limitMB = id - LimitBase;
        set_setting(L"LimitMB", limitMB);
        return;
    }
    if (id >= DelayBase) {
        preferences.delay = id - DelayBase;
        remember();
        return;
    }
    switch (id) {
    case Shot:
        start(false);
        break;
    case Movie:
        start(true);
        break;
    case Save:
        output(true);
        break;
    case Copy:
        output(false);
        break;
    case OpenFolder: {
        auto p = work.empty() ? cache_dir() : work;
        fs::create_directories(p);
        ShellExecuteW(window, L"open", p.c_str(), nullptr, nullptr, SW_SHOW);
        break;
    }
    case Login:
        set_autostart(!autostart());
        break;
    case Exit:
        if (state == State::Idle && !selecting && !modal)
            PostQuitMessage(0);
        break;
    }
}
void App::output(bool save, HMONITOR monitor) {
    if (modal || selecting || (save && counter))
        return;
    // A save dialog pumps messages. Keep the selected data alive until it closes.
    modal = save;
    try {
        if (lastImage) {
            if (save)
                save_image(window, *lastImage);
            else {
                copy_image(window, *lastImage);
                note(L"Screenshot copied", L"Ready to paste.", ToastAction::SaveCapture, monitor);
            }
        } else if (!lastVideo.empty()) {
            auto path = lastVideo;
            if (save)
                save_video(window, path);
            else
                copy_video(window, path);
        }
    } catch (...) {
        modal = false;
        throw;
    }
    modal = false;
}
void App::start(bool video) {
    if (counter) {
        clear_timer();
        return;
    }
    if (selecting || modal)
        return;
    if (state == State::Recording) {
        if (video)
            stop_recording();
        return;
    }
    if (video && state != State::Idle)
        return;
    POINT origin{};
    GetCursorPos(&origin);
    if (!video && preferences.delay) {
        screenshotOrigin = origin;
        countdown(false, {});
        return;
    }
    select(video, origin);
}
void App::select(bool video, POINT origin) {
    selecting = true;
    Selection s;
    try {
        s = select_capture(video ? Desktop::layout() : Desktop::freeze(), video, origin, preferences,
                           [this](const Surface& image) { copy_image(window, image); });
    } catch (...) {
        selecting = false;
        remember();
        throw;
    }
    selecting = false;
    remember();
    if (!s.target.desktop.valid())
        return;
    if (video) {
        audioControls.set(preferences.audio);
        DwmFlush();
        if (preferences.delay)
            countdown(true, s.target);
        else
            launch(s.target, {}, false);
        return;
    }
    auto area = rect(s.target.desktop);
    auto monitor = MonitorFromRect(&area, MONITOR_DEFAULTTONEAREST);
    lastImage = std::move(s.image);
    lastVideo.clear();
    if (s.save) {
        try {
            output(false, monitor);
        } catch (const std::exception& e) {
            warn(wide(e.what()));
        }
        output(true);
    } else {
        note(L"Screenshot copied", L"Ready to paste.", ToastAction::SaveCapture, monitor);
    }
}
void App::countdown(bool video, Target t) {
    delayedVideo = video;
    pending = t;
    left = preferences.delay;
    if (video) {
        counter = recording_countdown(window, t);
        try {
            recordingHud.preview(window, t);
            if (t.window && !SetTimer(window, 3, 100, nullptr))
                throw Error("Cannot track the countdown window.");
        } catch (...) {
            clear_timer();
            throw;
        }
    } else {
        MONITORINFO m{sizeof(m)};
        GetMonitorInfoW(MonitorFromPoint(screenshotOrigin, MONITOR_DEFAULTTONEAREST), &m);
        counter =
            CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"STATIC", L"",
                            WS_POPUP | WS_BORDER | SS_CENTER | SS_CENTERIMAGE, m.rcWork.right - 218,
                            m.rcWork.top + 14, 200, 38, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    }
    if (!counter)
        throw Error("Cannot show the countdown.");
    SetWindowDisplayAffinity(counter, WDA_EXCLUDEFROMCAPTURE);
    tick();
    if (!SetTimer(window, 1, 1000, nullptr)) {
        clear_timer();
        throw Error("Cannot start the countdown.");
    }
}
void App::clear_timer(bool keepOutline) {
    KillTimer(window, 1);
    if (counter) {
        DestroyWindow(counter);
        counter = nullptr;
        if (delayedVideo && !keepOutline)
            close_recording_hud();
    }
}
void App::tick() {
    if (!counter)
        return;
    if (left > 0) {
        auto title = (delayedVideo ? L"" : L"Screenshot in ") + std::to_wstring(left--);
        SetWindowTextW(counter, title.c_str());
        ShowWindow(counter, SW_SHOWNOACTIVATE);
        return;
    }
    clear_timer(delayedVideo);
    DwmFlush();
    if (delayedVideo) {
        try {
            launch(pending, {}, false);
        } catch (...) {
            close_recording_hud();
            throw;
        }
    } else
        select(false, screenshotOrigin);
}
void App::close_recording_hud() {
    KillTimer(window, 3);
    if (auto monitor = recordingHud.monitor())
        jobMonitor = monitor;
    recordingHud.close();
}
void App::stop_recording() {
    if (state != State::Recording)
        return;
    stop = true;
    audioControls.set(0);
    close_recording_hud();
    state = State::Encoding;
    compressionProgress.show(window, L"Finishing recording", L"Preparing video…", ToastAction::None, 0,
                             jobMonitor);
}
void App::launch(Target target, Range range, bool trim) {
    if (state != State::Idle || worker.joinable())
        return;
    work = new_job();
    auto dir = work, from = source;
    stop = false;
    cancel = false;
    auto area = rect(target.desktop);
    jobMonitor = trim ? review.monitor() : MonitorFromRect(&area, MONITOR_DEFAULTTONEAREST);
    state = trim ? State::Encoding : State::Recording;
    uint64_t limit = uint64_t(limitMB) * 1000000;
    try {
        if (!trim) {
            audioControls.desktop.deviceId = load_audio_device(DesktopAudio);
            audioControls.mic.deviceId = load_audio_device(Microphone);
            recordingHud.show(window, target, preferences.audio);
            if (target.window && !SetTimer(window, 3, 100, nullptr))
                throw Error("Cannot track the recording window.");
        }
        worker = std::thread([this, dir, from, target, range, trim, limit] {
            auto r = std::make_unique<Result>();
            r->work = dir;
            try {
                if (trim)
                    r->source = from;
                else {
                    auto raw = record(target, dir, audioControls, stop, cancel,
                                      [this] { PostMessageW(window, finalizing_msg, 0, 0); });
                    r->source = raw.source;
                    r->missing_audio = raw.missing_audio;
                }
                r->seconds = probe(r->source).seconds;
                r->range = trim ? range : Range{0, r->seconds};
                r->output = fit(r->source, dir, range, cancel, limit, &r->silentFallback,
                                [this](const wchar_t* stage, int percent) {
                                    PostMessageW(window, compression_progress_msg, stage[0] == L'A', percent);
                                });
            } catch (const std::exception& e) {
                r->error = wide(e.what());
            }
            if (PostMessageW(window, finished_msg, 0, reinterpret_cast<LPARAM>(r.get())))
                r.release();
        });
    } catch (...) {
        close_recording_hud();
        state = State::Idle;
        throw;
    }
    icon();
    Shell_NotifyIconW(NIM_MODIFY, &tray);
}
void App::finish(std::unique_ptr<Result> r) {
    if (worker.joinable())
        worker.join();
    state = State::Idle;
    icon();
    Shell_NotifyIconW(NIM_MODIFY, &tray);
    if (!r->source.empty()) {
        source = r->source;
        duration = r->seconds;
    }
    if (!r->error.empty()) {
        saveAfterExport = false;
        review.status(L"Export failed");
        note(L"ClipCam", (r->error + L" Use Open capture folder for the files.").c_str(), ToastAction::None,
             jobMonitor);
        if (queuedReview)
            export_review(std::move(queuedReview));
        return;
    }
    lastImage.reset();
    lastVideo = r->output;
    lastExportSource = r->source;
    lastExportRange = r->range;
    copy_video(window, lastVideo);
    remember_recording({source, lastVideo, duration});
    mark_exported(r->work);
    if (!lastCleanup || GetTickCount64() - lastCleanup > 86400000) {
        if (cleaner.joinable())
            cleaner.join();
        cleaner = std::thread(expire_exports, source, lastVideo);
        lastCleanup = GetTickCount64();
    }
    toastSource = r->source;
    toastDuration = r->seconds;
    wchar_t title[80]{};
    swprintf_s(title, L"Video copied  ·  %.2f MB", fs::file_size(lastVideo) / 1000000.0);
    const wchar_t* detail = r->silentFallback                ? L"Silent export. The source retains its audio."
                            : r->missing_audio == Microphone ? L"Microphone audio was unavailable."
                            : r->missing_audio == DesktopAudio ? L"Desktop audio was unavailable."
                            : r->missing_audio ? L"Microphone and desktop audio were unavailable."
                                               : L"Ready to paste.";
    compressionProgress.show(window, title, detail, ToastAction::ReviewVideo, 0, jobMonitor);
    review.status(L"Copied to clipboard");
    bool save = saveAfterExport;
    saveAfterExport = false;
    if (save)
        output(true);
    if (queuedReview)
        export_review(std::move(queuedReview));
}
void App::export_review(std::unique_ptr<ReviewExport> request) {
    if (state == State::Recording) {
        review.status(L"Stop recording before exporting");
        return;
    }
    if (state == State::Encoding || worker.joinable()) {
        queuedReview = std::move(request);
        review.status(L"Export queued");
        return;
    }
    if (lastExportSource == request->source && !lastVideo.empty() &&
        std::abs(lastExportRange.start - request->range.start) < 0.001 &&
        std::abs(lastExportRange.end - request->range.end) < 0.001 && fs::exists(lastVideo)) {
        lastImage.reset();
        copy_video(window, lastVideo);
        review.status(L"Copied to clipboard");
        if (request->save)
            output(true);
        return;
    }
    source = request->source;
    duration = request->duration;
    saveAfterExport = request->save;
    review.status(L"Compressing selection…");
    try {
        launch({}, request->range, true);
    } catch (...) {
        saveAfterExport = false;
        review.status(L"Export failed");
        throw;
    }
}
LRESULT App::event(UINT msg, WPARAM w, LPARAM l) {
    if (msg == taskbar) {
        icon();
        Shell_NotifyIconW(NIM_ADD, &tray);
        return 0;
    }
    switch (msg) {
    case tray_msg:
        if (l == WM_RBUTTONUP || l == WM_LBUTTONUP)
            menu();
        return 0;
    case WM_HOTKEY:
        action(int(w));
        return 0;
    case WM_TIMER:
        if (w == 3)
            recordingHud.refresh();
        if (w == 1)
            tick();
        if (w == 2 && !modal && !selecting) {
            KillTimer(window, 2);
            if (deferred)
                finish(std::move(deferred));
        }
        return 0;
    case WM_DISPLAYCHANGE:
        recordingHud.refresh();
        return 0;
    case stop_recording_msg:
        stop_recording();
        return 0;
    case toggle_audio_msg:
        if (state == State::Recording && (w == Microphone || w == DesktopAudio)) {
            preferences.audio ^= unsigned(w);
            audioControls.set(preferences.audio);
            recordingHud.set_audio(preferences.audio);
            remember();
        }
        return 0;
    case finalizing_msg:
        close_recording_hud();
        state = State::Encoding;
        icon();
        Shell_NotifyIconW(NIM_MODIFY, &tray);
        return 0;
    case compression_progress_msg:
        if (state == State::Encoding) {
            compressionProgress.update(window, w != 0, int(l), jobMonitor);
            auto status = std::wstring(queuedReview ? L"Export queued  ·  "
                                       : w          ? L"Analyzing  "
                                                    : L"Compressing  ") +
                          std::to_wstring(l) + L"%";
            review.status(status.c_str());
            icon();
            auto tip =
                std::wstring(w ? L"ClipCam  |  Analyzing video  " : L"ClipCam  |  Compressing video  ") +
                std::to_wstring(l) + L"%";
            wcsncpy_s(tray.szTip, tip.c_str(), _TRUNCATE);
            Shell_NotifyIconW(NIM_MODIFY, &tray);
        }
        return 0;
    case toast_action_msg:
        if (ToastAction(w) == ToastAction::ReviewVideo && !toastSource.empty())
            review.open(window, toastSource, toastDuration, reinterpret_cast<HMONITOR>(l));
        else if (ToastAction(w) == ToastAction::SaveCapture)
            output(true);
        return 0;
    case review_export_msg:
        export_review(std::unique_ptr<ReviewExport>(reinterpret_cast<ReviewExport*>(l)));
        return 0;
    case finished_msg:
        close_recording_hud();
        if (modal || selecting) {
            // Post after this modal action closes without spinning its message loop.
            deferred.reset(reinterpret_cast<Result*>(l));
            SetTimer(window, 2, 120, nullptr);
            return 0;
        }
        finish(std::unique_ptr<Result>(reinterpret_cast<Result*>(l)));
        return 0;
    case WM_QUERYENDSESSION:
        return TRUE;
    case WM_ENDSESSION:
        if (w)
            PostQuitMessage(0);
        return 0;
    case WM_CLOSE:
        if (state == State::Idle && !modal && !selecting)
            PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, msg, w, l);
}
static LRESULT CALLBACK main_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto app = reinterpret_cast<App*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (m == WM_NCCREATE) {
        app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        app->window = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    if (!app)
        return DefWindowProcW(h, m, w, l);
    try {
        return app->event(m, w, l);
    } catch (const std::exception& e) {
        app->warn(wide(e.what()));
        return 0;
    }
}
} // namespace cc
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    using namespace cc;
    Handle single(CreateMutexW(nullptr, FALSE, L"Local\\ClipCam.Resident.1"));
    if (GetLastError() == ERROR_ALREADY_EXISTS)
        return 0;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    OleInitialize(nullptr);
    Gdiplus::GdiplusStartupInput gs;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token, &gs, nullptr) != Gdiplus::Ok)
        return 1;
    int status = 0;
    {
        App app;
        WNDCLASSW wc{};
        wc.lpfnWndProc = main_proc;
        wc.hInstance = inst;
        wc.lpszClassName = L"ClipCam.Tray";
        RegisterClassW(&wc);
        CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"ClipCam", WS_POPUP, 0, 0, 0, 0, nullptr,
                        nullptr, inst, &app);
        try {
            if (!app.window)
                throw Error("Cannot start ClipCam.");
            app.init();
            MSG msg{};
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                if (app.translate(msg))
                    continue;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        } catch (const std::exception& e) {
            MessageBoxW(nullptr, wide(e.what()).c_str(), L"ClipCam", MB_ICONERROR);
            status = 1;
        }
        app.shutdown();
        DestroyWindow(app.window);
    }
    Gdiplus::GdiplusShutdown(token);
    OleUninitialize();
    return status;
}
