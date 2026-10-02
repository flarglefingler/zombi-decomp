#include "devconsole/launch.h"

#include <mach-o/dyld.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include "core/log.h"

namespace devconsole {

Launch Launch::take(int& argc, char** argv) {
    Launch l;
    int out = 1;
    for (int i = 1; i < argc;) {
        const std::string a = argv[i];
        if (a == "--screenshot" || a == "--replay" || a == "--list-wogs") l.offscreen = true;
        if (a.size() < 2 || a[0] != '+') {
            argv[out++] = argv[i++];
            continue;
        }
        Words words{a.substr(1)};
        for (i++; i < argc && argv[i][0] != '+' && std::strncmp(argv[i], "--", 2) != 0; i++) words.push_back(argv[i]);
        if (words[0] == "set") words.erase(words.begin());  // +set name value
        if (!words.empty()) l.commands.push_back(std::move(words));
    }
    argc = out;
    argv[out] = nullptr;
    for (int i = 0; i < argc; i++) l.viewerArgs.push_back(argv[i]);
    return l;
}

std::string configDir() {
    std::filesystem::path dir;
    if (const char* d = std::getenv("ZD_CONFIG_DIR")) dir = d;
    else if (const char* home = std::getenv("HOME")) dir = std::filesystem::path(home) / "Library/Application Support/zdecomp";
    else return "";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir.string();
}

std::string findConfig(const std::string& name) {
    std::vector<std::filesystem::path> tries{name};
    if (std::filesystem::path(name).extension().empty()) tries.push_back(name + ".cfg");
    const std::string dir = configDir();
    if (!dir.empty() && std::filesystem::path(name).is_relative())
        for (size_t i = 0, n = tries.size(); i < n; i++) tries.push_back(std::filesystem::path(dir) / tries[i]);
    std::error_code ec;
    for (const auto& p : tries)
        if (std::filesystem::is_regular_file(p, ec)) return p.string();
    return "";
}

void restartViewer(const std::vector<std::string>& args) {
    char path[4096];
    u32 size = sizeof(path);
    if (_NSGetExecutablePath(path, &size) != 0) {
        LOG_ERROR("restart: can't find the executable");
        return;
    }
    std::vector<char*> argv;
    for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    std::fflush(stdout);
    std::fflush(stderr);
    execv(path, argv.data());
    LOG_ERROR("restart: %s", std::strerror(errno));
}

}  // namespace devconsole
