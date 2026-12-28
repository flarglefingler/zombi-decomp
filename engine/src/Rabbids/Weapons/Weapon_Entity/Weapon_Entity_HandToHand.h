#pragma once

#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

namespace physics {
class CastHit;
}

// rabbids::Weapon_Entity_HandToHand (hash 0x8DC4D4DC, size 0x798, registration 0x10068670,
// constructor 0x10065740, vtable 0x10321068; base rabbids::Weapon_Entity): a melee weapon (the
// cricket bat WPN_BaseballBat_Entity; the shovel, the nailed bat) or the player's "front kick"
// (WPN_Boots01_Entity: the push's). Its shots' hits are swept, each shooting update: the primary
// attack's by a capsule along the weapon puppet's bone (0x10066970), the push's (attack 1,
// m_Attack_Push) by a capsule from its zone (0x100676F0); its pafs (0x10065AF0) mark a zombie's
// head and roll a critical by distance. docs/gameplay/melee.md 2–5.
namespace Rabbids {

class Weapon_Entity_HandToHand final : public Weapon_Entity {
public:
    static constexpr const char* kClassName = "rabbids::Weapon_Entity_HandToHand";

    explicit Weapon_Entity_HandToHand(const reflx::View& values);

    // vt+0x14 (0x100683F0): the Weapon_Entity's init; its zone (+0x740, OBJ_MDFGet class 0x13,
    // applied); the capsule's last matrix (+0x744..+0x780) the identity, not valid (+0x784 = 0); one
    // miss and one wall allowed (+0x785, +0x786); the visual variant (+0x78C: m_WeaponType 6's
    // 0x102DC9D0(1), [I] an online unlock: 0) the only one of the weapon puppet's visuals rendered
    void init() override;

    // vt+0x14C (0x10065A90): +0x56C, event 7, and +0x790 the owner
    void armedBy(Entity* owner) override;

    // vt+0x150 (0x10065AC0): event 8, no owner (+0x56C, +0x790)
    void disarmed() override;

    // vt+0x12C (0x10068360): held: the entity's object joins the holder's actor's object
    // (OBJ_RejoinAndOrient) and follows it (OBJ_HieSetFather), follow mode 3 (2 without an actor);
    // let go: OBJ_HieResetFather and vt+0xD4
    void attachTo(Puppet* holder) override;

    // vt+0x110 (0x10065EE0): attack 1 is m_Attack_Push (+0x6F8)
    const AttackType& attack(i32 index) const override;

    // vt+0x118 (0x10065F00): attack 0's action for the holder: 40 (Strike_Loose), or 55 (the
    // downward strike) when the holder looks down (pitch < −0.5) at a zombie on the ground in the
    // zone (ZDE_OverlapSnPBvBvGetAllObj with the filters 0x10000 / 0x90001 / 0xA0000, 5 at most: a
    // rabbids::BunnyPuppet, 0x1002DCE0, not in category 0); −1 for the other attacks. (vt+0x134,
    // 0x10065A80, is false: the random 55 / 57 / 59 branch is dead.)
    i32 shootAction(i32 index) override;

    // vt+0x11C (0x10068270): the swing's speed: actions 40 / 41 with m_Strain_AnimSpeedRatioCurve[0],
    // 55 / 56 with [1]: (F(strain) × (C(ratio) − 1)) + 1, F the stamina factor curve (else strain
    // itself); −1 for the others
    f32 actionSpeed(i32 action, f32 ratio, f32 strain) override;

    // vt+0x120 (0x100DF6B0): itself
    Weapon_Entity* handToHand() override { return this; }

    // vt+0x144 (0x10066100): the hits at the press. [I] Not mirrored: neither the bat nor the push
    // computes its pafs at the press (m_ComputePafOnShoot 0)
    void pressHits(i32 index, WeaponHits& hits) override { (void)index, (void)hits; }

    // vt+0x134 (0x10065A80): false (a swing never chains)
    bool chainReady() const override { return false; }

    // vt+0x148 (0x100676D0): the primary attack's capsule along the bat (0x10066970), the push's
    // capsule from the zone (0x100676F0)
    bool shotHits(WeaponHits& hits) override;

    // vt+0x10C (0x10065AF0)
    bool pafSend(const WeaponPafRecord& record) override;

    // Tools: the capsule of the last sweep (its axis, radius, half-length, centre, direction and
    // length) and the swing's counters
    struct Sweep {
        bool valid = false;
        Gear::Vec3 axis, centre, direction;
        f32 radius = 0, halfLength = 0, length = 0;
        i32 hits = 0;
    };

