// PuppetRagdoll (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PuppetRagdoll.cpp                 (no class of its own)
//   PuppetRagdoll.cpp                 (no class of its own)

namespace Rabbids {}  // namespace Rabbids

// rabbids::Puppet's ragdoll: whether one may run (0x10276530), the effector commands it's sent
// (0x10276080), its state read back from MOTION (0x10275F30) and the repulsive zones' switch
// (0x10276F90), the lying pose a body's matrix gives (0x10276320) and the sight it gives
// (0x10276160), the rest test (vt+0xB4), and a generic action's length (0x10273300). The ragdoll is
// the object's second MOTION component (a .mtn of bone-linked bodies, Zombie_puppet_skeleton.mtn
// for the zombies); the enemy manager caps how many run awake (+0x29C, physics::Interface
// vt+0x10C). docs/gameplay/melee.md 5.3; docs/formats/motion.md 5.3, 5.4.

#include <algorithm>
#include <cmath>

#include "Abi/Inspection.h"
#include "Rabbids/Zombies/EnemyManager.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Puppet.h"

namespace Rabbids {

namespace {
constexpr i64 kMotion = 0x44;  // the MOTION component's class
}  // namespace

void Puppet::ragdollFieldRead(const reflx::View& puppetBase) {
    // The registration 0x10276CF0's m_bAuthorizeRagdoll (+0x44)
    m_bAuthorizeRagdoll = puppetBase.boolField("m_bAuthorizeRagdoll").value_or(false);
    m_bAuthorizeForcefield = puppetBase.boolField("m_bAuthorizeForcefield").value_or(false);  // +0x45
}

bool Puppet::atRest() const {
    // 0x1005E9D0
    return std::fabs(speed_) <= 1e-07f;
}

void Puppet::ragdollStateUpdate() {
    // 0x10275F30
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MDF* motion = ai.OBJ_MDFGet(object, kMotion, 1);
    if (!motion) return;
    physics::Entity* e = g_physics_Interface->entityGet(motion);  // vt+0x2C
    if (!e) return;  // ([I] never null in the exe)
    const u32 n = e->bodyCountGet();                                  // vt+0x24
    u32 count = 0;
    bool idle = true;

    if (ai.OBJ_IsApply(object) != 0) {
        for (u32 i = 0; i < n; i++) {
            const physics::Body* b = e->bodyGet(i);  // vt+0x28
            const u32 mode = b->moveModeGet();            // vt+0x14C
            if (mode != 0 && mode != 2) continue;
            count++;
            idle = idle && (b->isAsleep() || !b->isEnabled());  // vt+0xD8, vt+0xE0
        }
    }

    ragdollFull_ = count == n;
    ragdollSome_ = count != 0;
    if (ragdollIdle_ == idle) return;
    ragdollIdle_ = idle;

    // The AI manager's enemies (DAT_1038D7B4 +0x54) written without a check
    if (EnemyManager* m = EnemyManager::instance()) m->ragdollAwake(!idle);
}

void Puppet::ragdollBodies(ZombieState& out) const {
    // (tools) the same walk as 0x10275F30, read only
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MDF* motion = ai.OBJ_MDFGet(object, kMotion, 1);
    if (!motion) return;
    physics::Entity* e = g_physics_Interface->entityGet(motion);
    if (!e) return;
    const u32 n = e->bodyCountGet();
    out.ragdollBodies = n;
    for (u32 i = 0; i < n && i < 32; i++) {
        const physics::Body* b = e->bodyGet(i);
        const u32 mode = b->moveModeGet();
        if (mode != 0 && mode != 2) continue;
        out.ragdollCountedMask |= 1u << i;
        if (b->isAsleep()) out.ragdollAsleepMask |= 1u << i;
        if (b->isEnabled()) out.ragdollEnabledMask |= 1u << i;
        Gear::Vec3 v, w;
        b->linearVelocityGet(&v);
        b->angularVelocityGet(&w);
        const f32 lv = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z), aw = std::sqrt(w.x * w.x + w.y * w.y + w.z * w.z);
        if (i < 12) out.ragdollBodyLinear[i] = lv, out.ragdollBodyAngular[i] = aw;
        out.ragdollMaxLinear = std::max(out.ragdollMaxLinear, lv);
        out.ragdollMaxAngular = std::max(out.ragdollMaxAngular, aw);
    }
}

