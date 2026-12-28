// The renderer's public interface, which the host and the viewer call; the shipped backend is Metal (Render/Metal/).
//
// What a second backend implements: the GPU objects cross this header as handles (Render/GpuHandle.h: the device, the
// frame's FrameTarget with its command buffer and pass, the overlay's texture), and kColorFormat and kDepthFormat are
// PixelFormat words (Render/PixelFormat.h) that each backend maps to its own formats. See
// engine/src/Host/Platform/README.md, section "What a second renderer backend would have to implement".
#pragma once

#include <memory>
#include <functional>
#include <string>

#include "Gear/Math/Math.h"
#include "Render/GpuHandle.h"
#include "Render/PixelFormat.h"
#include "K3D/RenderParamsManager.h"
#include "K3D/Scene.h"
#include "K3D/EffectModifier.h"
#include "Events/EventModifier.h"
#include "Render/FrameSubmission.h"

namespace LyN::Particles {
class ParticleWorld;
struct ParticleItem;
}  // namespace LyN::Particles
namespace LyN::CollisionObject {
class World;
}
namespace LyN::MotionLibrary {
class World;
}
namespace LyN::FIRe {
class Player;
}
namespace LyN::K3D {
class EffectModifier;
struct TextureProjector;
class SpritePackManager;
}  // namespace LyN::K3D

namespace LyN::Pilot {
class NavMeshManager;
}

namespace Host::Platform {
struct FrameTarget;
}

// Renderer interface. The shipped backend is Metal (Render/Metal/Renderer.mm and the files next to
// it); the backend's own types cross this header as handles so engine code stays plain C++.
namespace Host::Render {

#ifdef ZD_VR
struct EyeView;

// Called once an eye is drawn, with its projection times its view and its depth (an id<MTLTexture>, free to write over)
using EyeDrawn = std::function<void(int eye, const Gear::Mat4& viewProjection, void* depth)>;
#endif

struct FrameStats {
    u32 drawCalls = 0;
};

// The renderer's debugging switches that it reads every frame (docs/engine.md, Debug environment
// variables): filled from their ZD_* environment variables when the renderer is made, as before,
// and changeable while it runs. The defaults draw the game's frame. The switches read when the level
// loads stay environment variables.
struct DebugSettings {
    u32 debugView = 0;  // ZD_DEBUG_VIEW: 1 precomputed only, 2 lights only, 3 albedo, 4 normals, 7 flares,
    // 8 lights per tile, 9 smog, 10 refraction perturbation
    f32 sectionCut = 1e30f;  // ZD_SECTION_Z: drop geometry above this height
    bool toneMap = false;  // ZD_TONEMAP: the old Reinhard stand-in; the PC build never draws hdr_Rendering.fx

    // What is left out of the frame
    bool noBloom = false;  // ZD_NO_BLOOM
    bool noSfx = false;  // ZD_NO_SFX=1 skips the forward SplashRabbids draws
    bool noParticles = false;  // ZD_NO_PARTICLES=1 skips the particle draws
    bool noRefraction = false;  // ZD_NO_REFRACTION=1 skips the refraction post effect
    bool noRemanence = false;  // ZD_NO_REMANENCE=1 skips the remanence post effect

    // ZD_NO_VIGNETTE_BLEND=1 draws the vignette with its new texture alone (before the cross-fade was mirrored)
    bool noVignetteBlend = false;

    // Culling and visibility (true is the game's behaviour)
    bool lightCulling = true;  // ZD_NO_LIGHT_CULL=1 clears it: every light on every pixel
    bool frustumCulling = true;  // ZD_NO_FRUSTUM_CULL=1 clears it: everything drawn
    bool sectors = true;  // ZD_NO_SECTORS=1 clears it: no sector visibility
    bool occluders = true;  // ZD_NO_OCCLUDERS=1 clears it: the sectors' occluders hide nothing
    bool viewDistances = true;  // ZD_NO_VIEW_DISTANCE=1 clears it: the items' own view distances aren't applied

    // Logging, then the debug draws
    bool logSectors = false;  // ZD_LOG_SECTORS: the camera's sectors and what it sees, when they change

    // ZD_LOG_FLARE_VOLUMES: a flare its oriented volume and the world box decide differently
    bool logFlareVolumes = false;
    std::string logItems;  // ZD_LOG_ITEMS: "1" every run-time item, or those whose object's name contains it
    f32 smogScale = 1;  // ZD_SMOG_SCALE: PS_Smog3D.f4_Params.y, which the game never sets (known-bugs.md #14)
    u32 collision = 0;  // ZD_SHOW_COLLISION: the collision objects (setCollision's), 1 depth-tested, 2 through
    bool navMesh = false;  // ZD_SHOW_NAVMESH=<layer> sets it and navLayer: the navmeshes (setNavMesh's)
    u32 navLayer = 0;
    bool navDepthTest = true;  // ZD_NAVMESH_DEPTH=0 clears it: the navmesh through everything
    bool profile = false;  // ZD_PROFILE: the passes' GPU times, a table every 120 frames
};

class Renderer {
public:
    // device: Platform::createGraphicsDevice's (Metal: id<MTLDevice>). shaderDir: the folder holding the shader
    // libraries, one per shaders/<dir>/<name>.hlsl (built with the engine).
    Renderer(DeviceHandle device, const std::string& shaderDir);
    ~Renderer();

