#pragma once

#include "Abi/AiModel.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Audio/sound_kit_player.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Abi/Handles.h"

// The base of the gamecode's entities (the doors and the actors), and the handle on one:
//   EntityHandle  an entity's object reference plus the entity itself: null once the object is destroyed.
//   Entity        rabbids::Entity (hash 0x4C7B0298): holds the puppet and the move command, runs the life cycle
//                 (reset, init, start), the frame's update, the active state and the follow of the puppet after
//                 the physics. The class's own slots are vt+0x10..0x1C; the others are named where they stand.
// The handle comes first on purpose: the entity uses it. This header is included by about 60 files (a hub): its
// public and protected members and their order are the DLL's layout.
// Was: entity.h, entity_handle.h (the code is in Entity.cpp).
// docs/player.md, The actor's behaviours; docs/gameplay/zombies.md 2; docs/gameplay/melee.md 5.2; docs/gpe/doors.md 3.

namespace Rabbids {

class Puppet;
class Entity;

// A handle on an entity (8 bytes: the entity's object reference, OBJ_ObjRefGet, and the entity;
// 0x10259B20 makes it, keeping it at the entity's +0x198 / +0x19C; 0x102A6CC0 resolves it): the
// entity while its object exists, null once it's destroyed. Pafs carry their sender this way and
// the hits lists their entities. docs/gameplay/melee.md 5.2.
struct EntityHandle {
    OBJRef* ref = nullptr;
    Entity* entity = nullptr;

    // 0x102A6CC0 (single player, no network replica): the entity when its object reference
    // resolves (SCR_ObjRefResolve), else null
    Entity* get() const;
    bool operator==(const EntityHandle& other) const { return ref == other.ref && entity == other.entity; }
};

// rabbids::Entity (hash 0x4C7B0298, size 0x1A8, registration 0x1025D000, constructor 0x1025AEA0,
// vtable 0x10346358; base rabbids::AIBasic): the base of the gamecode's entities, the doors
// (docs/gpe/doors.md 3) and the actors (rabbids::Actor: the player's and the zombies'). It holds its
// puppet (+0xBC) and the move command its behaviours submit (+0xC0), resolved once a frame into
// the puppet's target (vt+0x50); its life cycle (the reset 0x1025CE00, the init 0x1025CAA0 with its
// deactivation and the entity manager's spawn, the start 0x1025CA20 with AfterPhysics_CB, the
// spawn 0x1025C850), its update (0x1025B790) and the frame's split (0x10251910: vt+0x48, +0x4C,
// +0x50), the actor's follow of its puppet after the physics (0x1025B140) and its sound helper
// (+0x78). docs/player.md, The actor's behaviours; docs/gameplay/zombies.md 2.
class Entity : public ai::Model {
public:
    // The reflected fields (0x1025D000): m_aiPuppetObject (+0x4C), m_type (+0x54),
    // m_circleSelectionScale (+0x58), m_NetPosition (+0x5C)
    Entity(const reflx::View& values, const char* className);

    // 0x1025B0A0: the entity manager is told the entity is gone (0x102A6EC0), so that no spawn request
    // or ready entry of it outlives it
    ~Entity() override;

    // vt+0x10 (0x1025CE00)
    void reset() override;

    // vt+0x14 (0x1025CAA0)
    void init() override;

    // vt+0x18 (0x1025CA20)
    void start() override;

    // vt+0x1C (0x10251910): vt+0x48, vt+0x4C, vt+0x50 with dt
    void update(f32 dt) override;

    SoundKitPlayer& sounds() { return sounds_; }
    i32 type() const { return m_type; }  // +0x54 m_type (9 the zombies, 0x15 the player)

    // 0x10259B20: the entity's handle (+0x198 / +0x19C: its object's reference and itself, made the
    // first time, 0x102A7070)
    EntityHandle handle();

    // +0x1A0: the object and the AI modifier apply (0x1025B980, kept by the update)
    bool active() const { return active_; }

    // --- The puppet (+0xBC) ---
    Puppet* puppet() const { return puppet_; }

    // 0x1025C7C0: the puppet (an object's rabbids::Puppet, 0x10140E70) linked both ways: the old
    // one's actor cleared, the new one's set (0x10274B00: its ranks the actor's + 1), vt+0xC8(old)
    void puppetSet(Puppet* puppet);

    // vt+0xC8, after the puppet changed (Entity's 0x1025C2D0: its views all, vt+0xA0(0xFFFF, −1);
    // the playable actor's 0x100E12F0)
    virtual void puppetChanged(Puppet* old) {
        (void)old;
        viewportSet(kEveryView, kEveryViewMask);
    }

    // vt+0xA0 (0x100574D0): its puppet's views (the puppet's vt+0x150)
    void viewportSet(u32 value, u32 mask);

    // vt+0xAC -> vt+0x12C: the playable actor (itself for rabbids::PlayableActor, 0x100DF6B0), none
    // for the others (0x1005E910)
    virtual Entity* playableGet() { return nullptr; }

    // vt+0xAC: the actor (itself for the rabbids::Actor classes, 0x100DF6B0), none for the others
    // (0x1005E910)
    virtual Entity* actorGet() { return nullptr; }

