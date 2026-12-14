// PuppetRagdoll: what a puppet does with its ragdoll, and with the animation signals its action kit raises.
//   - the ragdoll (rabbids::Puppet's member functions): whether one may run, the effector commands sent to it, its
//     state read back from MOTION, the repulsive zones' switch, the lying pose a body's matrix gives and the sight
//     it gives, the rest test and a generic action's length;
//   - the signals (Puppet::signalsPlay, 0x10271420): the sounds, footsteps, timers, ragdoll commands and effect
//     hooks the anims crossed this frame, and the signal sounds' upkeep (Puppet::signalSoundsForget).
// Was: puppet_ragdoll.cpp, puppet_signals.cpp
// Specified in docs/gameplay/melee.md 5.3, docs/formats/motion.md 5.3, 5.4, docs/formats/animation.md 3.6 and
// docs/player.md (Other movement sounds).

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
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Bunnies/EnemyManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Puppet/Puppet.h"

namespace Rabbids {

namespace {

constexpr i64 kMotion = 0x44;  // the MOTION component's class

// The ragdoll's effector commands (0x10276080). [I] named by what the code does with them: the ones that leave the
// ragdoll stiff (+0x285 off) and the ones that let it go limp (+0x285 on)
constexpr i32 kRagdollStiff32 = 0x32;
constexpr i32 kRagdollStiff34 = 0x34;
constexpr i32 kRagdollStiff36 = 0x36;
constexpr i32 kRagdollStiff3D = 0x3D;
constexpr i32 kRagdollLimp33 = 0x33;
constexpr i32 kRagdollLimp35 = 0x35;
constexpr i32 kRagdollLimp3C = 0x3C;  // list 3000 sends it only with +0x283 (0x10271420)
constexpr i32 kRagdollLimp3E = 0x3E;

// How many bodies the tools' read-out (ragdollBodies) records: the masks are 32 bits wide, the per-body speeds
// are ZombieState's 12 slots (Abi/Inspection.h)
constexpr u32 kBodyMaskBits = 32;
constexpr u32 kBodySpeedSlots = 12;

// What stanceFromBody (0x10276320) returns, and what ragdollSight (0x10276160) makes of it. [I] named by the test
// that gives each one: the DLL's debug print of the stance's name (DAT_1038BC6D) isn't mirrored, so the names the
// game gives them are unknown
constexpr i32 kStanceNone = 0;            // no MOTION component, or the body index is out of range
constexpr i32 kStanceRowXZAboveUp = 1;    // row X's z is above the `up` limit
constexpr i32 kStanceRowXZBelowDown = 2;  // row X's z is below the `down` limit
constexpr i32 kStanceRowYZBelowSide = 3;  // row Y's z is at or below -side
constexpr i32 kStanceRowYZAboveSide = 4;  // row Y's z is at or above +side
constexpr i32 kStanceRowZZFirst = 5;      // row Z's z is not negative; one more when it is negative
constexpr i32 kStanceRowZZSecond = kStanceRowZZFirst + 1;

// The ragdoll signals' lists of the animation signal tables (ACT_CurNumSignalsGet and its getters)
constexpr i64 kSounds = 2000;       // the sound signals
constexpr i64 kHitWindow = 0x3E9;   // 1001: a hit's window (the push's shot); flag +0x144
constexpr i64 kFootsteps = 0x3EA;   // 1002: footsteps (an id: a footstep type) or surface sounds
constexpr i64 kStopTimer = 0x3EB;   // 1003: the action's random stop timer
constexpr i64 kCategories = 0x3EF;  // 1007: a signal of the kit action sets the category to its id
constexpr i64 kLinkSteps = 0x3F0;   // 1008: the scripted phases' cut and the link steps' early end; flag +0x145
constexpr i64 kRagdollCommands = 3000;  // an id is sent to the ragdoll with the signal's length
constexpr i64 kEffectSpawns = 4000;     // an id is handed to vt+0x58 (the zombie's effects)
constexpr i64 kEffects = 5000;          // an id is handed to vt+0x5C (the zombie's head blow)
constexpr i64 kRumble = 7000;           // the pad rumble's descriptor id

// A crossed signal's flags (ACT_CurSignalFlagsGet, AiFunctionTable.h: 1 in, 2 out, 4 cut)
constexpr u32 kSignalIn = 1;
constexpr u32 kSignalOut = 2;
constexpr u32 kSignalCut = 4;
constexpr u32 kSignalInOrCut = kSignalIn | kSignalCut;
constexpr u32 kSignalOutOrCut = kSignalOut | kSignalCut;

// A sound's play flags: all of them (the sounds' play calls, 0x10039F00)
constexpr i64 kPlayAllFlags = i64(0xFFFFFFFFu);

// The sound instances' parameter that mirrors Puppet::soundParam10_ (+0x270) after each play (0x10039E00)
constexpr u32 kSoundInstanceParameter = 0x78;

// A footstep signal weighs in when its anim holds more than half the pose
constexpr f32 kFootstepMinimumWeight = 0.5f;

// The pose the signals of list 3000 lay the puppet in (the ragdoll commands 0x3C, 0x33 and 0x35)
constexpr i32 kCategoryLyingDown = 2;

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

