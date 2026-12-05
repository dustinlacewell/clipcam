#include "child_process.h"
#include <shlobj.h>
#include <objbase.h>

namespace cc {
fs::path cache_dir() {
    PWSTR path = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path)))
        throw Error("Cannot find the local app data folder.");
    fs::path dir = fs::path(path) / L"ClipCam" / L"Captures";
    CoTaskMemFree(path);
    return dir;
}
fs::path new_job() {
    GUID id{};
    if (FAILED(CoCreateGuid(&id)))
        throw Error("Cannot create a capture ID.");
    wchar_t name[40]{};
    StringFromGUID2(id, name, 40);
    auto dir = cache_dir() / name;
    fs::create_directories(dir);
    return dir;
}
std::wstring quote_arg(const std::wstring& s) {
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (wchar_t ch : s) {
        if (ch == L'\\') {
            ++slashes;
            continue;
        }
        out.append(ch == L'"' ? 2 * slashes + 1 : slashes, L'\\');
        out += ch;
        slashes = 0;
    }
    out.append(2 * slashes, L'\\');
    return out + L"\"";
}
} // namespace cc