    const Sweep& lastSweep() const { return lastSweep_; }
#ifdef ZD_VR
    // A swing of the player's own hand: the bat's places, swept in order at the shot's next update
    void handPathStart() { handPath_.clear(); }
    void handPathAdd(const Gear::Mat4& place) { handPath_.push_back(place); }
    bool handPathWaits() const { return handPath_.size() > 1; }
#endif
    u32 entitiesThisShot() const { return entitiesThisShot_; }  // +0x788

protected:
    // vt+0x48 (0x10065990): the Weapon_Entity's (0x100502C0), then the visual variant when the
    // unlock changed (0x102DCA30(1): [I] never)
    void update1(f32 dt) override {
        lastSweep_.valid = false;  // (the tools': the sweep of this frame's shooting update)
        Weapon_Entity::update1(dt);
    }

    // vt+0xE4 (0x100660D0): the Weapon_Entity's (0x10055620), one miss and one wall allowed (+0x785,
    // +0x786), no entity hit (+0x788)
    void shootingEnter(f32 dt) override;

    // vt+0x140 (0x10065E40): the target stays hostile only within 2 m of the holder
    void crosshairHostileSet(bool hostile) override;

private:
    // 0x10066970, 0x100676F0
    bool capsuleHits(WeaponHits& hits);
    bool pushHits(WeaponHits& hits);
#ifdef ZD_VR
    bool handPathHits(WeaponHits& hits);
    std::vector<Gear::Mat4> handPath_;
#endif

    // The steps of capsuleHits (0x10066970): the capsule the bone's turn sweeps since the last matrix (false when it
    // did not turn; `tangent` the swing's tangent, the walls' impulse direction), then the cast and its hits
    // (a crow or rat, a wall once, two entities at most)
    bool swingCapsule(const Gear::Mat4& matrix, Sweep& capsule, Gear::Vec3& tangent) const;
    bool sweepSwing(WeaponHits& hits, const Sweep& capsuleFrame, Gear::Vec3 tangent);
    void wallImpulse(WeaponHits& hits, const physics::CastHit& cast, u32 material, Gear::Vec3 tangent);
    bool swingEntityHit(WeaponHits& hits, const physics::CastHit& cast, Entity& entity, u8 kind, u8 part, u32 material);

    // 0x100673F2..0x100674AC: the capsule's hit on a crow or rat (a GPE_Raven object, no entity): the
    // paf of type 0 and 100 damage sent to it at once
    void animalHit(OBJ* animal, const physics::CastHit& hit);

    // The line of sight from an entity to the holder (the capsule's, 0x10066970; the push's,
    // 0x100676F0): a ray of world 0 (one hit, the mask's low word `mask`) ignoring the weapon
    // puppet, the holder's puppet and the entity's puppet; clear when it hits nothing
    bool lineOfSight(Gear::Vec3 from, Gear::Vec3 to, Entity& entity, u32 mask) const;

    // The reflected fields (0x10068670)
    i32 m_Paf_MaxTargets = 0;          // +0x6C0 m_Paf_MaxTargets (the sphere sweep's)
    f32 m_Effect_PafImpulse = 0;       // +0x6C4 m_Effect_PafImpulse
    f32 m_CapsuleCast_Radius = 0;          // +0x6D8 m_CapsuleCast_Radius
    f32 m_CapsuleCast_Length = 0;          // +0x6DC m_CapsuleCast_Length
    MathCurve* m_Strain_AnimSpeedRatioCurve[2] = {};  // +0x6E0 m_Strain_AnimSpeedRatioCurve
    MathCurve* m_Strain_AnimStaminaFactorCurve = nullptr;  // +0x6F0 m_Strain_AnimStaminaFactorCurve
    AttackType m_Attack_Push;          // +0x6F8 m_Attack_Push

    // State
    MDF* zone_ = nullptr;         // +0x740: the zone (class 0x13)
    Gear::Mat4 lastMatrix_ = Gear::Mat4::identity();  // +0x744: the weapon puppet's matrix at the last sweep
    bool lastValid_ = false;         // +0x784
    bool missAllowed_ = true;        // +0x785: one miss's effect a shot
    bool wallAllowed_ = true;        // +0x786: one wall hit a shot
    u32 entitiesThisShot_ = 0;       // +0x788 (at most 2 a swing)
    i32 variant_ = 0;                // +0x78C
    Entity* holder_ = nullptr;       // +0x790
    Sweep lastSweep_;
};

}  // namespace Rabbids