    // vt+0x130: whether its AI may think this frame. The Entity's (0x10254310, the player's too) is
    // the game-active bit (0x10288E70: [DAT_10379E8C+0x10CC]+0x84 bit 0 without bit 4) [I] taken as
    // set, as everywhere else; a zombie's adds the cinematics' NPC lock (BunnyActor, 0x10095790).
    // Its brain and behaviours wait while it's false (0x10253CB0), and its puppet's steering keeps
    // it still with its DYN off (0x1027FB50)
    virtual bool mayThink() const { return true; }

    // --- The move command (+0xC0; Rabbids/Entity/EntityCommand.h) ---
    // 0x1025B880: a behaviour's command merged into the entity's
    void commandSubmit(const EntityCommand& command) { command_.merge(command); }

    // --- Placement ---
    // vt+0x54 (0x1025B820): the object's apply and render (OBJ_ControlApplySet / RenderSet), then
    // the puppet's vt+0x84 (Puppet::controlSet) with them. The first argument isn't read.
    void controlSet(bool apply, bool render);

    // vt+0x58 (0x1025C850): spawned at a position with a sight (the banking kept: vt+0x34, vt+0x1C,
    // vt+0x30), the puppet placed at it (vt+0xB0(1, 0, 1)), vt+0x60(1), then its apply and render
    // (vt+0x54)
    void spawn(Gear::Vec3 position, Gear::Vec3 sight, bool apply, bool render);

    // 0x1025C8C0: placed at `position`, its sight and banking set (object vt+0x1C, vt+0x30); with a
    // puppet, vt+0xB0 with `full`, `still` and `cut`; then vt+0x60 with `look`. A door places an
    // actor stuck in it this way (docs/gpe/doors.md 8.2).
    void placeAt(Gear::Vec3 position, Gear::Vec3 sight, Gear::Vec3 banking, bool full, bool still, bool look, bool cut);

    // vt+0xB0 (rabbids::Actor's 0x10255A20): the puppet placed at the entity (0x1025C910)
    virtual void puppetPlace(bool full, bool still, bool cut) { puppetAt(full, still, cut); }

    // vt+0x60: the look reset (rabbids::PlayableActor's 0x100E1670; nothing for the others,
    // 0x1019F8A0)
    virtual void lookReset(bool on) { (void)on; }

    // vt+0xA4: an enemy's puppet (rabbids::BunnyActor's 0x101A69D0: its +0xBC); none for the others
    // (0x1005E910). The weapons' pafs and the hit reactions tell the zombies by it
    virtual Puppet* enemyPuppet() const { return nullptr; }

    // vt+0xD0 (0x10201320 for every class here): a weapon of that type can hit it
    virtual bool hittableBy(i32 weaponType) const {
        (void)weaponType;
        return true;
    }

    // --- The follow (+0x1A4) ---
    // The follow mode: 0 the entity follows the puppet's move and the command steers it; 2 (the
    // player on a ladder) the entity takes the puppet's position and axes (0x1025B140) and the
    // command isn't pushed into it (0x1025B300): the behaviour places the puppet itself
    i32 followMode() const { return followMode_; }
    void followModeSet(i32 mode) { followMode_ = mode; }

    // AfterPhysics_CB (0x1025AD50 -> 0x1025B8B0 -> vt+0xC0 = 0x1025B140, the world's event 1 with
    // TIME's dt): the entity's object follows its puppet (its move, its sight and banking), then the
    // puppet's vt+0x80 (its animation's signals)
    void afterPhysics(f32 dt);
    Gear::Vec3 puppetPositionKept() const { return lastPuppetPos_; }  // +0x188

    // vt+0x98 (0x1025C000): a sound of the entity, played by its puppet (Puppet::playSound); none
    // without one.
    i32 playSound(i32 item, SoundInstanceList& list, i32 switchVariable, i32 switchValue, i32 kitRank);

    // vt+0x90 (0x1025C040): an item played by its puppet into its sound helper's own list (the
    // puppet's 0x10274F20); nothing without one
    void playItem(i32 item, i32 kitRank);

    // vt+0x9C (0x1025C060): its puppet's next item after `item` (the puppet's 0x10274DB0); nothing
    // without one
    void playAfter(i32 next, i32 nextKitRank, i32 item);

    // vt+0x94 (0x1025C020): the same on another object (the puppet's 0x10274E90)
    void playSoundAt(i32 item, SoundInstanceList& list, OBJ* at, i32 switchVariable, i32 switchValue, i32 kitRank);

    // vt+0x5C (0x100534E0): the eye, the puppet's vt+0xF0 (rabbids::PlayableActor's: its cached
    // CamProp1 position). [I] The others' aren't mirrored: the entity's position.
    virtual Gear::Vec3 eye() const { return object->posGet(); }

    // vt+0x64: the puppet's maximum speed (rabbids::PlayableActor's 0x10053A20: its vt+0xA4). [I]
    // The others' aren't mirrored: 0.
    virtual f32 maxSpeed() const { return 0.0f; }

