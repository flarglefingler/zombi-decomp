#pragma once

#include <filesystem>
#include <string>

#ifdef _WIN32
#include <windows.h>
// (windows.h defines `near` and `far` as empty macros, which the engine uses as names: K3D/ObjectVolume.h, World/World.h)
#undef near
#undef far
#else
#include <dlfcn.h>
#endif

// DynamicLibrary (header): the operating system's calls for loading a shared library at run time and finding where this
// program's own code lives, behind one set of names. LibraryLoading.cpp loads the gamecode library with them (the exe loads
// its DLL with LoadLibrary: 0x61F240). On macOS and Linux they are dlopen, dlsym, dlerror and dladdr, inline (the macOS
// object code is the one it was); on Windows LoadLibraryW, GetProcAddress, FormatMessage and GetModuleHandleEx.
//   open          the library at a UTF-8 path, RTLD_NOW | RTLD_LOCAL; null when it cannot be loaded (lastError says why)
//   symbol        an export of a loaded library, null when it has none
//   lastError     the loader's message for the last failed open (dlerror's text as it is: kept until the next call)
//   moduleFolder  the folder of the executable or library that holds the code at `address` (an address of a function of
//                 this program); "." when the system cannot say
// Ours, not the original's. Unverified: the Windows half is compiled with mingw-w64 and the Linux half (the
// macOS one, dlfcn) with clang against a Debian sysroot; neither was run.

namespace LyN::AiNative::DynamicLibrary {

#ifdef _WIN32

// (the path is UTF-8, as every path of the program is made: the program's manifest makes the narrow code page UTF-8)
inline void* open(const std::string& path) {
    const std::u8string utf8(path.begin(), path.end());
    return reinterpret_cast<void*>(LoadLibraryW(std::filesystem::path(utf8).c_str()));
}

inline void* symbol(void* handle, const char* name) {
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(handle), name));
}

inline const char* lastError() {
    const DWORD code = GetLastError();
    char text[512] = {};
    FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, text,
                   DWORD(sizeof(text) - 1), nullptr);
    std::string message = text;
    while (!message.empty() && (message.back() == '\n' || message.back() == '\r' || message.back() == ' '))
        message.pop_back();

    // (kept in the calling thread until its next call, as dlerror's text is)
    static thread_local std::string kept;
    kept = message + " (error " + std::to_string(code) + ")";
    return kept.c_str();
}

inline std::filesystem::path moduleFolder(const void* address) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCWSTR>(address), &module))
        return ".";

    wchar_t path[MAX_PATH * 4] = {};
    const DWORD length = GetModuleFileNameW(module, path, DWORD(sizeof(path) / sizeof(path[0])));
    if (length == 0 || length >= sizeof(path) / sizeof(path[0])) return ".";

    std::error_code error;
    const std::filesystem::path file =
        std::filesystem::canonical(std::filesystem::path(std::wstring(path, length)), error);
    return error ? std::filesystem::path(".") : file.parent_path();
}

#else

// (always inline: the calls are the dl calls themselves, so the macOS object code is the one the calls made directly)
[[gnu::always_inline]] inline void* open(const std::string& path) {
    return dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
}

[[gnu::always_inline]] inline void* symbol(void* handle, const char* name) { return dlsym(handle, name); }

[[gnu::always_inline]] inline const char* lastError() { return dlerror(); }

[[gnu::always_inline]] inline std::filesystem::path moduleFolder(const void* address) {
    Dl_info info{};
    if (!dladdr(address, &info) || !info.dli_fname) return ".";

    std::error_code ec;
    const std::filesystem::path executablePath = std::filesystem::canonical(info.dli_fname, ec);

    return ec ? std::filesystem::path(".") : executablePath.parent_path();
}

#endif

}  // namespace LyN::AiNative::DynamicLibrary
