// rabbids::Puppet's ragdoll: whether one may run (0x10276530), the effector commands it's sent
// (0x10276080), its state read back from MOTION (0x10275F30) and the repulsive zones' switch
// (0x10276F90), the lying pose a body's matrix gives (0x10276320) and the sight it gives
// (0x10276160), the rest test (vt+0xB4), and a generic action's length (0x10273300). The ragdoll is
// the object's second MOTION component (a .mtn of bone-linked bodies, Zombie_puppet_skeleton.mtn
// for the zombies); the enemy manager caps how many run awake (+0x29C, physics::Interface
// vt+0x10C). docs/gameplay/melee.md 5.3; docs/formats/motion.md 5.3, 5.4.

#include <algorithm>
#include <cmath>

#include "abi/tools.h"
#include "rabbids/managers/enemy_manager.h"
#include "rabbids/interfaces.h"
#include "rabbids/puppet/puppet.h"

namespace rabbids {

namespace {
constexpr i64 kMotion = 0x44;  // the MOTION component's class
}  // namespace

void Puppet::ragdollFieldRead(const reflx::View& puppetBase) {
    // The registration 0x10276CF0's m_bAuthorizeRagdoll (+0x44)
    authorizeRagdoll_ = puppetBase.boolField("m_bAuthorizeRagdoll").value_or(false);
    authorizeForcefield_ = puppetBase.boolField("m_bAuthorizeForcefield").value_or(false);  // +0x45
}

bool Puppet::atRest() const {
    // 0x1005E9D0
    return std::fabs(speed_) <= 1e-07f;
}

void Puppet::ragdollStateUpdate() {
    // 0x10275F30
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_MDF* motion = ai.OBJ_MDFGet(object, kMotion, 1);
    if (!motion) return;
    physics::zd_Entity* e = g_physics_Interface->zd_EntityGet(motion);  // vt+0x2C
    if (!e) return;  // ([I] never null in the exe)
    const u32 n = e->zd_BodyCountGet();                                  // vt+0x24
    u32 count = 0;
    bool idle = true;

    if (ai.OBJ_IsApply(object) != 0) {
        for (u32 i = 0; i < n; i++) {
            const physics::zd_Body* b = e->zd_BodyGet(i);  // vt+0x28
            const u32 mode = b->zd_MoveModeGet();            // vt+0x14C
            if (mode != 0 && mode != 2) continue;
            count++;
            idle = idle && (b->zd_IsAsleep() || !b->zd_IsEnabled());  // vt+0xD8, vt+0xE0
        }
    }

    ragdollFull_ = count == n;
    ragdollSome_ = count != 0;
    if (ragdollIdle_ == idle) return;
    ragdollIdle_ = idle;

    // The AI manager's enemies (DAT_1038D7B4 +0x54) written without a check
    if (EnemyManager* m = EnemyManager::instance()) m->ragdollAwake(!idle);
}

void Puppet::zd_RagdollBodies(zd_ZombieState& out) const {
    // (tools) the same walk as 0x10275F30, read only
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_MDF* motion = ai.OBJ_MDFGet(object, kMotion, 1);
    if (!motion) return;
    physics::zd_Entity* e = g_physics_Interface->zd_EntityGet(motion);
    if (!e) return;
    const u32 n = e->zd_BodyCountGet();
    out.ragdollBodies = n;
    for (u32 i = 0; i < n && i < 32; i++) {
        const physics::zd_Body* b = e->zd_BodyGet(i);
        const u32 mode = b->zd_MoveModeGet();
        if (mode != 0 && mode != 2) continue;
        out.ragdollCountedMask |= 1u << i;
        if (b->zd_IsAsleep()) out.ragdollAsleepMask |= 1u << i;
        if (b->zd_IsEnabled()) out.ragdollEnabledMask |= 1u << i;
        core::Vec3 v, w;
        b->zd_LinearVelocityGet(&v);
        b->zd_AngularVelocityGet(&w);
        const f32 lv = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z), aw = std::sqrt(w.x * w.x + w.y * w.y + w.z * w.z);
        if (i < 12) out.ragdollBodyLinear[i] = lv, out.ragdollBodyAngular[i] = aw;
        out.ragdollMaxLinear = std::max(out.ragdollMaxLinear, lv);
        out.ragdollMaxAngular = std::max(out.ragdollMaxAngular, aw);
    }
}

void Puppet::repulsiveZonesUpdate() {
    // 0x10276F90
    const bool on = !ragdollFull_ && authorizeForcefield_;
    zd_MDF* motion = g_AIFunctionTable->OBJ_MDFGet(object, kMotion, 0);
    if (!motion) return;
    physics::zd_Entity* e = g_physics_Interface->zd_EntityGet(motion);
    if (!e) return;
    const u32 n = e->zd_BodyCountGet();
    for (u32 i = 0; i < n; i++)
        if (e->zd_BodyGet(i)->zd_IsRepulsiveZone()) e->zd_BodyGet(i)->zd_EnableSet(on);  // vt+0x134, vt+0xDC
}

core::Vec3 Puppet::ragdollSight(u32 body, f32 up, f32 down, f32 side) const {
    // 0x10276160 (its debug display, DAT_1038BC6E, isn't mirrored)
#pragma clang fp contract(off)
    core::Vec3 out{1.0f, 0.0f, 0.0f};
    zd_MDF* motion = g_AIFunctionTable->OBJ_MDFGet(object, kMotion, 1);
    if (!motion) return out;
    physics::zd_Entity* e = g_physics_Interface->zd_EntityGet(motion);
    if (!e || !(body < e->zd_BodyCountGet())) return out;
    const i32 stance = stanceFromBody(body, up, down, side);  // 0x10276320
    core::Mat4 m;
    e->zd_BodyGet(body)->zd_MatrixGet(&m);  // vt+0x7C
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
    if (!authorizeRagdoll_) return false;
    if (ragdollSome_ || ragdollUsed_) return true;
    const EnemyManager* m = EnemyManager::instance();

    return m && m->ragdolls() < m->ragdollMax();
}

void Puppet::ragdollCommand(i32 command, f32 value) {
    // 0x10276080
    zd_MDF* motion = g_AIFunctionTable->OBJ_MDFGet(object, kMotion, 1);
    if (!motion || !ragdollAllowed()) return;
    physics::zd_Entity* e = g_physics_Interface->zd_EntityGet(motion);  // vt+0x2C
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

    if (e) e->zd_Command(command, value);  // vt+0x48
    zd_ragdollCommands_.push_back({command, value});
}

i32 Puppet::stanceFromBody(u32 body, f32 up, f32 down, f32 side) const {
    // 0x10276320 (the debug print of the stance's name, DAT_1038BC6D, isn't mirrored)
    zd_MDF* motion = g_AIFunctionTable->OBJ_MDFGet(object, kMotion, 1);
    if (!motion) return 0;
    physics::zd_Entity* e = g_physics_Interface->zd_EntityGet(motion);
    if (!e || body >= e->zd_BodyCountGet()) return 0;
    core::Mat4 m;
    e->zd_BodyGet(body)->zd_MatrixGet(&m);  // vt+0x7C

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

}  // namespace rabbids
