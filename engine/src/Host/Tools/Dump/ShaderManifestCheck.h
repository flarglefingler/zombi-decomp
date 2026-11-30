#pragma once

// zd_dump --check-shader-manifest [<shaders folder>] (ShaderManifestCheck.cpp): the shader start-up check's reader and
// comparison (Host/Render/ShaderManifest.h) over manifests and libraries it makes in a temporary folder; with a folder
// (an app's Contents/Resources/shaders) it also checks that folder's manifest against its libraries and prints the
// counts. Returns 1 when a check failed.
namespace Host::Tools {
int shaderManifestCheck(const char* shaderFolder);
}