void Puppet::repulsiveZonesUpdate() {
    // 0x10276F90
    const bool on = !ragdollFull_ && m_bAuthorizeForcefield;
    MDF* motion = g_AIFunctionTable->OBJ_MDFGet(object, kMotion, 0);
    if (!motion) return;
    physics::Entity* e = g_physics_Interface->entityGet(motion);
    if (!e) return;
    const u32 n = e->bodyCountGet();
    for (u32 i = 0; i < n; i++)
        if (e->bodyGet(i)->isRepulsiveZone()) e->bodyGet(i)->enableSet(on);  // vt+0x134, vt+0xDC
}

Gear::Vec3 Puppet::ragdollSight(u32 body, f32 up, f32 down, f32 side) const {
    // 0x10276160 (its debug display, DAT_1038BC6E, isn't mirrored)
#pragma clang fp contract(off)
    Gear::Vec3 out{1.0f, 0.0f, 0.0f};
    MDF* motion = g_AIFunctionTable->OBJ_MDFGet(object, kMotion, 1);
    if (!motion) return out;
    physics::Entity* e = g_physics_Interface->entityGet(motion);
    if (!e || !(body < e->bodyCountGet())) return out;
    const i32 stance = stanceFromBody(body, up, down, side);  // 0x10276320
    Gear::Mat4 m;
    e->bodyGet(body)->matrixGet(&m);  // vt+0x7C
    switch (stance) {
        case 1:
        case 2:
            out = {m.m[4], m.m[5], m.m[6]};
            break;  // row Y
        case 3:
            out = {m.m[0], m.m[1], m.m[2]};
            break;  // row X
        case 4:
        case 5:
        case 6:
            out = {-m.m[0], -m.m[1], -m.m[2]};
            break;  // −row X (the sign bits flipped)
        default:
            out = {1.0f, 0.0f, 0.0f};
            break;
    }

    const f32 k = 1.0f / std::sqrt(out.x * out.x + out.y * out.y);
    return {k * out.x, k * out.y, k * 0.0f};
}

bool Puppet::ragdollAllowed() const {
    // 0x10276530: the AI manager's enemies (DAT_1038D7B4 +0x54) read without a check
    if (!m_bAuthorizeRagdoll) return false;
    if (ragdollSome_ || ragdollUsed_) return true;
    const EnemyManager* m = EnemyManager::instance();

    return m && m->ragdolls() < m->ragdollMax();
}

void Puppet::ragdollCommand(i32 command, f32 value) {
    // 0x10276080
    MDF* motion = g_AIFunctionTable->OBJ_MDFGet(object, kMotion, 1);
    if (!motion || !ragdollAllowed()) return;
    physics::Entity* e = g_physics_Interface->entityGet(motion);  // vt+0x2C
    switch (command) {
        case 0x32:
        case 0x34:
        case 0x36:
        case 0x3D:
            ragdollLimp_ = false;
            break;
        case 0x33:
        case 0x35:
        case 0x3C:
        case 0x3E:
            ragdollLimp_ = true;
            break;
        default:
            break;
    }

    if (e) e->command(command, value);  // vt+0x48
    ragdollCommands_.push_back({command, value});
}

i32 Puppet::stanceFromBody(u32 body, f32 up, f32 down, f32 side) const {
    // 0x10276320 (the debug print of the stance's name, DAT_1038BC6D, isn't mirrored)
    MDF* motion = g_AIFunctionTable->OBJ_MDFGet(object, kMotion, 1);
    if (!motion) return 0;
    physics::Entity* e = g_physics_Interface->entityGet(motion);
    if (!e || body >= e->bodyCountGet()) return 0;
    Gear::Mat4 m;
    e->bodyGet(body)->matrixGet(&m);  // vt+0x7C

    // Each row's z through (m0 + m1) × 0 + m2, as the DLL computes it
    const f32 x = (m.m[1] + m.m[0]) * 0.0f + m.m[2];
    if (up < x) return 1;
    if (x < down) return 2;
    const f32 y = (m.m[5] + m.m[4]) * 0.0f + m.m[6];
    if (!(y < side)) return 4;
    if (!(-side < y)) return 3;
    const f32 z = m.m[9] * 0.0f + m.m[8] * 0.0f + m.m[10];

    return (z < 0.0f) + 5;
}

