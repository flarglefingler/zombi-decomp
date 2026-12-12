// NullRenderer: Host::Render::Renderer with no GPU behind it, the renderer the Windows and Linux builds link until a GPU backend
// of their own (the Vulkan one, docs/after-finishing/vulkan-backend.md) is wired in. Every call is accepted and draws
// nothing: the program starts, runs its game clock, its audio and its input, and opens a window without a picture;
// every run that does not read a frame back (the headless checks) is the game's. A call that would return a picture
// (renderToPng and its sequence, offscreen frames) returns false: the caller says it failed and goes on.
//
// It is a stand-in the way a test double is one, not a feature: the picture is the backend's job, and the backend replaces this
// file's CMake line (ZD_NULL_RENDERER=OFF) and not the interface (Render/Renderer.h). Ours, not the original's.
// Unverified on Windows and Linux: compiled with mingw-w64 and with clang against a Debian sysroot, never run.

#include "Render/Renderer.h"

#include <cmath>

namespace Host::Render {

// Camera's four functions are plain math the host and ScreenLayout call (the viewer's movement, the aspect fill), and the
// Metal backend defines them in Render/Metal/Renderer.mm: a build without that file defines them here, line for line the
// same (a backend of Windows's and Linux's own carries them with it and this file goes: NullRenderer.cmake)
namespace {
bool hasAxes(const Camera& camera) { return camera.up.x != 0 || camera.up.y != 0 || camera.up.z != 0; }
}  // namespace

Gear::Vec3 Camera::forward() const {
    if (hasAxes(*this)) return Gear::normalize(look);
    return {std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch)};
}

Gear::Vec3 Camera::right() const {
    return Gear::normalize(Gear::cross(forward(), hasAxes(*this) ? up : Gear::Vec3{0, 0, 1}));
}

Gear::Mat4 Camera::view() const {
    return Gear::Mat4::lookAt(position, position + forward(), hasAxes(*this) ? up : Gear::Vec3{0, 0, 1});
}

Gear::Mat4 Camera::projection(f32 aspect, f32 zNear, f32 zFar) const {
    Gear::Mat4 result = Gear::Mat4::perspective(fovY, aspect, zNear, zFar);
    if (ndcScale[0] == 1.0f && ndcScale[1] == 1.0f && ndcOffset[0] == 0.0f && ndcOffset[1] == 0.0f) return result;

    // 0x48C9F0: `_11` and `_22` scaled; the centre's offset is the terms the depth multiplies (the clip w is -z)
    result.at(0, 0) *= ndcScale[0];
    result.at(1, 1) *= ndcScale[1];
    result.at(0, 2) = -ndcOffset[0];
    result.at(1, 2) = -ndcOffset[1];

    return result;
}

struct Renderer::Impl {
    DebugSettings debug;
    std::string sector;
    FrameSubmission pending;
    DrawCounters counters;
};

Renderer::Renderer(DeviceHandle, const std::string&) : impl_(std::make_unique<Impl>()) {}
Renderer::~Renderer() = default;

void Renderer::setScene(const LyN::K3D::Scene&, LyN::K3D::Assets&) {}
bool Renderer::prepareSceneResources(const LyN::K3D::Scene&, LyN::K3D::Assets&, u64) {
    return true;  // nothing to upload: the next scene is ready
}
void Renderer::setParticles(const LyN::Particles::ParticleWorld*, LyN::K3D::Assets&) {}
DebugSettings& Renderer::debugSettings() { return impl_->debug; }
void Renderer::setCollision(const LyN::CollisionObject::World*) {}
void Renderer::setDynamicCollision(const LyN::MotionLibrary::World*) {}
void Renderer::setNavMesh(const LyN::Pilot::NavMeshManager*, const std::vector<Gear::Vec3>&) {}
void Renderer::pick(const Camera&, u32, u32, u32, u32) {}
void Renderer::setFire(std::vector<LyN::FIRe::Player*>) {}
void Renderer::setDisplays(std::vector<Display>) {}
void Renderer::setViewMasks(u32, u32) {}
void Renderer::setDisplayGamma(f32) {}
void Renderer::setLightItems(const std::vector<LyN::K3D::LightItem>&) {}
void Renderer::setVisualItems(const std::vector<LyN::K3D::VisualItem>&) {}
void Renderer::prepareVisualItems() {}
void Renderer::setRuntimeParticles(const std::vector<LyN::Particles::ParticleItem>&) {}
void Renderer::setTrailItems(const std::vector<LyN::K3D::TrailItem>&) {}
void Renderer::setEffectItems(const std::vector<const LyN::K3D::EffectModifier*>&) {}
void Renderer::setSpritePacks(LyN::K3D::SpritePackManager*) {}
void Renderer::setEventVideoFrames(const std::vector<LyN::Events::EventVideoFrame>&) {}
void Renderer::setBootImage(u32, f32) {}
void Renderer::setTextureProjectors(const std::vector<LyN::K3D::TextureProjector>&) {}
void Renderer::setObjectPlacements(const std::vector<LyN::K3D::ObjectPlacement>&) {}
void Renderer::setRenderParams(const LyN::K3D::RenderParamsManager::View&) {}
void Renderer::setOverlay(Overlay, std::function<void()>) {}
void Renderer::setDebugOverlay(Overlay, std::function<void()>) {}
void Renderer::setConsoleOverlay(Overlay, std::function<void()>) {}
void Renderer::advance(f32) {}

FrameStats Renderer::encode(const Platform::FrameTarget&, const Camera&) { return {}; }

FrameSubmission Renderer::takeSubmission(const Camera& camera, u32 width, u32 height) {
    FrameSubmission submission;
    submission.camera = camera;
    submission.width = width;
    submission.height = height;
    return submission;
}

FrameStats Renderer::draw(FrameSubmission&, const Platform::FrameTarget&) { return {}; }

bool Renderer::outputRead(const FrameSubmission&) const { return false; }

void Renderer::drawOffscreen(FrameSubmission&) {}

const std::string& Renderer::sectorStatus() const { return impl_->sector; }

bool Renderer::renderToPng(const Camera&, u32, u32, const std::string&, u32) { return false; }

bool Renderer::renderSequenceToPngs(const std::vector<Camera>&, u32, u32, const std::vector<std::string>&,
                                    const std::function<void(size_t)>&) {
    return false;
}

void Renderer::captureOutput(const Platform::FrameTarget&, const std::string&) {}

f64 Renderer::submitOffscreenFrame(u32, u32, const std::function<void(const Platform::FrameTarget&)>&) { return 0; }

void Renderer::finishOffscreenFrames() {}
f64 Renderer::offscreenGpuMs() const { return 0; }
void Renderer::resetOffscreenGpu() {}
void Renderer::enableDrawCounters() {}
void Renderer::resetGpuProfile() {}
Renderer::DrawCounters Renderer::drawCounters() const { return impl_->counters; }
void Renderer::resetDrawCounters() {}
Renderer::ResourceStats Renderer::resourceStats() const { return {}; }

}  // namespace Host::Render
