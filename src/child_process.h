#pragma once
#include <windows.h>
#include <filesystem>
#include <string>
#include <vector>
#include <stdexcept>

namespace cc {
namespace fs = std::filesystem;
using Args = std::vector<std::wstring>;
struct Error : std::runtime_error {
    using runtime_error::runtime_error;
};
class Handle {
    HANDLE h{};

  public:
    Handle() = default;
    explicit Handle(HANDLE value) : h(value) {}
    ~Handle() {
        reset();
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& a) noexcept : h(a.h) {
        a.h = nullptr;
    }
    Handle& operator=(Handle&& a) noexcept {
        if (this != &a) {
            reset();
            h = a.h;
            a.h = nullptr;
        }
        return *this;
    }
    HANDLE get() const {
        return h;
    }
    void reset() {
        if (h && h != INVALID_HANDLE_VALUE)
            CloseHandle(h);
        h = nullptr;
    }
};
// The child inherits only its three streams. A job ends it if the app exits.
class Child {
    Handle job, process, input;

  public:
    Child(const wchar_t* executable, const Args& args, const fs::path& log, const fs::path& work);
    bool done(DWORD wait = 0) const;
    DWORD code() const;
    void stop();
};
fs::path new_job();
fs::path cache_dir();
std::wstring quote_arg(const std::wstring& s);
} // namespace cc