    // Uploads the meshes, materials and textures the scene uses.
    void setScene(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets);

    // Fill the next scene's mesh, texture and material caches over loading frames, without
    // replacing the current draw lists. Returns true once all entries are ready.
    bool prepareSceneResources(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets, u64 generation);

    // The particle systems to draw (after setScene; the world must outlive the renderer's use).
    // Their quads are built from the world's current state every frame.
    void setParticles(const LyN::Particles::ParticleWorld* world, LyN::K3D::Assets& assets);

    // Debugging: the switches read every frame (DebugSettings above)
    DebugSettings& debugSettings();

    // Debugging (DebugSettings::collision, ZD_SHOW_COLLISION=1, or 2 without the depth test): the
    // collision objects drawn over every frame, tinted by what the DYN makes of each face
    // (debug.mm); their meshes are built the first frame they're drawn. The world must outlive the
    // renderer's use.
    void setCollision(const LyN::CollisionObject::World* world);

    // Live rigid/keyframed MOTION shapes, read each col_show frame; same lifetime contract.
    void setDynamicCollision(const LyN::MotionLibrary::World* world);

    // Debugging (DebugSettings::navMesh and navLayer, ZD_SHOW_NAVMESH=<layer>;
    // ZD_NAVMESH_DEPTH=0 draws through everything): the registered navmeshes of that layer drawn
    // over every frame, tinted by their triangles' flags, and `path` (a path's points) in red
    // (debug.mm); built the first frame they're drawn, and again when the layer changes. The
    // manager must outlive the renderer's use.
    void setNavMesh(const LyN::Pilot::NavMeshManager* meshes, const std::vector<Gear::Vec3>& path);

    // Debugging (ZD_PICK): every draw visible at the pixel (x, y) of the last frame rendered from
    // this camera at this size, logged (debug.mm). The caller makes sure that frame's GPU work is
    // done.
    void pick(const Camera& camera, u32 width, u32 height, u32 x, u32 y);

    // The FIRe players drawn over every frame from now on, in order, after the post chain
    // (Render/Metal/fire.mm; docs/formats/fire.md 2.4: the manager's, 0x62A6D0), or none. The
    // players must outlive the renderer's use. Without one the frame is unchanged.
    void setFire(std::vector<LyN::FIRe::Player*> players);

    // A further display entry the TV shows after view 0's (FrameSubmission.h)
    using Display = Host::Render::Display;

    // The displays drawn over every frame from now on, after view 0's HUD and 2D text, in order
    // (Render/Metal/fire.mm, str.mm), or none
    void setDisplays(std::vector<Display> displays);

    // The main view's masks from the next frame on (its CAM view's displays +0x16C / +0x170, which
    // its display entry takes, 0x614B80): the level's draws whose viewport bits (the .vii's, then
    // OBJ_SetViewportVisibility's) hold every bit of `required` and none of `excluded` (0x47D820).
    // Zero both (the default): every draw
    void setViewMasks(u32 required, u32 excluded);

    // 0x5A02B0/0x5A93D0: the PC's display gamma ramp, after the complete frame.
    void setDisplayGamma(f32 gamma);

    // The light items the run-time objects' light modifiers have registered (wor::Objects::lightItems,
    // after the objects' changes were flushed): from the next frame on, the view collects them
    // like the scene's lights, after them, with their multipliers and flags as they are (the
    // player's torch; docs/formats/lighting.md, Lights of run-time objects).
    void setLightItems(const std::vector<LyN::K3D::LightItem>& items);

    // The visual items the run-time objects' visual modifiers have registered (wor::Objects::visualItems,
    // after the objects' changes were flushed): from the next frame on, drawn like the scene's
    // instances, skinned with their palettes (the first-person body; docs/formats/visual.md,
    // Skinned meshes).
    void setVisualItems(const std::vector<LyN::K3D::VisualItem>& items);

    // Prepare the current run-time visuals' cached meshes, textures and materials before the first
    // presented play frame. The next encode still collects the draws from that frame's state.
    void prepareVisualItems();

