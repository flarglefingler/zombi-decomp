#pragma once

#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "reflx/reflection.h"
#include "big/archive.h"
#include "core/math.h"
#include "rabbids/cam_playable_actor_camera.h"
#include "rabbids/curves.h"
#include "rabbids/human_puppet_fps.h"
#include "rabbids/playable_actor.h"

namespace cob {
class World;
}

// rabbids::PlayerManager (Mng_Player.reflx, in _kit_fixe): the key bindings and the player's
// model objects. It spawns the player (0x102D93A0: the actor PC_Actor.obj, the camera
// CineCAM_mesh.obj, the first-person puppet) and runs its frame. docs/player.md.
namespace rabbids {

// Action ids (the key table's values; docs/player.md, PC controls).
namespace action {
constexpr u32 Run = 2, Scope = 5, Aim = 7, InteractSecondary = 8, InteractPrimary = 10, Reload = 20,
              Scanner = 24, Inventory = 25, Forward = 26, Back = 27, Left = 28, Right = 29, Torch = 31,
              UTurn = 32;
constexpr u32 kCount = 64;  // gameplay actions are below this; 0x100+ are the menus'
}  // namespace action

// The option defaults (0x1018E490).
struct Options {
    int mouseSensitivity = 50;  // 5..100 in steps of 5
    int padSensitivity = 50;
    int fov = 60;               // degrees, vertical; the menu offers 40..60
    bool invertY = false;
    bool easy = false;          // the Easy difficulty's stamina values

    // 0x1018E8F0: 1.5 · 1.235^((S + 50) / 5), integer division
    f32 mouseMul() const { return f32(std::pow(double(1.235f), double((mouseSensitivity + 50) / 5))) * 1.5f; }
    // (pad sensitivity - 50) · 0.012 + 1 (0x100EFA70)
    f32 padSensitivityCoef() const { return f32((double(padSensitivity) - 50.0) * 0.012 + 1.0); }
};

// What the platform gives each frame.
struct RawInput {
    std::array<bool, 256> vk{};  // Windows virtual-key states (the game reads keys by VK)
    u32 mouseButtons = 0;        // bit 0 left, 1 right, 2 middle, 3 and 4 the side buttons
    f32 mouseX = 0, mouseY = 0;  // IO_MouseMove: counts since the last frame, x right, y down
};

class PlayerManager {
public:
    // Loads Mng_Player (the bindings, the model objects) and the player's classes' values:
    // PC_Actor.reflx, the live puppet reached through the characters manager's fixed part
    // (Puppet_HM_First($38D)_1.reflx and its DYN), CineCAM_mesh.reflx, the survivor's skeleton.
    // Throws core::LoadError.
    explicit PlayerManager(const big::Library& library);

    // The spawn's place: the object named `name` among the worlds' objects (Player_Start_LD for
    // the Safe House room; docs/player.md, Spawn). Its world matrix, or nullopt.
    static std::optional<core::Mat4> findStart(const big::Library& library, const std::vector<u32>& worldKeys,
                                               std::string_view name);
    // Spawns the player with its feet at the matrix's position, facing its sight (Y).
    void spawn(const core::Mat4& start);
    // Viewer tool, not game behaviour: moves the spawned player to the matrix like spawn() and
    // stops its DYN (no fall speed carried over).
    void teleport(const core::Mat4& to);
    bool spawned() const { return spawned_; }

    // One frame, with TIME's dt (clamped to 1/6 s by the caller): the actor, the puppet (its DYN,
    // which collides with `world`, null for none; its AI; its action kit's callback), the camera.
    void update(f32 dt, const RawInput& in, const cob::World* world);

    // The actions' states from the last update (the keyboard table, m_PadMapping_KeyboardMouse).
    bool held(u32 action) const { return action < action::kCount && held_[action]; }
    bool pressed(u32 action) const { return held(action) && !wasHeld_[action]; }

    // The view: the camera's matrix (columns X right, Y the view, Z up; the eye) and its
    // vertical field of view (rad).
    const core::Mat4& cameraMatrix() const { return camera_->matrix(); }
    f32 fovY() const { return camera_->focal(options.fov); }

    const PlayableActor& actor() const { return *actor_; }
    const HumanPuppetFPS& puppet() const { return *puppet_; }
    const CAM_PlayableActorCamera& camera() const { return *camera_; }

    Options options;

private:
    void readActions(const RawInput& in);

    Curves curves_;
    std::vector<std::vector<u32>> bindings_;  // per key slot, the actions it drives
    std::array<bool, action::kCount> held_{}, wasHeld_{};
    std::unique_ptr<PlayableActor> actor_;
    std::unique_ptr<HumanPuppetFPS> puppet_;
    std::unique_ptr<CAM_PlayableActorCamera> camera_;
    bool spawned_ = false;
};

}  // namespace rabbids