    physics::Entity* entity = g_physics_Interface->entityGet(motion);  // vt+0x2C
    if (!entity) return;  // ([I] never null in the exe)

    const u32 bodyCount = entity->bodyCountGet();  // vt+0x24
    u32 count = 0;
    bool idle = true;

    if (ai.OBJ_IsApply(object) != 0) {
        for (u32 i = 0; i < bodyCount; i++) {
            const physics::Body* body = entity->bodyGet(i);  // vt+0x28
            const u32 mode = body->moveModeGet();            // vt+0x14C
            if (mode != 0 && mode != 2) continue;

            count++;
            idle = idle && (body->isAsleep() || !body->isEnabled());  // vt+0xD8, vt+0xE0
        }
    }

    ragdollFull_ = count == bodyCount;
    ragdollSome_ = count != 0;
    if (ragdollIdle_ == idle) return;
    ragdollIdle_ = idle;

    // The AI manager's enemies (DAT_1038D7B4 +0x54) written without a check
    if (EnemyManager* enemies = EnemyManager::instance()) enemies->ragdollAwake(!idle);
}

void Puppet::ragdollBodies(ZombieState& out) const {
    // (tools) the same walk as 0x10275F30, read only
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MDF* motion = ai.OBJ_MDFGet(object, kMotion, 1);
    if (!motion) return;

    physics::Entity* entity = g_physics_Interface->entityGet(motion);
    if (!entity) return;

    const u32 bodyCount = entity->bodyCountGet();
    out.ragdollBodies = bodyCount;
    for (u32 i = 0; i < bodyCount && i < kBodyMaskBits; i++) {
        const physics::Body* body = entity->bodyGet(i);
        const u32 mode = body->moveModeGet();
        if (mode != 0 && mode != 2) continue;

        out.ragdollCountedMask |= 1u << i;
        if (body->isAsleep()) out.ragdollAsleepMask |= 1u << i;
        if (body->isEnabled()) out.ragdollEnabledMask |= 1u << i;

        Gear::Vec3 linearVelocity;
        Gear::Vec3 angularVelocity;
        body->linearVelocityGet(&linearVelocity);
        body->angularVelocityGet(&angularVelocity);

        const f32 linearSpeed = std::sqrt(linearVelocity.x * linearVelocity.x + linearVelocity.y * linearVelocity.y +
                                          linearVelocity.z * linearVelocity.z);
        const f32 angularSpeed =
            std::sqrt(angularVelocity.x * angularVelocity.x + angularVelocity.y * angularVelocity.y +
                      angularVelocity.z * angularVelocity.z);

        if (i < kBodySpeedSlots) {
            out.ragdollBodyLinear[i] = linearSpeed;
            out.ragdollBodyAngular[i] = angularSpeed;
        }

        out.ragdollMaxLinear = std::max(out.ragdollMaxLinear, linearSpeed);
        out.ragdollMaxAngular = std::max(out.ragdollMaxAngular, angularSpeed);
    }
}

void Puppet::repulsiveZonesUpdate() {
    // 0x10276F90
    const bool on = !ragdollFull_ && m_bAuthorizeForcefield;
    MDF* motion = g_AIFunctionTable->OBJ_MDFGet(object, kMotion, 0);
    if (!motion) return;

    physics::Entity* entity = g_physics_Interface->entityGet(motion);
    if (!entity) return;

    const u32 bodyCount = entity->bodyCountGet();
    for (u32 i = 0; i < bodyCount; i++) {
        if (entity->bodyGet(i)->isRepulsiveZone()) entity->bodyGet(i)->enableSet(on);  // vt+0x134, vt+0xDC
    }
}

Gear::Vec3 Puppet::ragdollSight(u32 body, f32 up, f32 down, f32 side) const {
    // 0x10276160 (its debug display, DAT_1038BC6E, isn't mirrored)
#pragma clang fp contract(off)
    Gear::Vec3 out{1.0f, 0.0f, 0.0f};
    MDF* motion = g_AIFunctionTable->OBJ_MDFGet(object, kMotion, 1);
    if (!motion) return out;

    physics::Entity* entity = g_physics_Interface->entityGet(motion);
    if (!entity || !(body < entity->bodyCountGet())) return out;

    const i32 stance = stanceFromBody(body, up, down, side);  // 0x10276320
    Gear::Mat4 bodyMatrix;
    entity->bodyGet(body)->matrixGet(&bodyMatrix);  // vt+0x7C

    switch (stance) {
        case kStanceRowXZAboveUp:
        case kStanceRowXZBelowDown:
            out = {bodyMatrix.m[4], bodyMatrix.m[5], bodyMatrix.m[6]};
            break;  // row Y
        case kStanceRowYZBelowSide:
            out = {bodyMatrix.m[0], bodyMatrix.m[1], bodyMatrix.m[2]};
            break;  // row X
        case kStanceRowYZAboveSide:
        case kStanceRowZZFirst:
        case kStanceRowZZSecond:
            out = {-bodyMatrix.m[0], -bodyMatrix.m[1], -bodyMatrix.m[2]};
            break;  // −row X (the sign bits flipped)
        default:
            out = {1.0f, 0.0f, 0.0f};
            break;
    }

    const f32 scale = 1.0f / std::sqrt(out.x * out.x + out.y * out.y);
    return {scale * out.x, scale * out.y, scale * 0.0f};
}

bool Puppet::ragdollAllowed() const {
    // 0x10276530: the AI manager's enemies (DAT_1038D7B4 +0x54) read without a check
    if (!m_bAuthorizeRagdoll) return false;
    if (ragdollSome_ || ragdollUsed_) return true;

    const EnemyManager* enemies = EnemyManager::instance();

    return enemies && enemies->ragdolls() < enemies->ragdollMax();
}

void Puppet::ragdollCommand(i32 command, f32 value) {
    // 0x10276080
    MDF* motion = g_AIFunctionTable->OBJ_MDFGet(object, kMotion, 1);
    if (!motion || !ragdollAllowed()) return;

    physics::Entity* entity = g_physics_Interface->entityGet(motion);  // vt+0x2C
    switch (command) {
        case kRagdollStiff32:
        case kRagdollStiff34:
        case kRagdollStiff36:
        case kRagdollStiff3D:
            ragdollLimp_ = false;
            break;
        case kRagdollLimp33:
        case kRagdollLimp35:
        case kRagdollLimp3C:
        case kRagdollLimp3E:
            ragdollLimp_ = true;
            break;
        default:
            break;
    }

    if (entity) entity->command(command, value);  // vt+0x48
    ragdollCommands_.push_back({command, value});
    // Ours (co-op, docs/after-finishing/coop.md 12.23): a zombie's on the host is named to the guests, whose copy takes the same
    CoopLink::ragdollCommandSend(*this, command, value);
}

i32 Puppet::stanceFromBody(u32 body, f32 up, f32 down, f32 side) const {
    // 0x10276320 (the debug print of the stance's name, DAT_1038BC6D, isn't mirrored)
    MDF* motion = g_AIFunctionTable->OBJ_MDFGet(object, kMotion, 1);
    if (!motion) return kStanceNone;

    physics::Entity* entity = g_physics_Interface->entityGet(motion);
    if (!entity || body >= entity->bodyCountGet()) return kStanceNone;

    Gear::Mat4 bodyMatrix;
    entity->bodyGet(body)->matrixGet(&bodyMatrix);  // vt+0x7C

    // Each row's z through (m0 + m1) × 0 + m2, as the DLL computes it
    const f32 rowXz = (bodyMatrix.m[1] + bodyMatrix.m[0]) * 0.0f + bodyMatrix.m[2];
    if (up < rowXz) return kStanceRowXZAboveUp;
    if (rowXz < down) return kStanceRowXZBelowDown;

    const f32 rowYz = (bodyMatrix.m[5] + bodyMatrix.m[4]) * 0.0f + bodyMatrix.m[6];
    if (!(rowYz < side)) return kStanceRowYZAboveSide;
    if (!(-side < rowYz)) return kStanceRowYZBelowSide;

    const f32 rowZz = bodyMatrix.m[9] * 0.0f + bodyMatrix.m[8] * 0.0f + bodyMatrix.m[10];

    return (rowZz < 0.0f) + kStanceRowZZFirst;
}

f32 Puppet::genericDuration(i32 generic) const {
    // 0x10273300: with a map (+0x218), its action for the category (0x100D14C0, no pick kept), then
    // its length (0x102731E0)
    if (!actions_.genericMap()) return 0.0f;

    return actionDuration(genericLookup(generic));
}

// The puppets' animation signals (rabbids::Puppet 0x10271420, reached through the puppet's vt+0x80
// from the actor's AfterPhysics_CB): the signals the action kit's anims crossed this frame
// (ACT_CurNumSignalsGet and the ACT_CurSignal* getters; docs/formats/animation.md 3.6), played as
// sounds through the puppet's sound helper. docs/player.md, Other movement sounds.

void Puppet::signalsPlay() {
    // 0x10271420
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MDF* kit = actions_.kit();  // +0xE4
    if (!kit) return;

    const i32 kitAction = actions_.kitAction();  // +0xEC
    const i64 soundCount = ai.ACT_CurNumSignalsGet(kit, kSounds);
    for (i64 i = 0; i < soundCount; i++) {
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
            if (!(flags & kSignalInOrCut)) continue;

            const i32 rank = i32(ai.ACT_CurSignalSoundModifierRankGet(kit, kSounds, i));
            const u32 bank = u32(ai.ACT_CurSignalSoundBankGet(kit, kSounds, i));
            SoundInstanceList list{{0}, 0};

            sounds_.play(list, soundId, object, rank, false, kPlayAllFlags, -1, -1, bank);  // 0x10039F00
            soundListParamSet(list, kSoundInstanceParameter, soundParam10_ ? 1.0f : 0.0f);  // 0x10039E00
            if (followMode_ != 0) {  // 0x10039CE0
                for (i32 instance : list.instances) g_slib_ai->instanceOwnerSet(instance, object, 1, 1, followMode_);
            }
            CoopLink::signalSoundOut(*this, true, false, soundId, rank, bank);  // ours (co-op, coop.md 12.56)

            continue;
        }

        // A sound that stops when its signal is left: started when the signal begins on an anim of
        // the pose and the action, into a list of its own (+0x1D4) unless one plays that item
        // already; stopped (and the list dropped) when the signal ends, is cut, or its anim isn't
        // ours any more
        const bool inside = ours && !(flags & kSignalOutOrCut);
        const bool start = inside && (flags & kSignalIn);
        const bool stop = !inside;

        if (!start && !stop) continue;

        size_t found = signalSounds_.size();
        for (size_t k = 0; k < signalSounds_.size(); k++) {
            if (signalSounds_[k].item == soundId) found = k;  // (the last one with the item)
        }

        if (start && found == signalSounds_.size()) {
            signalSounds_.push_back({{0}, 0});  // 0x1024DEA0
            const i32 rank = i32(ai.ACT_CurSignalSoundModifierRankGet(kit, kSounds, i));
            const u32 bank = u32(ai.ACT_CurSignalSoundBankGet(kit, kSounds, i));
            SoundInstanceList& list = signalSounds_.back();

            sounds_.play(list, soundId, object, rank, false, kPlayAllFlags, -1, -1, bank);
            soundListParamSet(list, kSoundInstanceParameter, soundParam10_ ? 1.0f : 0.0f);
            if (followMode_ != 0) {
                for (i32 instance : list.instances) g_slib_ai->instanceOwnerSet(instance, object, 1, 1, followMode_);
            }
            CoopLink::signalSoundOut(*this, true, true, soundId, rank, bank);  // ours (co-op)

            continue;
        }

        if (stop && found != signalSounds_.size()) {
            soundListStop(signalSounds_[found]);                      // 0x1003A440
            signalSounds_.erase(signalSounds_.begin() + i64(found));  // 0x1024DDE0
            // The receiver tracks survivor voice signals separately from action sounds.
            const i32 rank = i32(ai.ACT_CurSignalSoundModifierRankGet(kit, kSounds, i));
            CoopLink::signalSoundOut(*this, false, true, soundId, rank, 0);
        }
    }

