#pragma once

#include <vector>

#include "Abi/Inspection.h"
#include "Rabbids/Weapons/Projectiles/Effect_Base.h"
#include "Rabbids/Audio/SoundPlayers.h"

// rabbids::Effect_Explosion (hash 0xAFDED677, size 0x298, registration 0x10042610, constructor
// 0x1003E600, vtable 0x1031E480; base rabbids::Effect_Zone): a zone effect by
// m_Explosion_ZoneEffect_Type: 1 an explosion (the explosive zombie's), 2 a lasting
// zone (the spitter's puddle and molotov's fire), its persistent effects (m_ListSfxZonePersistante) snapped to the
// ground, its sounds (the kit's items 3 / 4 close or far, 5 the loop, 6 on the player in reach),
// and its pafs to what it overlaps: by the horizontal distance through the curves, the player's
// (+0xE8) or the zombies' (+0xE0), each object at most every m_ExploDuration_TimerEachPaf, behind
// no blocking surface. docs/gameplay/zombie_types.md 5.3, 6.3.
namespace Rabbids {

class Effect_Explosion final : public Effect_Zone {
public:
    static constexpr const char* kClassName = "rabbids::Effect_Explosion";

    explicit Effect_Explosion(const reflx::View& values);

    // vt+0x10 (0x100423A0)
    void reset() override;

    // vt+0x7C (0x100414A0): +0x214 = m_Explosion_WaitBeforeExplode; positive, waiting (+0x218,
    // +0x21C 0) and event 6 queued (the wait, 7); else event 7 (8, at once)
    void effectStart() override;

    // vt+0x80 (0x10043320): event 8 queued (the end)
    void finish();

    // Ours (co-op, docs/after-finishing/coop.md 12.23): the host's explosion started on a guest (CoopLink::explosionSend); false when the
    // model is not loaded here or is not an Effect_Explosion
    static bool coopReplay(u32 model, const Gear::Mat4& matrix, const Gear::Vec3& offset, const Gear::Vec3& at,
                           const Gear::Vec3& normal, i32 weaponType);

    // Tools only (ZOMBI --headless --explosions)
    void stateGet(ExplosionState* out) const;

private:
    // vt+0x4C (0x1003EDC0): the timers (0x100414F0), then the zone's tick
    void tick(f32 dt) override;

    // 0x100414F0: the persistent duration (+0x168) counted while started (+0x164); while the
    // paf timer runs (+0x170) each object's cool-down (+0x19C) counted and dropped past
    // m_ExploDuration_TimerEachPaf, and that timer's own (+0x174)
    void timersUpdate(f32 dt);

    // vt+0x54 (0x100413E0): not from an explosive zombie, the water test (0x10040A00); the base's
    // effects (0x1003BBE0); on water (and not weapon types 0x52 / 0x55), the base effect's copy
    // moved to the surface + 0.025 up
    void effectsMake() override;

    // 0x10040A00: two rays in query context 2, from 15 m above down 30 m (mask 0x40000) and from
    // 0.25 m above down 0.5 m (mask 1), the projectile left out: a water surface (sound id 0x12,
    // 0x13, 0x14) the first finds, not under what the second finds, puts the effect on the water
    // (+0x254, the surface +0x258) with a water splash for its base effect (0x4B9000AC on 0x14,
    // else 0x4BD038BC)
    void waterTest();

    // The states: the molotov's falling fire, the spreading zone, its end.
    void state7Enter() override;         // 0x1003FE70
    void state7Update(f32 dt) override;  // 0x1003F000
    void state8Enter() override;         // vt+0x6C (0x1003F3A0)
    void state8Update(f32 dt) override;  // vt+0x70 (0x1003EE70)
    void state9Enter() override;         // vt+0x74 (0x1003F220)
    void state9Update(f32 dt) override;  // vt+0x78 (0x1003EDF0)

    // 0x10040E50: the base effect's copy and each persistent copy snapped to the ground: a ray from
    // 0.1 m above down 5 m each (query context 2, the default mask without 0x6000, one hit) whose
    // hit on a static body moves the copy there and turns its Z to the hit's normal (vt+0x38; the
    // base's to up on water)
    void groundSnap();
    void physicsImpulse();  // 0x100407A0, the world-0 sphere overlap (at most 16 shapes)