    // The particle systems the run-time objects' PAR modifiers have registered (wor::Objects::
    // particleItems, after the frame's render update: the effects the gamecode duplicated): from
    // the next frame on, drawn like the scene's systems, after them. The systems must outlive the
    // renderer's use (until the next call).
    void setRuntimeParticles(const std::vector<LyN::Particles::ParticleItem>& items);
    void setTrailItems(const std::vector<LyN::K3D::TrailItem>& items);
    void setEffectItems(const std::vector<const LyN::K3D::EffectModifier*>& items);

    // The world's GPU sprite packs (wor::Objects::spritePacks: the shape sprite generators' rain
    // splashes), drawn in the transparency list; a drawn pack's expired sprites are dropped as the
    // pack's draw does (Render/Metal/Particles.mm). It must outlive the renderer's use; null: none.
    void setSpritePacks(LyN::K3D::SpritePackManager* packs);
    void setEventVideoFrames(const std::vector<LyN::Events::EventVideoFrame>& frames);

    // The EXE's type-2 BootSequence entry (0xBC1F10): LaunchScreen.tex over
    // black with its per-draw alpha, after the two full-screen logo videos.
    void setBootImage(u32 textureKey, f32 alpha);

    // The texture projectors (k3d::TextureProjectorManager::projectors: the impacts' marks and the
    // blood the gamecode projects): from the next frame on, painted into the G-buffer after the
    // CrackDirt decals (Render/Metal/Projectors.mm; docs/gameplay/gore.md 6.3)
    void setTextureProjectors(const std::vector<LyN::K3D::TextureProjector>& projectors);

    // The level objects the engine's world runs (wor::Objects::placements: the doors), after the
    // objects' changes were flushed: from the next frame on, the scene's draws of each take its
    // matrix (their culling spheres, the SH of a dynamic object and a LOD set's box with it), its
    // sectors, and leave out its visuals that don't render. An unchanged object changes nothing;
    // a caster that moved redraws the spot shadow maps.
    void setObjectPlacements(const std::vector<LyN::K3D::ObjectPlacement>& placements);

    // The render parameters' view (k3d::RenderParamsManager::View, the session's after its frame): from
    // the next frame on, each parameter group shows its block, cross-fading from the one before
    // (docs/formats/postprocess.md, Timed cross-fades). Without it (no session) the world modifiers
    // applied at load are the sources, as the scene gives them.
    void setRenderParams(const LyN::K3D::RenderParamsManager::View& view);

    // The host's own drawing over the finished frame, after FIRe's (the status overlay's,
    // Host/Overlay): called at the end of every frame's encode, the offscreen ones' too, with its
    // command buffer, the output texture (kColorFormat) and its size. Without one the frame is unchanged.
    //
    // `prepare` runs on the main thread when the frame is handed over (Renderer::takeSubmission, or at the start of the sync
    // path's encode), before the draw: the overlay reads the game's live state there, and its drawing, on the render
    // thread, reads only what prepare took
    using Overlay =
        std::function<void(CommandBufferHandle commandBuffer, TextureHandle texture, u32 width, u32 height)>;
    void setOverlay(Overlay overlay, std::function<void()> prepare = {});

    // A second drawing over the finished frame, after the first's (the developer features' text,
    // Host/DebugFeatures)
    void setDebugOverlay(Overlay overlay, std::function<void()> prepare = {});

    // A third drawing over the finished frame, after the second's: the developer console (ZD_CONSOLE, Host/Console), over
    // everything else; its `prepare` copies the console's lines at the hand-over like the others'
    void setConsoleOverlay(Overlay overlay, std::function<void()> prepare = {});

    // One frame of the engine clocks (the global time, the UV modifiers' clock, the SplashRabbids
    // material clocks). dt is clamped to 1/6 s like the game's TIME.
    void advance(f32 dt);

    // Encodes one frame into `target` (its pass has one kColorFormat attachment, no depth, `target.width` by
    // `target.height`); the final tone-mapped image goes there.
    FrameStats encode(const Platform::FrameTarget& target, const Camera& camera);

    // The render thread's frame (Render/RenderThread.h, docs/after-finishing/render-thread.md): takeSubmission takes what the
    // set* calls and advance() put in the pending submission, with the frame's camera and size, whole and leaves the
    // pending one empty (the main thread); draw applies it and encodes the frame (the render thread). takeSubmission
    // also makes what the draw would otherwise read of the game's live objects its own copy (the submission owns it), so
    // the draw reads nothing the next frame's update changes.
    FrameSubmission takeSubmission(const Camera& camera, u32 width, u32 height);
    FrameStats draw(FrameSubmission& submission, const Platform::FrameTarget& target);