    // List 1002: the animation's footsteps, when their anim weighs more than half the pose and the
    // signal begins: type 0 a footstep type (0x102745D0), type 1 a surface sound at the object
    const i64 footstepCount = ai.ACT_CurNumSignalsGet(kit, kFootsteps);
    for (i64 i = 0; i < footstepCount; i++) {
        const f32 weight = ai.ACT_CurSignalWeightGet(kit, kFootsteps, i);
        const u32 flags = u32(ai.ACT_CurSignalFlagsGet(kit, kFootsteps, i));
        if (!(kFootstepMinimumWeight < weight) || !(flags & kSignalIn)) continue;

        if (ai.ACT_CurSignalTypeGet(kit, kFootsteps, i) == 0) {
            footstepPlay(i32(ai.ACT_CurSignalIdIdGet(kit, kFootsteps, i)));
        } else {
            const i32 soundId = i32(ai.ACT_CurSignalSoundIdGet(kit, kFootsteps, i));
            const i32 rank = i32(ai.ACT_CurSignalSoundModifierRankGet(kit, kFootsteps, i));
            Gear::Vec3 position = object->posGet();

            surfaceSoundPlay(soundId, position, rank);
        }
    }

    // List 1003: a signal of the puppet's kit action beginning (flag 1) arms the action's random stop
    // timer (+0xF8) with the signal's length times the shared random table's next entry; the request
    // (0x10273880) counts it down and stops the action at 0. The shipped lists are the zombies' hit
    // reactions (ZMB_HIT_STD_Ft_Body_Med var2 / var3), their window and barricade landings
    const i64 timerCount =
        coopReplica_ ? 0 : ai.ACT_CurNumSignalsGet(kit, kStopTimer);  // (a replica's actions end as the host's do)
    for (i64 i = 0; i < timerCount; i++) {
        if (i32(ai.ACT_CurSignalInvokingActionGet(kit, kStopTimer, i)) != kitAction) continue;
        if (!(u32(ai.ACT_CurSignalFlagsGet(kit, kStopTimer, i)) & kSignalIn)) continue;

        const f32 length = ai.ACT_CurSignalLengthGet(kit, kStopTimer, i);
        actions_.timerSet(length * g_zd_RandomTable.next());
    }