    // vt+0x6C (0x100539F0): the puppet's speed (+0x264)
    f32 speed() const;

protected:
    // The frame's three parts (vt+0x48, +0x4C, +0x50; the names aren't known)
    virtual void update1(f32 dt) { (void)dt; }
    virtual void update2(f32 dt) { (void)dt; }
    virtual void update3(f32 dt) { (void)dt; }

    // The init of a class that makes itself an entity of another kind (rabbids::InterestPoint's, 0x102965E0)
    void typeSet(i32 type) { m_type = type; }

    // 0x1025B790: the Entity's own update (its active state, 0x1025B980; the command's reset,
    // 0x10259F00; the puppet's follow check), which a class's vt+0x48 calls first
    void entityUpdate(f32 dt);

    // 0x1025B980: active while the object and the AI modifier apply; becoming active calls vt+0xB8,
    // inactive vt+0xBC
    void activeUpdate();

    // vt+0xC4: the apply and render rank the reset sets (the door's 0x100A09B0: 30)
    virtual i32 rank() const = 0;

    // vt+0xB8 / vt+0xBC: the entity became active / inactive (0x1025B980; nothing for the doors:
    // 0x100543A0 / 0x101FFEF0; the actors' 0x102553C0 / 0x10255420; the player's 0x100E1020: its
    // stimuli)
    virtual void activated() {}
    virtual void deactivated() {}

    // vt+0xB4, its object's BeforeDestroy_CB's last step: the puppet let go and destroyed
    // (0x1025C270, the actors'; rabbids::BunnyActor's 0x10097E10 leaves the enemy manager first)
    virtual void teardown() { puppetRelease(); }

    // 0x1025C270: with a puppet, its Shape_Manager's parts let go (0x1027AF40), its stop (vt+0x68),
    // its actor cleared (0x10274B00(0)), its object destroyed (OBJ_DestroyRequest); no puppet
    void puppetRelease();

    // 0x1025C910: the puppet placed at the entity: a target block (0x100909D0) with the entity's
    // position, sight and banking (vt+0x18, +0x2C, +0x34), the speed and the cruise speed the
    // entity's vt+0x6C or 0 when `still`, placed rather than moved with `cut` (+0x51), given to the
    // puppet (vt+0xD8); its position kept (+0x188); with `full`, its category back to its default
    // (vt+0x120(vt+0x124()))
    void puppetAt(bool full, bool still, bool cut);

    // vt+0x50's 0x102531D0 -> 0x1025B300: the command resolved into the puppet's target
    void commandResolve();

    SoundKitPlayer sounds_;     // +0x78
    Puppet* puppet_ = nullptr;  // +0xBC
    EntityCommand command_;     // +0xC0
    Gear::Vec3 lastPuppetPos_;  // +0x188: the puppet's position at the last follow
    i32 followMode_ = 0;        // +0x1A4 (the door's vt+0xD4, 0x1006D420: 0)

    // 0x1025CA20's AfterPhysics_CB on the world's event 1 (0x1000B220, list 0)
    void afterPhysicsHook();

private:
    // AfterPhysics_CB, hooked on the world's event 1 by the start
    static void callbackAfterPhysics(ai::Model* entity);

    // BeforeDestroy_CB (0x1025B930), hooked by the reset on its own AI modifier with 0xEFFFF (its
    // object's deletion after OBJ_DestroyRequest): its world callbacks taken out (ai::EngineInterface
    // vt+0x58), its apply and render off (vt+0x54), vt+0xB4
    static void callbackBeforeDestroy(ai::Model* entity);

    // ApplyOff_CB (0x1025AD80 -> 0x1025B8E0), hooked by the reset on the AI modifier's apply-off event
    // (0x15FFFF): an entity that was active becomes inactive at once (vt+0xBC)
    static void callbackApplyOff(ai::Model* entity);

    // 0x1025C2F0, the init's request's callback (on the entity itself): spawned where its object is,
    // applied and rendered (vt+0x58 with 0x101)
    static void spawnCallback(ai::Model* owner, Entity* model, Entity* ready, i32 param);

    // 0x1025BB10: the puppet from m_aiPuppetObject: its object's rabbids::Puppet (0x10140E70), a copy
    // of the object (OBJ_Duplicate) when this entity is itself a copy; linked both ways
    // (0x10274B00), then vt+0xC8 with the old one
    void puppetFromTemplate();

    // After a puppet change (puppetChanged): all the puppet's views (0xFFFF), every bit of the mask (-1), 0x1025C2D0
    static constexpr u32 kEveryView = 0xFFFF;
    static constexpr u32 kEveryViewMask = 0xFFFFFFFFu;

    u32 m_aiPuppetObject = 0;  // +0x4C m_aiPuppetObject (an object reference)
    EntityHandle handle_;      // +0x198 / +0x19C
    i32 m_type = -1;           // +0x54 m_type
    bool active_ = false;      // +0x1A0: the object and the AI modifier apply (0x1025B980)
    Gear::Vec3 position_;      // +0x68: the position the after-physics keeps (for the AI's perception)
};

}  // namespace Rabbids