    // 0x10041610: the pafs to the objects the zone overlaps (ZDE_OverlapSnPBvBvGetAllObj, through
    // the filters 0x10001 / 0x13 and 0x90001 / 0xD, at most 16) not cooling down and in sight
    // (0x801, 4 hits from the zone + 0.5 up to their centre: a static or keyframed body whose game
    // material has a penetrating coefficient blocks), each with the damage of its curve at the
    // horizontal distance; a paf (and the cool-down) only for a positive damage (the curve's, before
    // m_EffectsType's bonuses); then the first pass's shake queue
    void pafPass();

    // The reflected fields (0x10042610)
    u32 m_VFX_Falling = 0;                        // +0x130 m_VFX_Falling
    u32 m_VFX_ExploGlasse = 0;                    // +0x138 m_VFX_ExploGlasse
    f32 m_Explosion_WaitBeforeExplode = 0;        // +0x140 m_Explosion_WaitBeforeExplode
    bool m_Explosion_FromGPE = false;             // +0x144 m_Explosion_FromGPE
    bool m_Explosion_FromSpitter = false;         // +0x145 m_Explosion_FromSpitter
    bool m_Explosion_FromExposiveZombie = false;  // +0x146 m_Explosion_FromExposiveZombie
    i32 m_GenerateAoEPhysic = 0;                  // +0x148 m_GenerateAoEPhysic
    f32 m_ForceImpulsionMaximum = 0;              // +0x14C m_ForceImpulsionMaximum
    f32 m_RadiusImpulsionMax = 0;                 // +0x150 m_RadiusImpulsionMax
    i32 m_Explosion_Detection = 0;                // +0x154 m_Explosion_Detection
    i32 m_Explosion_ZoneEffect_Type = 0;          // +0x158 m_Explosion_ZoneEffect_Type
    f32 m_Explosion_SpeedDeployement = 0;         // +0x15C m_Explosion_SpeedDeployement

    // rabbids::EffectZone_Timer {m_EffectZone_Duration, m_EffectZone_Start, m_EffectZone_CurrentTimer}
    struct Timer {
        f32 duration = 0;
        bool start = false;
        f32 current = 0;
    };

    Timer m_ExploDuration_PersistantDuration;  // +0x160 m_ExploDuration_PersistantDuration
    Timer m_ExploDuration_TimerEachPaf;        // +0x16C m_ExploDuration_TimerEachPaf

    // rabbids::SfxZonePersistante (0x18 bytes)
    struct Persistant {
        Gear::Vec3 offset;      // m_Offset
        bool oriented = false;  // m_OrientionZObject
        u32 sfx = 0;            // m_Sfx
    };

    std::vector<Persistant> m_ListSfxZonePersistante;  // +0x178 m_ListSfxZonePersistante

    struct ShakeCam {
        f32 radius;
        i32 action;
    };

    std::vector<ShakeCam> m_ShakeCams;  // +0x188 m_ShakeCams

    // State
    struct Cooling {
        OBJ* object = nullptr;  // its reference
        f32 time = 0;
    };

    std::vector<Cooling> cooling_;  // +0x19C
    SoundKitPlayer sounds_;         // (0x10039B30)
    SoundInstanceList oneShots_;    // +0x1EC (untracked)
    SoundInstanceList loop_;        // +0x200
    f32 waitTime_ = 0;              // +0x214: m_Explosion_WaitBeforeExplode, then times the fall's length (state 7)
    bool waiting_ = false;          // +0x218
    f32 waitElapsed_ = 0;           // +0x21C
    OBJRef* falling_ = nullptr;     // +0x268
    OBJRef* glass_ = nullptr;       // +0x26C
    Gear::Vec3 fallTo_, fallDelta_, fallFrom_;  // +0x270, +0x27C, +0x288
    std::vector<OBJ*> copies_;        // +0x22C: the persistent effects' copies
    bool flareLayerEnabled_ = false;  // +0x238: the flare's material layer 1 switched on (0x1003EE70)
    f32 endTime_ = 0;                 // +0x23C
    f32 zoneCurrent_ = 0;             // +0x240: the zone's size now
    f32 radius_ = 1;                  // +0x248: R, the curves' reach
    f32 radiusImpulse_ = 0;           // +0x24C
    f32 deployTime_ = 0;              // +0x250
    bool onWater_ = false;            // +0x254
    bool shakePending_ = true;        // +0x255
    Gear::Vec3 waterSurface_;         // +0x258
};

}  // namespace Rabbids
