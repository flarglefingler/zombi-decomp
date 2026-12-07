#include "ShaderManifestCheck.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include "PosixShim.h"

#include "Render/ShaderManifest.h"

// The shader start-up check (Host/Render/ShaderManifest.h; docs/after-finishing/wave8-logging-parity.md 3.4): the
// manifest's reader against good and bad text, and the comparison of a folder's libraries with the hashes the manifest
// lists, in a temporary folder with three small files whose SHA-256 are the published ones (FIPS 180-4's "abc" and the
// empty message). It needs no game data and no shader build.
namespace Host::Tools {
namespace {

namespace fs = std::filesystem;
using Host::Render::ShaderCheck;

constexpr const char* kExtension = ".metallib";
constexpr const char* kHashOfAbc = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
constexpr const char* kHashOfNothing = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
constexpr const char* kSourceHash = "1111111111111111111111111111111111111111111111111111111111111111";

int failureCount = 0;

void expect(bool same, const std::string& what) {
    std::printf("%s %s\n", same ? "ok  " : "FAIL", what.c_str());
    if (!same) failureCount++;
}

// What parsing a manifest's text says: "tools/libraries/entries", or the error's text
std::string parsed(const std::string& text) {
    try {
        const Host::Render::ShaderManifest manifest = Host::Render::parseShaderManifest(text);
        return std::to_string(manifest.tools.size()) + "/" + std::to_string(manifest.libraries.size()) + "/" +
               std::to_string(manifest.entries.size());
    } catch (const std::exception& error) {
        return error.what();
    }
}

void write(const fs::path& path, const std::string& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << bytes;
}

std::string names(const std::vector<std::string>& list) {
    std::string text;
    for (const std::string& name : list) text += (text.empty() ? "" : ",") + name;
    return text.empty() ? "none" : text;
}

const std::string kManifest = std::string("ZOMBI shader manifest 1\n") + "tool glslang 11:16.6.0\n" +
                              "tool metal 32023.921 (metalfe-32023.921.6)\n" + "library core/a " + kHashOfAbc + " " +
                              kSourceHash + "\n" + "library zd/b " + kHashOfNothing + " " + kSourceHash + "\n" +
                              "header zd/core/x.hlsli " + kSourceHash + "\n" + "entry core/a vs_Copy vert - " +
                              kSourceHash + "\n" + "entry core/a ps_Fetch frag fetch " + kSourceHash + "\n" +
                              "entry zd/b vs_Text vert noinvariant " + kSourceHash + "\n";

}  // namespace

int shaderManifestCheck(const char* shaderFolder) {
    // The reader
    expect(parsed(kManifest) == "2/2/3",
           "a manifest with two tools, two libraries, a header and three entries reads: " + parsed(kManifest));
    expect(parsed("ZOMBI shader manifest 1\n") == "0/0/0", "a manifest with no record reads empty");
    expect(parsed("something else\n").find("first line") != std::string::npos,
           "another first line is refused: " + parsed("something else\n"));
    expect(parsed("ZOMBI shader manifest 1\nlibrary core/a abc\n").find("line 2") != std::string::npos,
           "a library with one hash is refused, with its line: " +
               parsed("ZOMBI shader manifest 1\nlibrary core/a abc\n"));
    expect(parsed("ZOMBI shader manifest 1\nvariant a b c\n").find("unknown kind") != std::string::npos,
           "a record of a kind this reader does not know is refused: " +
               parsed("ZOMBI shader manifest 1\nvariant a b c\n"));
    expect(parsed("ZOMBI shader manifest 1\nentry core/a vs_Copy vert -\n").find("line 2") != std::string::npos,
           "an entry without its hash is refused");

    // The comparison, in a temporary folder
    char pattern[] = "/tmp/zd-shader-manifest-XXXXXX";
    const fs::path folder = mkdtemp(pattern);
    write(folder / "shaders.manifest", kManifest);
    write(folder / (std::string("core/a") + kExtension), "abc");
    write(folder / (std::string("zd/b") + kExtension), "");
    {
        const ShaderCheck check = Host::Render::checkShaders(folder, kExtension);
        expect(check.manifestFound && check.missing.empty() && check.changed.empty(),
               "libraries that are the ones the manifest names: found " + std::to_string(check.manifestFound) +
                   ", missing " + names(check.missing) + ", changed " + names(check.changed));
        expect(check.manifest.libraries.size() == 2 && check.manifest.entries.size() == 3,
               "the check carries the manifest it read");
    }

    write(folder / (std::string("core/a") + kExtension), "abd");
    {
        const ShaderCheck check = Host::Render::checkShaders(folder, kExtension);
        expect(names(check.changed) == "core/a" && check.missing.empty(),
               "a library with another byte is a changed one: " + names(check.changed));
    }

    fs::remove(folder / (std::string("zd/b") + kExtension));
    {
        const ShaderCheck check = Host::Render::checkShaders(folder, kExtension);
        expect(names(check.missing) == "zd/b" && names(check.changed) == "core/a",
               "a library that is gone is a missing one, and the other is still changed: missing " +
                   names(check.missing) + ", changed " + names(check.changed));
    }

    write(folder / "shaders.manifest", "garbage\n");
    {
        const ShaderCheck check = Host::Render::checkShaders(folder, kExtension);
        expect(!check.manifestFound && check.missing.empty() && !check.manifestProblem.empty(),
               "a manifest that cannot be read is no check, with its reason: " + check.manifestProblem);
    }

    fs::remove(folder / "shaders.manifest");
    {
        const ShaderCheck check = Host::Render::checkShaders(folder, kExtension);
        expect(!check.manifestFound && check.manifestProblem.find("shaders.manifest") != std::string::npos,
               "no manifest is no check, and its reason names the file");
    }
    fs::remove_all(folder);

    // An app's own folder
    if (shaderFolder) {
        const ShaderCheck check = Host::Render::checkShaders(shaderFolder, kExtension);
        std::printf("folder: manifest %s, %zu libraries, %zu entry points, %zu tools, %zu missing, %zu changed\n",
                    check.manifestFound ? "found" : "not found", check.manifest.libraries.size(),
                    check.manifest.entries.size(), check.manifest.tools.size(), check.missing.size(),
                    check.changed.size());
        expect(check.manifestFound && check.missing.empty() && check.changed.empty(),
               "the app's libraries are the ones its manifest names");
    }

    std::printf("shader manifest check: %s\n", failureCount ? "FAILED" : "ok");
    return failureCount ? 1 : 0;
}

}  // namespace Host::Tools
