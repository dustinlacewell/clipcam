#include "fit.h"
#include "media_fixture.h"
#include "review_thumbnails.h"
#include "review_video.h"
#include <mfapi.h>
#include <mfmediaengine.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <wrl/implements.h>
#include <atomic>
#include <cmath>
#include <iostream>

using namespace cc;
using namespace Microsoft::WRL;

class PlaybackEvents : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IMFMediaEngineNotify> {
  public:
    std::atomic_bool ready{}, failed{}, seeked{};
    std::atomic<HRESULT> error{};
    HRESULT STDMETHODCALLTYPE EventNotify(DWORD event, DWORD_PTR, DWORD detail) override {
        if (event == MF_MEDIA_ENGINE_EVENT_CANPLAY)
            ready = true;
        else if (event == MF_MEDIA_ENGINE_EVENT_ERROR) {
            error = static_cast<HRESULT>(detail);
            failed = true;
        } else if (event == MF_MEDIA_ENGINE_EVENT_SEEKED)
            seeked = true;
        return S_OK;
    }
};

static void require(bool condition, const char* message) {
    if (!condition)
        throw Error(message);
}
template <class Predicate> static bool wait_for(Predicate condition, const std::atomic_bool& failed) {
    auto until = GetTickCount64() + 15000;
    while (!failed && GetTickCount64() < until) {
        if (condition())
            return true;
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 25, QS_ALLINPUT);
    }
    return false;
}
int main() {
    fs::path dir;
    HWND window{};
    bool mf = false, com = false;
    try {
        dir = new_job();
        auto input = dir / L"preview.mp4";
        fixture::video(input, {320, 180, 30, 2, 0, false, false, true});
        require(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)), "COM startup failed");
        com = true;
        require(SUCCEEDED(MFStartup(MF_VERSION)), "Media Foundation startup failed");
        mf = true;
        window = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 320, 180, nullptr, nullptr,
                               GetModuleHandleW(nullptr), nullptr);
        require(window != nullptr, "Hidden playback window failed");
        {
            ComPtr<IMFMediaEngineClassFactory> factory;
            require(SUCCEEDED(CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER,
                                               IID_PPV_ARGS(&factory))),
                    "Media engine factory failed");
            ComPtr<IMFAttributes> attributes;
            require(SUCCEEDED(MFCreateAttributes(&attributes, 3)), "Media attributes failed");
            auto events = Make<PlaybackEvents>();
            require(events != nullptr, "Media callback failed");
            require(SUCCEEDED(attributes->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, events.Get())),
                    "Media callback configuration failed");
            ReviewVideo frames;
            require(SUCCEEDED(frames.configure(*attributes.Get())), "Frame server configuration failed");
            ComPtr<IMFMediaEngine> engine;
            require(SUCCEEDED(factory->CreateInstance(0, attributes.Get(), &engine)), "Media engine failed");
            wchar_t url[32768]{};
            DWORD length = DWORD(std::size(url));
            require(SUCCEEDED(UrlCreateFromPathW(input.c_str(), url, &length, 0)), "Media URL failed");
            BSTR path = SysAllocString(url);
            require(path != nullptr, "Media path allocation failed");
            require(SUCCEEDED(engine->SetAutoPlay(TRUE)), "Media autoplay setup failed");
            auto loaded = engine->SetSource(path);
            SysFreeString(path);
            require(SUCCEEDED(loaded), "Media source failed");
            require(wait_for([&] { return events->ready.load(); }, events->failed), "Media did not become playable");
            DWORD aspectWidth{}, aspectHeight{};
            require(SUCCEEDED(engine->GetVideoAspectRatio(&aspectWidth, &aspectHeight)) &&
                        aspectWidth * 9 == aspectHeight * 16,
                    "Playback exposes the video aspect ratio for window sizing");
            require(wait_for([&] {
                        LONGLONG timestamp{};
                        return engine->OnVideoStreamTick(&timestamp) == S_OK;
                    }, events->failed), "Playback did not decode its first frame");
            auto presented = frames.present(window, *engine.Get());
            if (FAILED(presented))
                std::cerr << "First frame present result 0x" << std::hex << presented << '\n';
            require(SUCCEEDED(presented) && frames.has_frame(), "First playback frame could not be rendered");
            require(SUCCEEDED(engine->Pause()), "Playback did not pause");
            for (double target : {0.8, 1.55, 0.4}) {
                events->seeked = false;
                require(SUCCEEDED(engine->SetCurrentTime(target)), "Paused seek failed");
                bool decoded = false;
                bool completed = wait_for([&] {
                    LONGLONG timestamp{};
                    if (engine->OnVideoStreamTick(&timestamp) == S_OK &&
                        std::abs(timestamp / 10000000.0 - target) < .05) {
                        require(SUCCEEDED(frames.present(window, *engine.Get())) && frames.has_frame(),
                                "Paused seek frame could not be rendered");
                        decoded = true;
                    }
                    return decoded && events->seeked.load();
                }, events->failed);
                if (!completed)
                    std::cerr << "Seek to " << target << " landed at " << engine->GetCurrentTime()
                              << " with IsSeeking=" << engine->IsSeeking() << " and error 0x" << std::hex
                              << events->error.load() << '\n';
                require(completed, "Paused seek did not render a frame near the requested time");
                require(engine->IsPaused() && std::abs(engine->GetCurrentTime() - target) < .05,
                        "Paused seek did not reach the requested time");
            }
            require(SUCCEEDED(engine->SetCurrentTime(engine->GetDuration())), "Seek to clip end failed");
            require(wait_for([&] {
                        LONGLONG timestamp{};
                        if (engine->OnVideoStreamTick(&timestamp) == S_OK)
                            frames.present(window, *engine.Get());
                        return !engine->IsSeeking();
                    }, events->failed), "Seek to clip end stayed busy");
            {
                ReviewThumbnails thumbnails(window, input, 2.0);
                thumbnails.set_strip_size(3);
                require(wait_for([&] {
                            auto tiles = thumbnails.strip();
                            return std::all_of(tiles.begin(), tiles.end(), [](auto& tile) { return bool(tile); });
                        }, events->failed), "Review filmstrip did not finish decoding");
                auto tiles = thumbnails.strip();
                require(tiles.size() == 3 && tiles.front()->pixels != tiles.back()->pixels,
                        "Filmstrip tiles show different positions in a long GOP");
                thumbnails.request_preview(2.0);
                require(wait_for([&] { return bool(thumbnails.preview()); }, events->failed),
                        "Hover at the end of the filmstrip should show the final frame");
                auto ending = thumbnails.preview();
                require(ending->width > tiles[0]->width && ending->width * 9 == ending->height * 16,
                        "Hover uses a higher-resolution frame with the source aspect ratio");
                thumbnails.request_preview(0.15);
                require(wait_for([&] { return thumbnails.preview() != ending; }, events->failed),
                        "Hover can scrub backward from the end of a clip");
                require(thumbnails.preview() && thumbnails.preview()->pixels != ending->pixels,
                        "Hover returns the requested frame after seeking backward");
                require(engine->IsPaused() && std::abs(engine->GetCurrentTime() - engine->GetDuration()) < .05,
                        "Filmstrip and hover decoding leave playback position unchanged");
                thumbnails.request_preview({});
                require(!thumbnails.preview(), "Leaving the timeline clears the preview");
                thumbnails.set_strip_size(6);
            }
            engine->Shutdown();
        }
        DestroyWindow(window);
        window = nullptr;
        MFShutdown();
        mf = false;
        CoUninitialize();
        com = false;
        fs::remove_all(dir);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        if (window)
            DestroyWindow(window);
        if (mf)
            MFShutdown();
        if (com)
            CoUninitialize();
        if (!dir.empty())
            std::wcerr << L"Test artifacts: " << dir << L"\n";
        return 1;
    }
}
