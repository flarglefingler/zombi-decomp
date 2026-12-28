#pragma once

#include "Platform/Platform.h"
#include "Render/FrameSubmission.h"

namespace Host::Render {

// One eye of a VR frame (Renderer::drawEyes): its camera and the image it is drawn into. Both eyes' targets share one
// command buffer and one size
struct EyeView {
    Camera camera;
    Platform::FrameTarget target;
};

}  // namespace Host::Render
