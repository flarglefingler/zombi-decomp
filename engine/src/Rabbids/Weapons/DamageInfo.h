#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Reflection/Reflection.h"

// DamageInfo.h: what a weapon's hit and attack are, in four groups:
//   DamageInfoBodyPart, DamageInfo   the paf (the gamecode's damage message, 0x58 bytes) and a hit's body-part
//                                    record, with the listener functions that deliver a paf
//                                    (docs/gameplay/melee.md 5.2)
//   AttackType                       (rabbids::AttackType) what one attack of a weapon does
//                                    (docs/gameplay/melee.md 2.2)
//   HitEnvironment, WeaponHit        what a weapon's hit tests find: the hits list handed to a shot
//   WeaponPafRecord                  the paf record a weapon makes from a hit (docs/gameplay/melee.md 4.4)
// Was: DamageInfo.h, attack_type.h, weapon_hits.h.

namespace Rabbids {

class Entity;

// The paf: the gamecode's damage message (0x58 bytes, constructor 0x10010500). Whoever hurts an
// object sends one to the object's rank-0 modifier (0x10010780): every listener registered for
// that modifier (the global list DAT_1035C364, records {modifier, instance, method},
// 0x100106E0) gets it at once. An actor listens on its puppet's rank-0 modifier with
// "Callback_Paf" (0x102553C0, 0x102529E0) and queues it for its next update (Rabbids/Entity/Actor.h).
// docs/gameplay/melee.md 5.2.
// A hit's body-part record (0x24 bytes, made by 0x10050600; the paf's +0x38 list): the flags
// (bit 0 set; bits 1-2 the hit body's kind, its body vt+0xC; from bit 3 the body part, the hit
// shape's vt+8), a position, the hit's normal, the surface's material and a count: 1 for the
// melee hits; for a bullet's, the order of the object along its ray (0x100576E0: 0 for the first
// object met), which its paf record keeps (+0x48).
struct DamageInfoBodyPart {
    u16 flags = 0;        // +0
    Gear::Vec3 position;  // +4
    Gear::Vec3 normal;    // +0x10
    u32 material = 0;     // +0x1C
    i32 count = 0;        // +0x20
    i32 kind() const { return (flags >> 1) & 3; }
    i32 part() const { return flags >> 3; }

    // 0x10050600's flags: 1 | kind << 1 | part << 3 (the u16 keeps the low bits)
    static u16 flagsOf(u8 kind, u8 part, bool one) {
        return u16(u16(one ? 1 : 0) | u16((u16(kind & 3) | u16(u16(part) << 2)) * 2));
    }
};

struct DamageInfo {
    MDF* target = nullptr;        // +0: the modifier it was sent to
    u32 type = 0;                    // +4: the projectile type (bits: 0x100 bullets, 0x8000 push, 0x100000 melee...)
    Gear::Vec3 dir;                  // +8: where it comes from, as a direction
    f32 damage = 0;                  // +0x14
    f32 impulse = 0;                 // +0x18
    Gear::Vec3 pos;                  // +0x1C: where it hit
    i32 weaponType = 0;              // +0x28: the sender's m_WeaponType (6 the bat, 9 the boots, -1 none)
    i32 f2C = 0;                     // +0x2C: (the player's receiver: the vomit screen instead of the hit screen)
    i32 f30 = 0;                     // +0x30: (type 0x400's object)
    EntityHandle sender;          // +0x34 (0x1025C820)
    std::vector<DamageInfoBodyPart> parts;  // +0x38
    OBJRef* f50 = nullptr;        // +0x50: an object reference (the zombie's receiver resolves it)
};

// A listener's method: its instance and the paf (the DLL's callback gets a descriptor
// {the 0x58 bytes, 0x58, the type id 0x1CA46, 0}).
using PafCallback = void (*)(ai::Model* instance, const DamageInfo& paf);

// 0x100106E0: `instance` (found through its AI modifier, ai::EngineInterface vt+0x2C) listens to
// the pafs sent to `target` with its method of that name. [I] The method is passed as a function
// (docs/deviations.md T11).
void pafListenerAdd(MDF* target, ai::Model* instance, PafCallback callback);

// Ours (co-op): the pafs sent to that listener's targets delivered to it alone, as the host does a guest's hit; false
// when it listens to nothing (docs/after-finishing/coop.md 12, C5)
bool pafDeliverTo(ai::Model* instance, const DamageInfo& paf);

// 0x10010840: that listener's record taken out
void pafListenerRemove(MDF* target, ai::Model* instance, PafCallback callback);

// The library's start (0x1000ED60's end): the list registered with the engine's users for events
// 0x8000004 (LyNUserManagerInterface vt+0xC), so a modifier's destruction drops the records that
// name it (event 0x8000000: 0x10010BD0) and the world's reinit (event 4, 0x10010BC0) empties
// the list (docs/deviations.md T94)
void pafListenersRegister();

// [tools] How many records name this listener (the headless mine rows; a record added twice by a
// reset the list wasn't emptied before shows as 2)
size_t pafListenerCount(MDF* target, ai::Model* instance, PafCallback callback);

// 0x10010780: a paf built (0x10010500, which appends `part` to its records) and handed to every
// listener of `target`, in the order they registered.
void pafMessageSend(MDF* target, u32 type, Gear::Vec3 dir, f32 damage, f32 impulse, Entity* sender, Gear::Vec3 pos,
                    i32 weaponType, i32 field2C, i32 field30, const DamageInfoBodyPart& part, OBJRef* objectRef);

// Tools: every paf sent, as it was sent (the headless mode prints them), since the last take
std::vector<DamageInfo> pafsTake();

// rabbids::AttackType (a struct field of the weapons: Weapon_Entity's m_Attack_Primary at +0x1B0,
// Weapon_Entity_HandToHand's m_Attack_Push at +0x6F8; registration 0x1004D5C0, 0x48 bytes): what one
// attack does. A shot takes the weapon's attack of its index (vt+0x110) into +0x570. docs/gameplay/
// melee.md 2.2.
struct AttackType {
    AttackType() = default;
    explicit AttackType(const reflx::View& values);

