#pragma once

#include <memory>

#include "Input/Input.h"
#include "Render/FrameSubmission.h"
#include "Render/Renderer.h"
#include "VR/HeadAim.h"

// Headset: the game's 3D view drawn into a VR headset through OpenXR (docs/after-finishing/vr.md), in a build with
// -DZD_VR=ON and a run with ZD_VR=1. Ours, not the game's. `draw` and `stop` are the drawing
// thread's, `steer` and `heading` the game's.
namespace Host::VR {

class Headset {
public:
    // Before the renderer's device is made: Vulkan's is made as the headset's runtime asks
    static void prepare();

    // Null when ZD_VR is unset or 0. ZD_VR=preview needs no headset: both eyes from fixed poses, side by side in the window
    static std::unique_ptr<Headset> create();
    ~Headset();
    Headset(const Headset&) = delete;
    Headset& operator=(const Headset&) = delete;

    // Before a game frame: the controllers as the first pad, and the mouse move that aims the player where the head looks
    void steer(LyN::Input::Input& input, const GameLook& game, f32 dt);

    // The game direction the headset's origin looks along, for the frame handed over
    ViewHeading heading() const;

    // One frame of the headset, paced by it. With `scene` the submission's 3D view is drawn once per eye; without, the
    // headset gets an empty frame. True when the frame was drawn (the submission is used up); false leaves the frame to
    // the window (no scene, or no headset to draw for)
    bool draw(Render::Renderer& renderer, Render::FrameSubmission& submission, bool scene, ViewHeading heading,
              Render::FrameStats& stats);

    // Ends the session. On the drawing thread's side: after its last draw
    void stop();

private:
    struct Impl;
    explicit Headset(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace Host::VR