f32 Puppet::genericDuration(i32 generic) const {
    // 0x10273300: with a map (+0x218), its action for the category (0x100D14C0, no pick kept), then
    // its length (0x102731E0)
    if (!actions_.genericMap()) return 0.0f;
    return actionDuration(genericLookup(generic));
}

}  // namespace Rabbids

namespace Rabbids {}  // namespace Rabbids

// The puppets' animation signals (rabbids::Puppet 0x10271420, reached through the puppet's vt+0x80
// from the actor's AfterPhysics_CB): the signals the action kit's anims crossed this frame
// (ACT_CurNumSignalsGet and the ACT_CurSignal* getters; docs/formats/animation.md 3.6), played as
// sounds through the puppet's sound helper. docs/player.md, Other movement sounds.

#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Library/Random.h"

namespace Rabbids {

namespace {
constexpr i64 kSounds = 2000;     // the sound signals
constexpr i64 kFootsteps = 0x3EA; // 1002: footsteps (an id: a footstep type) or surface sounds
constexpr i64 kStopTimer = 0x3EB; // 1003: the action's random stop timer
constexpr i64 kRumble = 7000;     // the pad rumble's descriptor id
}  // namespace

void Puppet::signalsPlay() {
    // 0x10271420
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MDF* kit = actions_.kit();  // +0xE4
    if (!kit) return;
    const i32 kitAction = actions_.kitAction();  // +0xEC
    const i64 n = ai.ACT_CurNumSignalsGet(kit, kSounds);
    for (i64 i = 0; i < n; i++) {
        const i64 invoking = ai.ACT_CurSignalInvokingActionGet(kit, kSounds, i);
        if (ai.ACT_CurSignalTypeGet(kit, kSounds, i) != 1) continue;
        const i32 soundId = i32(ai.ACT_CurSignalSoundIdGet(kit, kSounds, i));
        const f32 weight = ai.ACT_CurSignalWeightGet(kit, kSounds, i);

        // "its anim is part of the pose, and of the puppet's action (or the action isn't playing)"
        const bool ours = 0.0f < weight && (actions_.notPlaying(kitAction) || i32(invoking) == kitAction);
        const u32 flags = u32(ai.ACT_CurSignalFlagsGet(kit, kSounds, i));
        if (ai.ACT_CurSignalSoundIsStopOnOut(kit, kSounds, i) == 0) {
            // A sound that plays to its end: on the frame the signal begins (1) or its anim let go
            // of it (4), whatever its weight or action. A list of its own each time (one slot 0,
            // item 0: 0x1000D3F0), dropped after.
            if (!(flags & 5)) continue;
            const i32 rank = i32(ai.ACT_CurSignalSoundModifierRankGet(kit, kSounds, i));
            const u32 bank = u32(ai.ACT_CurSignalSoundBankGet(kit, kSounds, i));
            SoundInstanceList list{{0}, 0};

            sounds_.play(list, soundId, object, rank, false, i64(0xFFFFFFFFu), -1, -1, bank);  // 0x10039F00
            soundListParamSet(list, 0x78, soundParam10_ ? 1.0f : 0.0f);                       // 0x10039E00
            if (followMode_ != 0)  // 0x10039CE0
                for (i32 instance : list.instances) g_slib_ai->instanceOwnerSet(instance, object, 1, 1, followMode_);

            continue;
        }

        // A sound that stops when its signal is left: started when the signal begins on an anim of
        // the pose and the action, into a list of its own (+0x1D4) unless one plays that item
        // already; stopped (and the list dropped) when the signal ends, is cut, or its anim isn't
        // ours any more
        const bool inside = ours && !(flags & 6);
        const bool start = inside && (flags & 1);
        const bool stop = !inside;

        if (!start && !stop) continue;
        size_t found = signalSounds_.size();
        for (size_t k = 0; k < signalSounds_.size(); k++)
            if (signalSounds_[k].item == soundId) found = k;  // (the last one with the item)
        if (start && found == signalSounds_.size()) {
            signalSounds_.push_back({{0}, 0});  // 0x1024DEA0
            const i32 rank = i32(ai.ACT_CurSignalSoundModifierRankGet(kit, kSounds, i));
            const u32 bank = u32(ai.ACT_CurSignalSoundBankGet(kit, kSounds, i));
            SoundInstanceList& list = signalSounds_.back();

            sounds_.play(list, soundId, object, rank, false, i64(0xFFFFFFFFu), -1, -1, bank);
            soundListParamSet(list, 0x78, soundParam10_ ? 1.0f : 0.0f);
            if (followMode_ != 0)
                for (i32 instance : list.instances) g_slib_ai->instanceOwnerSet(instance, object, 1, 1, followMode_);

            continue;
        }

        if (stop && found != signalSounds_.size()) {
            soundListStop(signalSounds_[found]);                    // 0x1003A440
            signalSounds_.erase(signalSounds_.begin() + i64(found));  // 0x1024DDE0
        }
    }

    // List 1002: the animation's footsteps, when their anim weighs more than half the pose and the
    // signal begins: type 0 a footstep type (0x102745D0), type 1 a surface sound at the object
    const i64 steps = ai.ACT_CurNumSignalsGet(kit, kFootsteps);
    for (i64 i = 0; i < steps; i++) {
        const f32 weight = ai.ACT_CurSignalWeightGet(kit, kFootsteps, i);
        const u32 flags = u32(ai.ACT_CurSignalFlagsGet(kit, kFootsteps, i));
        if (!(0.5f < weight) || !(flags & 1)) continue;
        if (ai.ACT_CurSignalTypeGet(kit, kFootsteps, i) == 0) {
            footstepPlay(i32(ai.ACT_CurSignalIdIdGet(kit, kFootsteps, i)));
        } else {
            const i32 soundId = i32(ai.ACT_CurSignalSoundIdGet(kit, kFootsteps, i));
            const i32 rank = i32(ai.ACT_CurSignalSoundModifierRankGet(kit, kFootsteps, i));
            Gear::Vec3 pos = object->posGet();

            surfaceSoundPlay(soundId, pos, rank);
        }
    }

    // List 1003: a signal of the puppet's kit action beginning (flag 1) arms the action's random stop
    // timer (+0xF8) with the signal's length times the shared random table's next entry; the request
    // (0x10273880) counts it down and stops the action at 0. The shipped lists are the zombies' hit
    // reactions (ZMB_HIT_STD_Ft_Body_Med var2 / var3), their window and barricade landings
    const i64 timers = ai.ACT_CurNumSignalsGet(kit, kStopTimer);
    for (i64 i = 0; i < timers; i++) {
        if (i32(ai.ACT_CurSignalInvokingActionGet(kit, kStopTimer, i)) != kitAction) continue;
        if (!(u32(ai.ACT_CurSignalFlagsGet(kit, kStopTimer, i)) & 1)) continue;
        const f32 length = ai.ACT_CurSignalLengthGet(kit, kStopTimer, i);
        actions_.timerSet(length * g_zd_RandomTable.next());
    }

    // Lists 1001 and 1008: live (flags +0x144 / +0x145): a hit's window (the push's shot,
    // Rabbids/Behaviours/Player/PlayerShooting.h) and 1008's readers: the scripted phases' cut at a landing (0x100B58A0) and the link steps' early end (0x1009AF80)
    hitSignal_ = 0 < ai.ACT_CurNumSignalsGet(kit, 0x3E9);
    signal1008_ = 0 < ai.ACT_CurNumSignalsGet(kit, 0x3F0);

    // List 1007, unless fully ragdolled (+0x282): a signal of the puppet's kit action sets the category to its id
    // (vt+0x120) unless the ragdoll went limp (+0x285) (the zombies' hits, kicks and get-ups)
    if (!ragdollFull_) {
        const i64 n7 = ai.ACT_CurNumSignalsGet(kit, 0x3EF);
        for (i64 i = 0; i < n7; i++) {
            if (i32(ai.ACT_CurSignalInvokingActionGet(kit, 0x3EF, i)) != kitAction) continue;
            const i32 id = i32(ai.ACT_CurSignalIdIdGet(kit, 0x3EF, i));
            if (!ragdollLimp_) categorySet(id);
        }
    }

    // List 3000: a signal of the kit action beginning (flag 1) sends its id to the ragdoll with its
    // length (0x10276080; 0x3C only with +0x283), then 0x3C, 0x33 and 0x35 lay the puppet down
    // (category 2)
    const i64 n3 = ai.ACT_CurNumSignalsGet(kit, 3000);
    for (i64 i = 0; i < n3; i++) {
        if (i32(ai.ACT_CurSignalInvokingActionGet(kit, 3000, i)) != kitAction) continue;
        if (!(u32(ai.ACT_CurSignalFlagsGet(kit, 3000, i)) & 1)) continue;
        const i32 id = i32(ai.ACT_CurSignalIdIdGet(kit, 3000, i));
        if (id == 0x3C && !ragdoll283_) continue;
        ragdollCommand(id, ai.ACT_CurSignalLengthGet(kit, 3000, i));
        if (id == 0x3C || id == 0x33 || id == 0x35) categorySet(2);
    }

    // List 4000: a signal beginning (flag 1) hands its id to vt+0x58 (the zombie's effects)
    const i64 n4 = ai.ACT_CurNumSignalsGet(kit, 4000);
    for (i64 i = 0; i < n4; i++)
        if (u32(ai.ACT_CurSignalFlagsGet(kit, 4000, i)) & 1)
            effectSpawnSignal(i32(ai.ACT_CurSignalIdIdGet(kit, 4000, i)));

    // List 5000: a signal beginning (flag 1) hands its id to vt+0x5C (the zombie's head blow)
    const i64 n5 = ai.ACT_CurNumSignalsGet(kit, 5000);
    for (i64 i = 0; i < n5; i++)
        if (u32(ai.ACT_CurSignalFlagsGet(kit, 5000, i)) & 1) effectSignal(i32(ai.ACT_CurSignalIdIdGet(kit, 5000, i)));

    // List 7000: a signal beginning (flag 1) hands its id to vt+0x60 (the first-person puppet's pad rumble)
    const i64 n7000 = ai.ACT_CurNumSignalsGet(kit, kRumble);
    for (i64 i = 0; i < n7000; i++)
        if (u32(ai.ACT_CurSignalFlagsGet(kit, kRumble, i)) & 1)
            rumbleSignal(i32(ai.ACT_CurSignalIdIdGet(kit, kRumble, i)));
    // (0x10071D10's lists, 0x10074860's 6000 and the others are the survivors' puppets': human_puppet.cpp)
}

void Puppet::signalSoundsForget() {
    // 0x10275000: 0x10274D00, then each signal sound's list that stopped playing is stopped and
    // dropped. 0x10274D00: with a next item (+0x1E0) and a recorded one (+0x1E4) whose instance
    // (+0x1EC) no longer plays, the next item of its kit rank (+0x1E8) played into the helper's own
    // untracked list (0x1003A180), the four −1, and the follow (+0x1CC) set on the tracked list
    if (-1 < nextItem_ && -1 < recordedItem_ && recordedInstance_ != -1 &&
        g_AIFunctionTable->SND_InstanceIsPlaying(recordedInstance_) == 0) {
        sounds_.playItem(nextItem_, false, nullptr, nextKitRank_, false, i64(0xFFFFFFFFu));
        nextItem_ = nextKitRank_ = recordedItem_ = recordedInstance_ = -1;
        if (followMode_ != 0) sounds_.listOwnerSet(false, object, 1, 1, followMode_);  // 0x10039D40(0, ...)
    }

    for (size_t k = 0; k < signalSounds_.size();) {
        if (!soundListPlaying(signalSounds_[k])) {
            soundListStop(signalSounds_[k]);
            signalSounds_.erase(signalSounds_.begin() + i64(k));
        } else {
            k++;
        }
    }
}

}  // namespace Rabbids

namespace Rabbids {}  // namespace Rabbids