    // Lists 1001 and 1008: live (flags +0x144 / +0x145): a hit's window (the push's shot,
    // Rabbids/Behaviours/Player/PlayerShooting.h) and 1008's readers: the scripted phases' cut at a landing (0x100B58A0) and the link steps' early end (0x1009AF80)
    hitSignal_ = 0 < ai.ACT_CurNumSignalsGet(kit, kHitWindow);
    signal1008_ = 0 < ai.ACT_CurNumSignalsGet(kit, kLinkSteps);

    // List 1007, unless fully ragdolled (+0x282): a signal of the puppet's kit action sets the category to its id
    // (vt+0x120) unless the ragdoll went limp (+0x285) (the zombies' hits, kicks and get-ups)
    if (!ragdollFull_) {
        const i64 categoryCount = ai.ACT_CurNumSignalsGet(kit, kCategories);
        for (i64 i = 0; i < categoryCount; i++) {
            if (i32(ai.ACT_CurSignalInvokingActionGet(kit, kCategories, i)) != kitAction) continue;

            const i32 id = i32(ai.ACT_CurSignalIdIdGet(kit, kCategories, i));
            if (!ragdollLimp_) categorySet(id);
        }
    }

    // List 3000: a signal of the kit action beginning (flag 1) sends its id to the ragdoll with its
    // length (0x10276080; 0x3C only with +0x283), then 0x3C, 0x33 and 0x35 lay the puppet down
    // (category 2)
    const i64 commandCount =
        coopReplica_ ? 0 : ai.ACT_CurNumSignalsGet(kit, kRagdollCommands);  // (a replica's: none, coopReplicaSet)
    for (i64 i = 0; i < commandCount; i++) {
        if (i32(ai.ACT_CurSignalInvokingActionGet(kit, kRagdollCommands, i)) != kitAction) continue;
        if (!(u32(ai.ACT_CurSignalFlagsGet(kit, kRagdollCommands, i)) & kSignalIn)) continue;

        const i32 id = i32(ai.ACT_CurSignalIdIdGet(kit, kRagdollCommands, i));
        if (id == kRagdollLimp3C && !ragdoll283_) continue;

        ragdollCommand(id, ai.ACT_CurSignalLengthGet(kit, kRagdollCommands, i));
        if (id == kRagdollLimp3C || id == kRagdollLimp33 || id == kRagdollLimp35) categorySet(kCategoryLyingDown);
    }

