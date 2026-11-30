#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "Gear/Types.h"

// ShaderManifest: the shader start-up check (wave 8d, docs/after-finishing/wave8-logging-parity.md 3.4).
//
// ZOMBI.exe's shader start (0x5A3510) logs "Initializing shaders...", builds the `Shaders` and `Cache` folders next to the
// exe and checks that all three lists of its shader cache (`fxlist_PC.fxl`, `keyList_PC.kl`, `FxDescription_PC.fxd`,
// 0x5A2F70) exist before it hands the cache to the shader manager (0x5A3480); `/shaderlog:N` is the shader compiler's log
// level (docs/formats/engine_options.md). Our shaders are built with the program, HLSL to one library per file, and loaded
// as they are, so there is no start-up compile to cache and no list of compiled keys to keep (the exe's 1,838 keys are
// docs/formats/shader-audit.md's information, not ours). What stays of the exe's check is the question it asks: are the
// files the renderer is about to use the ones this build made? The build writes `shaders/shaders.manifest` beside the
// libraries (engine/shaders/WriteShaderManifest.cmake: per library the hash of its bytes and of its HLSL source, per entry
// point the hash of the generated source, the tools that made them); the check hashes each installed library and compares.
//
// What the check says: "Initializing shaders..." and then one line, `shaders: N libraries, M entry points, built with
// <tools>` when every library is the one the manifest names; a warning per library whose bytes are not (the build was
// changed after the manifest, or the app was altered); a missing library is a failure the renderer turns into a
// Gear::LoadError (8a's path: the fatal box), as it did when the library was first asked for; no manifest is one warning
// and no check (an app built before the manifest, or one copied without it). `/shaderlog:N` with N of 2 or more adds one
// line per entry point. Ours: the exe has no counterpart for the manifest, and the meaning of /shaderlog's levels is [I]
// (docs/deviations.md T380).
//
// initializeShaders runs once per process, from the first library the Metal renderer or the overlay's text renderer loads.
namespace Host::Render {

// One library of the manifest, and the hashes it lists for it (lower-case hexadecimal SHA-256)
struct ShaderLibraryRecord {
    std::string name;  // the path under shaders/ without the extension: "core/utils"
    std::string libraryHash;  // the installed library's bytes
    std::string sourceHash;  // the library's HLSL source
};

// One entry point of a library
struct ShaderEntryRecord {
    std::string library;
    std::string function;
    std::string stage;  // vert, frag or comp
    std::string flags;  // fetch, noinvariant: comma separated, "-" for none
    std::string generatedHash;  // the source the platform's compiler was given
};

struct ShaderManifest {
    std::vector<std::string> tools;  // "name version words", one per tool of the chain
    std::vector<ShaderLibraryRecord> libraries;
    std::vector<ShaderEntryRecord> entries;
};

// Reads the manifest's text; throws Gear::LoadError for a first line that is no manifest, a record that lacks fields or a
// record of an unknown kind (a newer writer's file is refused, not half read)
ShaderManifest parseShaderManifest(std::string_view text);

// What comparing the installed libraries with the manifest found
struct ShaderCheck {
    bool manifestFound = false;
    std::string manifestProblem;  // why the manifest could not be used (empty when found and read)
    ShaderManifest manifest;
    std::vector<std::string> missing;  // libraries the manifest lists that are not in the folder
    std::vector<std::string> changed;  // libraries whose bytes hash differently from the manifest's
};

// The manifest of `shaderDir` (shaders.manifest) against the library files beside it (<name><libraryExtension>: the Metal
// build's are .metallib)
ShaderCheck checkShaders(const std::filesystem::path& shaderDir, std::string_view libraryExtension);

// Writes the check's lines: "shaders: ..." and the warnings (a `shaderLog` of 2 or more adds a line per entry point)
void reportShaders(const ShaderCheck& check, i32 shaderLog);

// "Initializing shaders...", then checkShaders and reportShaders, once per process (the first call decides, later calls
// get its result). The level is exeOptions().shaderLog. Returns the check, whose `missing` the Metal renderer throws on.
const ShaderCheck& initializeShaders(const std::filesystem::path& shaderDir, std::string_view libraryExtension);

}  // namespace Host::Render