    // Whether drawing this submission reads its output texture back (the capture's copy, a display entry's TV view image
    // copied before the view's FIRe players draw): the window's drawable must then be readable, not framebuffer-only
    // (Platform::drawFrame's `outputRead`). Asked on the render thread before the drawable is taken
    bool outputRead(const FrameSubmission& submission) const;

#ifdef ZD_VR
    // The frame's 3D view drawn once per eye of a headset, without its 2D layers (Render/Metal/EyeViews.mm); the caller
    // commits the eyes' command buffer. The view is drawn at `scale` of the eyes' size. A capture request writes the left eye
    FrameStats drawEyes(FrameSubmission& submission, const EyeView (&eyes)[2], f32 scale,
                        const Platform::FrameTarget& hud, const Platform::FrameTarget& handScreen,
                        const EyeDrawn& eyeDrawn);
#endif

    // draw into an offscreen target as the window's frame is (three in flight, no present): with `submission.capturePath`
    // the output is written to that PNG (finishOffscreenFrames waits for it)
    void drawOffscreen(FrameSubmission& submission);

    // The last frame's sectors: where the camera is and how many it sees ("" without sectors;
    // K3D/Visibility.h).
    const std::string& sectorStatus() const;

    // Renders one frame offscreen and writes it as a PNG.
    // Renders `frames` frames from the same camera (for effects that build up over frames)
    // and saves the last.
    bool renderToPng(const Camera& camera, u32 width, u32 height, const std::string& path, u32 frames = 1);

    // Renders one frame per camera, submitted back to back without waiting like the live window
    // (frames overlap on the GPU), and writes each as a PNG to paths[i].
    // beforeFrame(i), if set, runs before frame i is encoded (the viewer advances the game clocks there).
    bool renderSequenceToPngs(const std::vector<Camera>& cameras, u32 width, u32 height,
                              const std::vector<std::string>& paths,
                              const std::function<void(size_t)>& beforeFrame = {});

    // Live window: after encode, copies the target's colour attachment (the drawable, which must not
    // be framebuffer-only) into a PNG at path once the command buffer completes.
    void captureOutput(const Platform::FrameTarget& target, const std::string& path);

    // The benchmark runs (Host/App/Bench.h, tools/perf_bench.py). A frame as the window makes
    // one, into an offscreen target instead of a drawable: three in flight (the window's
    // maximumDrawableCount), so the CPU waits for the frame three back before it encodes, and no
    // present. `encode` receives the frame's target (the Viewer's render).
    // Returns the milliseconds that wait took, the CPU's idle time when the GPU is the limit.
    f64 submitOffscreenFrame(u32 width, u32 height, const std::function<void(const Platform::FrameTarget&)>& encode);

    // Waits for every frame submitted so far
    void finishOffscreenFrames();

    // The offscreen frames' mean time on the GPU since the last reset, in ms (the command buffers' own timestamps)
    f64 offscreenGpuMs() const;
    void resetOffscreenGpu();

    // Counts what the encoders were given (draws, triangles, state changes, binds), from the
    // next frame on: swizzled onto Metal's encoder classes, so the renderer's code is untouched.
    struct DrawCounters {
        u64 renderPasses = 0, computePasses = 0, blitPasses = 0;
        u64 draws = 0, triangles = 0, dispatches = 0;
        u64 pipelineStates = 0, depthStencilStates = 0, textureBinds = 0, bufferBinds = 0, bytesBinds = 0,
            samplerBinds = 0;
        u64 bufferCreates = 0, bufferCreateBytes = 0, textureCreates = 0;  // new Metal buffers and textures

        // sets of what the encoder already had in that slot (a state cache would skip them)
        u64 pipelineRedundant = 0, depthStencilRedundant = 0, textureRedundant = 0, bufferRedundant = 0;
    };

    void enableDrawCounters();

    // ZD_PROFILE's averages start over (its table then covers the measured frames only)
    void resetGpuProfile();
    DrawCounters drawCounters() const;
    void resetDrawCounters();

    // What the GPU holds for the renderer: the device's total, the caches' counts and sizes, the
    // render targets one by one
    struct ResourceStats {
        u64 deviceAllocatedBytes = 0, deviceWorkingSetBytes = 0;
        u64 textureCount = 0, textureBytes = 0;  // the game's textures (colour, raw, restored, sprites)
        u64 meshCount = 0, meshBytes = 0;  // vertex, index and blend buffers
        u64 materialCount = 0, skinnedMeshCount = 0;
        u64 targetBytes = 0;  // all the render targets
        std::vector<std::pair<std::string, u64>> targets;  // each target's name and size
    };

    ResourceStats resourceStats() const;

    // The pixel formats the interface names, which each backend maps to its own (Render/PixelFormat.h)
    static constexpr PixelFormat kColorFormat =
        PixelFormat::Bgra8Unorm;  // the window's and the offscreen frames' colour
    static constexpr PixelFormat kDepthFormat = PixelFormat::Depth32Float;  // for the renderer's own depth targets

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace Host::Render
