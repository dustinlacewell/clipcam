#include "output.h"
#include <objidl.h>
#include <gdiplus.h>
#include <iostream>
#include <string>

using namespace cc;
static void require(bool ok, const char* why) {
    if (!ok)
        throw Error(why);
}

static void read_image() {
    require(OpenClipboard(nullptr), "reader could not open clipboard");
    struct Close {
        ~Close() {
            CloseClipboard();
        }
    } close;
    auto dib = GetClipboardData(CF_DIB);
    require(dib != nullptr, "bitmap format missing");
    auto h = static_cast<BITMAPINFOHEADER*>(GlobalLock(dib));
    require(h && h->biWidth == 3 && h->biHeight == 2 && h->biBitCount == 24,
            "expected a bottom-up 24-bit bitmap");
    auto p = reinterpret_cast<const BYTE*>(h) + h->biSize;
    // Three pixels per row plus three padding bytes. Cyan comes first in the bottom row.
    require(p[0] == 255 && p[1] == 255 && p[2] == 0 && p[12] == 0 && p[13] == 0 && p[14] == 255,
            "bitmap row order, stride or color mismatch");
    GlobalUnlock(dib);
    auto png = GetClipboardData(RegisterClipboardFormatW(L"PNG"));
    require(png != nullptr, "PNG format missing");
    IStream* stream{};
    require(SUCCEEDED(CreateStreamOnHGlobal(png, FALSE, &stream)), "PNG stream failed");
    {
        Gdiplus::Bitmap decoded(stream);
        Gdiplus::Color top, bottom;
        require(decoded.GetWidth() == 3 && decoded.GetHeight() == 2, "PNG dimensions");
        decoded.GetPixel(0, 0, &top);
        decoded.GetPixel(0, 1, &bottom);
        require(top.GetValue() == 0xffff0000 && bottom.GetValue() == 0xff00ffff, "PNG color or opacity");
    }
    stream->Release();
}

static void round_trip() {
    // A private window station has its own clipboard. Never touch the interactive clipboard.
    auto station = CreateWindowStationW(nullptr, 0, WINSTA_ALL_ACCESS, nullptr);
    USEROBJECTFLAGS flags{};
    require(station && GetUserObjectInformationW(station, UOI_FLAGS, &flags, sizeof(flags), nullptr) &&
                !(flags.dwFlags & WSF_VISIBLE),
            "expected a noninteractive window station");
    require(SetProcessWindowStation(station), "could not select isolated window station");
    wchar_t name[256]{};
    require(GetUserObjectInformationW(station, UOI_NAME, name, sizeof(name), nullptr), "window station name");
    auto desktopName = L"ClipCamTest" + std::to_wstring(GetCurrentProcessId());
    auto desk = CreateDesktopW(desktopName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    require(desk && SetThreadDesktop(desk), "could not create isolated desktop");
    HWND owner = CreateWindowW(L"STATIC", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    require(owner != nullptr, "missing clipboard owner");
    require(CountClipboardFormats() == 0, "isolated clipboard already in use");
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    require(Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok, "GDI+ startup");
    Surface image(3, 2);
    SetPixel(image.dc, 0, 0, RGB(255, 0, 0));
    SetPixel(image.dc, 0, 1, RGB(0, 255, 255));
    GdiFlush();
    copy_image(owner, image);
    // Materialized formats must survive shutdown of the editor or clipboard owner.
    DestroyWindow(owner);
    wchar_t exe[32768]{};
    GetModuleFileNameW(nullptr, exe, 32768);
    std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --reader";
    auto desktop = std::wstring(name) + L"\\" + desktopName;
    STARTUPINFOW si{sizeof(si)};
    si.lpDesktop = desktop.data();
    PROCESS_INFORMATION pi{};
    require(CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi),
            "could not start independent reader");
    CloseHandle(pi.hThread);
    auto wait = WaitForSingleObject(pi.hProcess, 10000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    if (OpenClipboard(nullptr)) {
        EmptyClipboard();
        CloseClipboard();
    }
    require(wait == WAIT_OBJECT_0 && code == 0, "independent clipboard reader failed");
    Gdiplus::GdiplusShutdown(token);
}
int wmain(int argc, wchar_t**) {
    try {
        if (argc == 1)
            round_trip();
        else {
            Gdiplus::GdiplusStartupInput input;
            ULONG_PTR token{};
            Gdiplus::GdiplusStartup(&token, &input, nullptr);
            read_image();
            Gdiplus::GdiplusShutdown(token);
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
