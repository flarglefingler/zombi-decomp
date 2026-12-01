#include "Render/ShaderManifest.h"

#include <fstream>
#include <iterator>
#include <mutex>
#include <sstream>

#include "App/ExeOptions.h"
#include "DataPack/Hashing.h"
#include "Gear/Logging/Log.h"

// The shader start-up check (ShaderManifest.h; wave 8d of docs/after-finishing/wave8-logging-parity.md, 3.4). Ours: the
// exe's check (0x5A3510, 0x5A2F70) asks whether its cache's three lists exist; this one asks whether the libraries are the
// ones the build made.
namespace Host::Render {
namespace {

constexpr std::string_view kManifestFile = "shaders.manifest";
constexpr std::string_view kFirstLine = "ZOMBI shader manifest 1";

// The /shaderlog level from which the check writes one line for each entry point [I]: the exe's /shaderlog:N (default 1,
// DAT_00D310F8) is the compiler's level, whose lines are not known (docs/deviations.md T380)
constexpr i32 kShaderLogEntries = 2;

// How many hexadecimal digits of a hash a line shows
constexpr int kHashDigits = 12;

std::vector<std::string_view> words(std::string_view line) {
    std::vector<std::string_view> result;
    size_t position = 0;
    while (position < line.size()) {
        const size_t blank = line.find(' ', position);
        const size_t end = blank == std::string_view::npos ? line.size() : blank;
        if (end > position) result.push_back(line.substr(position, end - position));
        position = end + 1;
    }

    return result;
}

bool readFile(const std::filesystem::path& path, std::vector<u8>& bytes) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return false;
    bytes.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    return true;
}

}  // namespace

ShaderManifest parseShaderManifest(std::string_view text) {
    ShaderManifest manifest;
    std::istringstream lines{std::string(text)};
    std::string line;
    if (!std::getline(lines, line) || line != kFirstLine)
        throw Gear::LoadError("shader manifest: the first line is not \"" + std::string(kFirstLine) + "\"");

    int lineNumber = 1;
    while (std::getline(lines, line)) {
        ++lineNumber;
        const std::vector<std::string_view> fields = words(line);
        if (fields.empty()) continue;

        const auto bad = [&](const char* what) {
            return Gear::LoadError(Gear::format("shader manifest line %d: %s", lineNumber, what));
        };
        if (fields[0] == "tool") {
            if (fields.size() < 3) throw bad("a tool needs a name and a version");
            manifest.tools.push_back(line.substr(5));
        } else if (fields[0] == "library") {
            if (fields.size() != 4) throw bad("a library needs a name and two hashes");
            manifest.libraries.push_back({std::string(fields[1]), std::string(fields[2]), std::string(fields[3])});
        } else if (fields[0] == "header") {
            if (fields.size() != 3) throw bad("a header needs a path and a hash");
        } else if (fields[0] == "entry") {
            if (fields.size() != 6) throw bad("an entry needs a library, a function, a stage, flags and a hash");
            manifest.entries.push_back({std::string(fields[1]), std::string(fields[2]), std::string(fields[3]),
                                        std::string(fields[4]), std::string(fields[5])});
        } else {
            throw bad("an unknown kind of record");
        }
    }

    return manifest;
}

ShaderCheck checkShaders(const std::filesystem::path& shaderDir, std::string_view libraryExtension) {
    ShaderCheck check;
    std::vector<u8> bytes;
    const std::filesystem::path manifestPath = shaderDir / std::string(kManifestFile);
    if (!readFile(manifestPath, bytes)) {
        check.manifestProblem = "no " + manifestPath.string();
        return check;
    }

    try {
        check.manifest =
            parseShaderManifest(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    } catch (const Gear::LoadError& error) {
        check.manifestProblem = error.what();
        return check;
    }
    check.manifestFound = true;

    for (const ShaderLibraryRecord& library : check.manifest.libraries) {
        if (!readFile(shaderDir / (library.name + std::string(libraryExtension)), bytes)) {
            check.missing.push_back(library.name);
            continue;
        }

        if (DataPack::hexDigest(DataPack::sha256(bytes)) != library.libraryHash) check.changed.push_back(library.name);
    }

    return check;
}

void reportShaders(const ShaderCheck& check, i32 shaderLog) {
    if (!check.manifestFound) {
        LOG_WARN(Gear::Module::Shaders, "shaders: %s: the libraries are not checked", check.manifestProblem.c_str());
        return;
    }

    for (const std::string& name : check.missing)
        LOG_ERROR(Gear::Module::Shaders, "shaders: library %s is missing", name.c_str());
    for (const std::string& name : check.changed)
        LOG_WARN(Gear::Module::Shaders, "shaders: library %s is not the one this build made", name.c_str());

    if (check.missing.empty() && check.changed.empty()) {
        std::string tools;
        for (const std::string& tool : check.manifest.tools) tools += (tools.empty() ? "" : ", ") + tool;
        LOG_INFO(Gear::Module::Shaders, "shaders: %zu libraries, %zu entry points, built with %s",
                 check.manifest.libraries.size(), check.manifest.entries.size(), tools.c_str());
    }

    if (shaderLog < kShaderLogEntries) return;
    for (const ShaderEntryRecord& entry : check.manifest.entries)
        LOG_INFO(Gear::Module::Shaders, "shaders: %s:%s (%s, flags %s) from %.*s", entry.library.c_str(),
                 entry.function.c_str(), entry.stage.c_str(), entry.flags.c_str(), kHashDigits,
                 entry.generatedHash.c_str());
}

const ShaderCheck& initializeShaders(const std::filesystem::path& shaderDir, std::string_view libraryExtension) {
    static std::once_flag once;
    static ShaderCheck check;
    std::call_once(once, [&] {
        // 0x5A3510: the shader start's first line, before the check
        LOG_INFO(Gear::Module::Shaders, "Initializing shaders...");
        check = checkShaders(shaderDir, libraryExtension);
        reportShaders(check, App::exeOptions().shaderLog);
    });

    return check;
}

}  // namespace Host::Render
