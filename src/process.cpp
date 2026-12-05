#include "child_process.h"
#include <shlobj.h>
#include <objbase.h>
#include <array>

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
static fs::path encoder_path(const wchar_t* executable) {
    std::vector<wchar_t> env(32768), path(32768);
    DWORD length = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
    if (length && length < path.size()) {
        auto tools = fs::path(path.data()).parent_path() / L"ffmpeg";
        std::error_code error;
        if (fs::is_regular_file(tools / L"ffmpeg.exe", error) &&
            fs::is_regular_file(tools / L"ffprobe.exe", error))
            return tools / executable;
    }
    // Source builds can use PATH. Capture directories and the current directory are not tool roots.
    DWORD n = GetEnvironmentVariableW(L"PATH", env.data(), DWORD(env.size()));
    if (!n || n >= env.size())
        throw Error("Cannot read PATH.");
    DWORD found = SearchPathW(env.data(), executable, nullptr, DWORD(path.size()), path.data(), nullptr);
    if (!found || found >= path.size())
        throw Error("Install FFmpeg with ffmpeg.exe and ffprobe.exe on PATH.");
    return fs::path(path.data());
}
Child::Child(const wchar_t* executable, const Args& args, const fs::path& log, const fs::path& work) {
    auto path = encoder_path(executable);
    std::wstring cmd = quote_arg(path.native());
    for (auto& a : args)
        cmd += L" " + quote_arg(a);
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rd{}, wr{};
    if (!CreatePipe(&rd, &wr, &sa, 0))
        throw Error("Cannot create encoder input.");
    Handle read(rd);
    input = Handle(wr);
    SetHandleInformation(input.get(), HANDLE_FLAG_INHERIT, 0);
    Handle file(CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (file.get() == INVALID_HANDLE_VALUE)
        throw Error("Cannot open the encoder log.");
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = rd;
    si.StartupInfo.hStdOutput = file.get();
    si.StartupInfo.hStdError = file.get();
    SIZE_T bytes{};
    InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
    std::vector<BYTE> memory(bytes);
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(memory.data());
    if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &bytes))
        throw Error("Cannot prepare encoder handles.");
    struct Attributes {
        LPPROC_THREAD_ATTRIBUTE_LIST p;
        ~Attributes() {
            DeleteProcThreadAttributeList(p);
        }
    } attributes{si.lpAttributeList};
    HANDLE streams[]{rd, file.get()};
    if (!UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, streams,
                                   sizeof(streams), nullptr, nullptr))
        throw Error("Cannot set encoder handles.");
    job = Handle(CreateJobObjectW(nullptr, nullptr));
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
        throw Error("Cannot prepare encoder job.");
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(path.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                        EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr,
                        work.c_str(), &si.StartupInfo, &pi))
        throw Error("Cannot start FFmpeg.");
    process = Handle(pi.hProcess);
    Handle thread(pi.hThread);
    if (!AssignProcessToJobObject(job.get(), pi.hProcess)) {
        TerminateProcess(pi.hProcess, 1);
        throw Error("Cannot own encoder job.");
    }
    if (ResumeThread(pi.hThread) == DWORD(-1))
        throw Error("Cannot resume FFmpeg.");
}
bool Child::done(DWORD wait) const {
    return WaitForSingleObject(process.get(), wait) == WAIT_OBJECT_0;
}
DWORD Child::code() const {
    DWORD result = 1;
    GetExitCodeProcess(process.get(), &result);
    return result;
}
void Child::stop() {
    DWORD wrote{};
    if (input.get())
        WriteFile(input.get(), "q\n", 2, &wrote, nullptr);
    input.reset();
}
} // namespace cc