    // 0x1004D570 (the weapon's init, once: +0x44): the copies of the firing speed (+0x34), the timer
    // (+0x38) and the damage (+0x3C), which the perks' pass puts back without the perks (0x10054F80),
    // and the critical's bonus (+0x40, the weapon's criticalBonus_) 0
    void copiesKeep() {
        if (copied) return;
        firingAnimationSpeedCopy = firingAnimationSpeed;
        damageNormalCopy = damageNormal;
        shootAnimTimerBeforeSkipCopy = shootAnimTimerBeforeSkip;
        copied = true;
    }

    // +0 m_ShootAnimTimer_BeforeSkip (< 0: the shot lasts the weapon puppet's action)
    f32 shootAnimTimerBeforeSkip = 0;
    f32 shootAnimTimerBeforeSkipWithPerk = 0;  // +4 m_ShootAnimTimer_BeforeSkip_WithPerk
    f32 firingAnimationSpeed = 0;      // +8 m_Firing_AnimationSpeed (the shot's speed with the firing speed perk)
    f32 reloadingDuration = 0;         // +0xC m_Reloading_Duration (the reload's start and its state 0xE write it)
    f32 reloadingAnimationSpeed = 1;   // +0x10 m_Reloading_AnimationSpeed (the reload's start writes it)
    f32 chargingDuration = 0;          // +0x14 m_Charging_Duration
    bool shootIsContinue = false;      // +0x18 m_ShootIsContinue
    MathCurve* damageCoefByDistance = nullptr;  // +0x1C m_Damage_CoefByDistance (a curve reference, 8 bytes)
    f32 damageNormal = 0;             // +0x24 m_Damage_Normal (the perks' pass writes it)
    f32 damageNormalPerk = 0;          // +0x28 m_Damage_Normal_Perk
    f32 penetrationReduction = 0;      // +0x2C m_Damage_PenetrationPercentReductionAfterFirst
    f32 physicsImpulse = 0;            // +0x30 m_PhysicsImpulse
    f32 firingAnimationSpeedCopy = 0;  // +0x34 (0x1004D570)
    f32 shootAnimTimerBeforeSkipCopy = 0;  // +0x38
    f32 damageNormalCopy = 0;          // +0x3C
    bool copied = false;               // +0x44
};

// What a weapon's hit tests find (docs/gameplay/melee.md 4.4): the hits list the behaviours and
// the weapon controller hand to a shot (the behaviours' +0xC, 0x28-byte entries), and the weapon's
// paf records made from it (+0x580, 0x50-byte entries, 0x100508F0). Their classes aren't
// reflected: the names are ours.
// An environment hit (0x20 bytes, 0x10050700 -> 0x1005A450, a hit's +0x1C list): the surface's
// material (0xFF for a bullet's miss), where, the normal, and its order: how many objects a
// bullet's ray met before it (0x100576E0; 1 for a miss and for the melee hits)
struct HitEnvironment {
    u8 material = 0;      // +0
    Gear::Vec3 position;  // +4
    Gear::Vec3 normal;    // +0x10
    i32 order = 0;        // +0x1C
};

// A hit (0x28 bytes, 0x1004EF00): the entity hit (its handle, 0x1025C750; the null handle for the
// environment), its body parts (0x10050600) and the environment's records
struct WeaponHit {
    EntityHandle entity;                      // +0
    std::vector<DamageInfoBodyPart> parts;           // +8: +0xC the array, +0x10 the count
    std::vector<HitEnvironment> environment;  // +0x18: +0x1C the array, +0x20 the count
};

using WeaponHits = std::vector<WeaponHit>;

// 0x1001AF10, else 0x10140E70's +0xBC: the entity a hit's object is, or whose puppet it is
// (WeaponEntityShots.cpp)
Entity* hitEntity(OBJ* object);

// A paf record (0x50 bytes, 0x1004ED10): the entity (resolved; none for the environment), the
// material (an environment's, its byte sign-extended: −1 for a bullet's miss; a body part's), the
// body part, where (the body part's position plus its offset, 0x1025C0A0, or the environment's),
// how far from the weapon's object, the normal, the order (+0x48: the environment's +0x1C, the
// body part's +0x20: how many objects a bullet's ray met before it) and, for a body part, its
// entity's object's reference (+0x4C, the object's vt+0x14), which a bullet's impact needs
struct WeaponPafRecord {
    Entity* entity = nullptr;  // +0
    DamageInfoBodyPart part;       // +8
    Gear::Vec3 position;       // +0x2C
    f32 distance = 0;          // +0x38
    Gear::Vec3 normal;         // +0x3C
    u32 material = 0;          // +4
    i32 order = 0;             // +0x48
    OBJRef* objectRef = nullptr;  // +0x4C
};

}  // namespace Rabbids
