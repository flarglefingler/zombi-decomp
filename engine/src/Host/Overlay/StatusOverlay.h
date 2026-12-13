#pragma once

#include "Overlay/NameTagPlace.h"

#include "Abi/Coop.h"
#include "Render/FrameSubmission.h"
#include <functional>
#include <string>
#include <vector>

#include "Gear/Types.h"
#include "Overlay/TextRenderer.h"
#include "Render/GpuHandle.h"

namespace LyN::BigFile {
class Library;
}
namespace Host::Render {
class Renderer;
struct Camera;
}  // namespace Host::Render
namespace Host::Tools {
class PlayerSession;
}

// The status overlay (docs/engine.md, The status overlay): a few plain lines of text on a flat
// translucent dark box in the window's top left corner, for bug-report screenshots. It is ours, not
// the game's (the retail game has none), and it is off unless ZD_OVERLAY is set (to anything but
// 0 or an empty text). It shows the build, the frame rate, the level, and in play the player's
// feet, yaw and pitch, behaviour, health, stamina, weapon and clip, the zombies and the game time;
// flying, the free camera and the viewer's status. The values come through what the play session
// already exposes (`PlayerState`, `ZombieState` from the tools' interface, the puppet's
// matrix, the engine's objects' names and TIME), never the gamecode's internals.
namespace Host::Overlay {

// What ZOMBI hands the overlay once the level is loaded
struct Source {
    const LyN::BigFile::Library* library = nullptr;
    Host::Tools::PlayerSession* player = nullptr;  // the play session; null without the gamecode library

    // The view the frame renders (the free camera, or the player's) and whether it's the player's
    std::function<Host::Render::Camera&()> camera;
    std::function<bool()> playing;

    // The viewer's status line: while flying, the camera as --camera takes it, the draws, the
    // camera's sector and the sound areas. Set once the viewer exists (setViewer).
    std::function<const char*()> status;

    // Ours (co-op): the session whose name tags are drawn over the frame (nothing else of the overlay with it off)
    std::function<const coop::Session*()> coop;
};

class StatusOverlay {
public:
    StatusOverlay();

    // Whether ZD_OVERLAY asked for it
    bool on() const { return on_; }

    // Once the level is loaded: what it reads, the level's name (--wog's level state, or --map's
    // text) and, when on, the renderer's drawing hook (render::Renderer::setOverlay)
    void attach(Host::Render::Renderer& renderer, Source source, std::string level);

    // An in-process area change: the new level state's name
    void setLevel(std::string level);
    void setViewer(std::function<Host::Render::Camera&()> camera, std::function<bool()> playing,
                   std::function<const char*()> status) {
        source_.camera = std::move(camera);
        source_.playing = std::move(playing);
        source_.status = std::move(status);
    }

    // Every live frame: the real frame time, for the frame rate
    void frame(f32 dt);

    // The lines as they are now, the build first
    std::vector<std::string> lines();

private:
    void refreshZombies();
    void prepare();  // the lines of the frame (the main thread, at the hand-over)
    void draw(Render::CommandBufferHandle commandBuffer, Render::TextureHandle texture, u32 width,
              u32 height);  // paints them (the render thread)
    void nameTagsDraw(u32 width, u32 height, f32 scale);
    std::vector<std::string> drawLines_;
    struct DrawTag {
        Gear::Vec3 position;
        std::string text;
        f32 alpha = 1.0f;
    };
    std::vector<DrawTag> drawTags_;  // the name tags of the frame, in the world
    void chatDraw(u32 width, u32 height, f32 scale);
    struct DrawChat {
        std::string text;
        f32 alpha = 1.0f;
        bool system = false;
    };
    std::vector<DrawChat> drawChat_;  // the co-op chat's lines of the frame, oldest first
    std::string drawChatLine_;  // the chat's line being typed
    bool drawChatTyping_ = false;
    TagView drawView_;  // the view the frame renders: the window's (the player's) or the free camera's
    f32 drawScale_ = 1;  // the window's pixels per point, taken by prepare()

    // State: whether ZD_OVERLAY asked for it, what the lines read, the frame rate and the zombie line
    bool on_ = false;
    Source source_;
    std::string level_;
    f32 frameMs_ = 0;  // smoothed
    bool measured_ = false;
    f32 zombiesAge_ = 1e9f;  // four times a second: the list holds every spawner
    std::string zombieLine_;
    TextRenderer text_{true};
};

}  // namespace Host::Overlay
