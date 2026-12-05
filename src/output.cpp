#include "output.h"
#include "fit.h"
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <objidl.h>
#include <gdiplus.h>

namespace cc {
namespace {
constexpr CLSID pngEncoder = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};

class Clipboard {
  public:
    explicit Clipboard(HWND owner) {
        const auto deadline = GetTickCount64() + 750;
        while (!OpenClipboard(owner)) {
            if (GetTickCount64() >= deadline)
                throw Error("The clipboard is busy. Use Copy last capture to try again.");
            Sleep(12);
        }
        if (!EmptyClipboard()) {
            CloseClipboard();
            throw Error("Windows could not clear the clipboard.");
        }
    }
    ~Clipboard() {
        CloseClipboard();
    }
};
class ClipboardData {
    HGLOBAL memory;

  public:
    explicit ClipboardData(size_t bytes) : memory(GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes)) {
        if (!memory)
            throw Error("Out of clipboard memory.");
    }
    explicit ClipboardData(HGLOBAL block) : memory(block) {}
    ClipboardData(const ClipboardData&) = delete;
    ~ClipboardData() {
        if (memory)
            GlobalFree(memory);
    }
    BYTE* lock() {
        auto p = static_cast<BYTE*>(GlobalLock(memory));
        if (!p)
            throw Error("Cannot lock clipboard memory.");
        return p;
    }
    void unlock() {
        GlobalUnlock(memory);
    }
    bool put(UINT format) {
        if (!memory || !format || !SetClipboardData(format, memory))
            return false;
        memory = nullptr;
        return true;
    }
};
HGLOBAL png_block(const Surface& s) {
    IStream* stream{};
    if (FAILED(CreateStreamOnHGlobal(nullptr, FALSE, &stream)))
        return nullptr;
    Gdiplus::Bitmap bitmap(s.width, s.height, s.width * 4, PixelFormat32bppRGB, s.pixels);
    auto status = bitmap.Save(stream, &pngEncoder);
    HGLOBAL block{};
    GetHGlobalFromStream(stream, &block);
    stream->Release();
    if (status == Gdiplus::Ok)
        return block;
    GlobalFree(block);
    return nullptr;
}
} // namespace
void copy_image(HWND owner, const Surface& s) {
    const size_t stride = (size_t(s.width) * 3 + 3) & ~size_t(3);
    const size_t bytes = stride * s.height;
    ClipboardData dib(sizeof(BITMAPINFOHEADER) + bytes);
    BYTE* buffer = dib.lock();
    BITMAPINFOHEADER header{sizeof(header), s.width, s.height, 1, 24, BI_RGB, static_cast<DWORD>(bytes)};
    memcpy(buffer, &header, sizeof(header));
    // CF_DIB readers commonly expect bottom-up BGR. GDI's fourth source byte is undefined.
    for (int y = 0; y < s.height; ++y) {
        const BYTE* src = s.pixels + size_t(s.height - 1 - y) * s.width * 4;
        BYTE* dst = buffer + sizeof(header) + y * stride;
        for (int x = 0; x < s.width; ++x, src += 4, dst += 3)
            memcpy(dst, src, 3);
    }
    dib.unlock();
    ClipboardData png(png_block(s));
    static const UINT pngFormat = RegisterClipboardFormatW(L"PNG");
    Clipboard clipboard(owner);
    const bool pngPublished = png.put(pngFormat);
    if (!dib.put(CF_DIB) && !pngPublished)
        throw Error("Windows could not copy the screenshot. Use Copy last capture to retry.");
}
static void check_video(const fs::path& p) {
    auto n = fs::file_size(p);
    if (!n || n >= upload_limit)
        throw Error("Video size exceeds the upload limit.");
}
void copy_video(HWND owner, const fs::path& p) {
    check_video(p);
    auto path = p.wstring();
    size_t n = sizeof(DROPFILES) + (path.size() + 2) * sizeof(wchar_t);
    ClipboardData data(n);
    auto block = data.lock();
    auto drop = reinterpret_cast<DROPFILES*>(block);
    drop->pFiles = sizeof(DROPFILES);
    drop->fWide = TRUE;
    memcpy(block + sizeof(DROPFILES), path.data(), path.size() * sizeof(wchar_t));
    data.unlock();
    Clipboard clipboard(owner);
    if (!data.put(CF_HDROP))
        throw Error("Windows could not copy the video.");
}
static fs::path choose(HWND owner, bool video) {
    wchar_t path[32768] = L"ClipCam";
    OPENFILENAMEW ofn{sizeof(ofn)};
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = video ? L"MP4 video\0*.mp4\0" : L"PNG image\0*.png\0";
    ofn.lpstrDefExt = video ? L"mp4" : L"png";
    ofn.lpstrFile = path;
    ofn.nMaxFile = 32768;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&ofn)) {
        if (CommDlgExtendedError())
            throw Error("Cannot open the save dialog.");
        return {};
    }
    return path;
}
void save_image(HWND owner, const Surface& s) {
    auto dest = choose(owner, false);
    if (dest.empty())
        return;
    write_png(dest, s);
}
void write_png(const fs::path& dest, const Surface& s) {
    Gdiplus::Bitmap bitmap(s.width, s.height, s.width * 4, PixelFormat32bppRGB, s.pixels);
    if (bitmap.Save(dest.c_str(), &pngEncoder) != Gdiplus::Ok)
        throw Error("Cannot save the PNG.");
}
void save_video(HWND owner, const fs::path& src) {
    check_video(src);
    auto dest = choose(owner, true);
    if (!dest.empty() && !(fs::exists(dest) && fs::equivalent(dest, src)))
        fs::copy_file(src, dest, fs::copy_options::overwrite_existing);
}
} // namespace cc
