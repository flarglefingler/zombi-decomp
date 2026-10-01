#pragma once

#include "abi/ai_model.h"
#include "core/math.h"
#include "rabbids/sound_kit_player.h"
#include "reflx/reflection.h"

// rabbids::Entity (hash 0x4C7B0298, registration 0x1025D000, constructor 0x1025AEA0, vtable
// 0x10346358; base rabbids::AIBasic): the base of the gamecode's entities, the player's actor and
// the doors among them (docs/gpe/doors.md 3). What the doors use is mirrored: its life cycle (the
// reset 0x1025CE00, the init 0x1025CAA0 with its deactivation and the entity manager's spawn, the
// start 0x1025CA20 with AfterPhysics_CB), its update (0x1025B790) and the frame's split
// (0x10251910: vt+0x48, +0x4C, +0x50), and its sound helper (+0x78). The puppet, the move
// command, the behaviours and the health aren't: rabbids::PlayableActor keeps its own (it doesn't
// derive from this class here yet). docs/player.md, The actor's behaviours.
namespace rabbids {

class Entity : public ai::Model {
public:
    // The reflected fields (0x1025D000): m_aiPuppetObject (+0x4C), m_type (+0x54),
    // m_circleSelectionScale (+0x58), m_NetPosition (+0x5C)
    Entity(const reflx::View& values, const char* className);

    // vt+0x10 (0x1025CE00)
    void zd_Reset() override;
    // vt+0x14 (0x1025CAA0)
    void zd_Init() override;
    // vt+0x18 (0x1025CA20)
    void zd_Start() override;
    // vt+0x1C (0x10251910): vt+0x48, vt+0x4C, vt+0x50 with dt
    void zd_Update(f32 dt) override;

    zd_SoundKitPlayer& sounds() { return sounds_; }

protected:
    // The frame's three parts (vt+0x48, +0x4C, +0x50; the names aren't known)
    virtual void zd_Update1(f32 dt) { (void)dt; }
    virtual void zd_Update2(f32 dt) { (void)dt; }
    virtual void zd_Update3(f32 dt) { (void)dt; }
    // 0x1025B790: the Entity's own update (its active state, 0x1025B980; the command's reset,
    // 0x10259F00; the puppet's follow check), which a class's vt+0x48 calls first
    void entityUpdate(f32 dt);
    // vt+0xC4: the apply and render rank the reset sets (the door's 0x100A09B0: 30)
    virtual i32 rank() const = 0;
    // vt+0x54 (0x1025B820): the object's apply and render (OBJ_ControlApplySet / RenderSet; the
    // puppet's vt+0x84 with them, none here). The first argument isn't read.
    void controlSet(bool apply, bool render);
    // vt+0x58 (0x1025C850): spawned at a position with a sight and a banking (vt+0x1C, vt+0x30),
    // the puppet placed (vt+0xB0, none here), vt+0x60(1) (nothing for the door), then its apply and
    // render (vt+0x54)
    void spawn(core::Vec3 position, core::Vec3 sight, core::Vec3 banking, bool apply, bool render);

    zd_SoundKitPlayer sounds_;  // +0x78

private:
    // AfterPhysics_CB (0x1025AD50 -> 0x1025B8B0 -> vt+0xC0 = 0x1025B140, with TIME's dt), hooked
    // on the world's event 1 by the start
    static void callbackAfterPhysics(ai::Model* entity);
    void afterPhysics(f32 dt);

    u32 puppetKey_ = 0;      // +0x4C m_aiPuppetObject (an object reference)
    bool active_ = false;    // +0x1A0: the object and the AI modifier apply (0x1025B980)
    i32 followMode_ = 0;     // +0x1A4 (the door's vt+0xD4, 0x1006D420: 0)
    core::Vec3 position_;    // +0x68: the position the after-physics keeps (for the AI's perception)
};

}  // namespace rabbids
