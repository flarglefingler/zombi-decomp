#pragma once

// zd_dump --check-frame-constants (FrameConstantsCheck.cpp): the frame's constants block against the original packing.
// Was: nothing (new).
namespace Host::Tools {

// Builds Render/Constants/FrameConstants.cpp's FrameUniforms for 512 fixed input sets (every effect bit, the fog, the
// smog, the vignette, the bloom's depth fog, the anti-aliasing, the noise of a capture face and of a frame...) and
// compares the 64-bit FNV-1a hash of each block's bytes with the golden file's (tools/frame_constants_golden.txt),
// which holds the hashes of the packing that stood inline in Renderer::Impl::encodeScene before it moved
// (Render/Metal/Renderer.mm at 588225109). Prints "ok" / "FAIL" lines; returns the number of failures.
int frameConstantsCheck(const char* goldenPath);

}  // namespace Host::Tools