    // List 4000: a signal beginning (flag 1) hands its id to vt+0x58 (the zombie's effects)
    const i64 effectSpawnCount = ai.ACT_CurNumSignalsGet(kit, kEffectSpawns);
    for (i64 i = 0; i < effectSpawnCount; i++) {
        if (u32(ai.ACT_CurSignalFlagsGet(kit, kEffectSpawns, i)) & kSignalIn) {
            effectSpawnSignal(i32(ai.ACT_CurSignalIdIdGet(kit, kEffectSpawns, i)));
        }
    }

    // List 5000: a signal beginning (flag 1) hands its id to vt+0x5C (the zombie's head blow)
    const i64 effectCount = ai.ACT_CurNumSignalsGet(kit, kEffects);
    for (i64 i = 0; i < effectCount; i++) {
        if (u32(ai.ACT_CurSignalFlagsGet(kit, kEffects, i)) & kSignalIn) {
            effectSignal(i32(ai.ACT_CurSignalIdIdGet(kit, kEffects, i)));
        }
    }

    // List 7000: a signal beginning (flag 1) hands its id to vt+0x60 (the first-person puppet's pad rumble)
    const i64 rumbleCount = ai.ACT_CurNumSignalsGet(kit, kRumble);
    for (i64 i = 0; i < rumbleCount; i++) {
        if (u32(ai.ACT_CurSignalFlagsGet(kit, kRumble, i)) & kSignalIn) {
            rumbleSignal(i32(ai.ACT_CurSignalIdIdGet(kit, kRumble, i)));
        }
    }
    // (0x10071D10's lists, 0x10074860's 6000 and the others are the survivors' puppets': human_puppet.cpp)
}

