#pragma once

#include <filesystem>

// Where ZOMBI.app keeps its parts (docs/engine.md, The ZOMBI app): the executable in
// Contents/MacOS, the shader libraries and the cloned game Data in Contents/Resources, the
// gamecode and FFmpeg libraries in Contents/Frameworks.
namespace Host::App {

// The folder of the running executable: ZOMBI.app/Contents/MacOS.
std::filesystem::path executableDir();

// The bundle's Contents/Resources.
std::filesystem::path resourcesDir();

// The folder ZOMBI.app sits in.
std::filesystem::path bundleParentDir();

}  // namespace Host::App
