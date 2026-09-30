#pragma once

#include <array>
#include <cmath>
#include <vector>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "core/math.h"
#include "rabbids/playable_actor.h"
#include "reflx/reflection.h"

// rabbids::PlayerManager (Mng_Player.obj's AI, in the kit world _kit_fixe; registration
// 0x102DE340, size 0x11F0): the key bindings and the player's model objects. It makes the player
// (0x102D93A0's chain: the actor PC_Actor.obj, the camera CineCAM_mesh.obj, the first-person
// puppet) and places it; the controller reads the input through its bindings. docs/player.md.
namespace rabbids {

class HumanPuppetFPS;
class CAM_PlayableActorCamera;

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

class PlayerManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::PlayerManager";

    // Mng_Player's values: the bindings and the model objects.
    explicit PlayerManager(const reflx::View& manager);
    ~PlayerManager() override;
    void zd_Init() override;

    // [I] How the gamecode reaches the manager isn't traced: the one in the world.
    static PlayerManager* instance();

    // The player's objects, the part of the spawn (0x102D93A0 -> 0x102DC1D0, 0x100E2BD0) that
    // makes them: the actor and the camera copied from their models (OBJ_Duplicate), the camera
    // following the actor, and the first-person puppet (0x102BC930) on the actor. False (logged)
    // when something is missing.
    bool createPlayer();
    // Spawns the player with its feet at the matrix's position, facing its sight (Y).
    void spawn(const core::Mat4& start);
    // Viewer tool, not game behaviour: moves the spawned player to the matrix like spawn() and
    // stops its DYN (no fall speed carried over).
    void teleport(const core::Mat4& to);
    bool spawned() const { return spawned_; }

    // The controller's input this frame: the actions through the keyboard table
    // (m_PadMapping_KeyboardMouse; IO_KeyboardKeyPressed / IO_MouseButtonPressed), keys to stick,
    // the mouse (IO_MouseMove) with the options.
    ControlInput controlInput();
    // The actions' states from the last controlInput().
    bool held(u32 action) const { return action < action::kCount && held_[action]; }
    bool pressed(u32 action) const { return held(action) && !wasHeld_[action]; }

    PlayableActor* actor() const { return actor_; }
    HumanPuppetFPS* puppet() const { return puppet_; }
    CAM_PlayableActorCamera* camera() const { return camera_; }

    Options options;

private:
    void readActions();

    std::vector<std::vector<u32>> bindings_;  // per key slot, the actions it drives
    std::array<bool, action::kCount> held_{}, wasHeld_{};
    u32 actorModel_ = 0, cameraModel_ = 0;    // m_KeyPlayableModelObject, m_KeyCameraModelObject
    PlayableActor* actor_ = nullptr;
    HumanPuppetFPS* puppet_ = nullptr;
    CAM_PlayableActorCamera* camera_ = nullptr;
    bool spawned_ = false;
};

}  // namespace rabbids