void Puppet::signalSoundMirror(bool start, bool held, i32 soundId, i32 rank, u32 bank) {
    // Ours (co-op, coop.md 12.56, [I]): a sound signal another player's active puppet crossed (signalsPlay's two kinds, as its owner
    // played them: a sound to its end in a list of its own, or a held one in the signal lists, +0x1D4, stopped as its signal ends),
    // played again by this body, the player's third-person puppet, which skips local signal playback
    size_t found = signalSounds_.size();
    for (size_t k = 0; k < signalSounds_.size(); k++) {
        if (signalSounds_[k].item == soundId) found = k;
    }

    if (!start) {
        if (found == signalSounds_.size()) return;
        soundListStop(signalSounds_[found]);
        signalSounds_.erase(signalSounds_.begin() + i64(found));
        return;
    }

    SoundInstanceList once{{0}, 0};
    // Remote bodies skip afterPhysics and its cleanup. A new start can follow natural completion.
    if (held && found != signalSounds_.size()) {
        if (soundListPlaying(signalSounds_[found])) return;
        soundListStop(signalSounds_[found]);
        signalSounds_.erase(signalSounds_.begin() + i64(found));
    }
    if (held) signalSounds_.push_back({{0}, 0});
    SoundInstanceList& list = held ? signalSounds_.back() : once;
    sounds_.play(list, soundId, object, rank, false, kPlayAllFlags, -1, -1, bank);
    soundListParamSet(list, kSoundInstanceParameter, soundParam10_ ? 1.0f : 0.0f);
    if (followMode_ != 0) {
        for (i32 instance : list.instances) g_slib_ai->instanceOwnerSet(instance, object, 1, 1, followMode_);
    }
}

void Puppet::signalSoundsForget() {
    // 0x10275000: 0x10274D00, then each signal sound's list that stopped playing is stopped and
    // dropped. 0x10274D00: with a next item (+0x1E0) and a recorded one (+0x1E4) whose instance
    // (+0x1EC) no longer plays, the next item of its kit rank (+0x1E8) played into the helper's own
    // untracked list (0x1003A180), the four −1, and the follow (+0x1CC) set on the tracked list
    if (-1 < nextItem_ && -1 < recordedItem_ && recordedInstance_ != -1 &&
        g_AIFunctionTable->SND_InstanceIsPlaying(recordedInstance_) == 0) {
        sounds_.playItem(nextItem_, false, nullptr, nextKitRank_, false, kPlayAllFlags);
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
