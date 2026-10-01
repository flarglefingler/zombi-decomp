// rabbids::Puppet's ragdoll: whether one may run (0x10276530), the effector commands it's sent
// (0x10276080), the lying pose a body's matrix gives (0x10276320), and a generic action's length
// (0x10273300). The ragdoll is the object's second MOTION component (a .mtn of bone-linked bodies,
// Zombie_puppet_skeleton.mtn for the zombies); the enemy manager caps how many run (+0x29C,
// physics::Interface vt+0x10C). docs/gameplay/melee.md 5.3; docs/formats/motion.md 4.

#include "rabbids/enemy_manager.h"
#include "rabbids/interfaces.h"
#include "rabbids/puppet.h"

namespace rabbids {

namespace {
constexpr i64 kMotion = 0x44;  // the MOTION component's class
}  // namespace

void Puppet::ragdollFieldRead(const reflx::View& puppetBase) {
    // The registration 0x10276CF0's m_bAuthorizeRagdoll (+0x44)
    authorizeRagdoll_ = puppetBase.boolField("m_bAuthorizeRagdoll").value_or(false);
}

bool Puppet::ragdollAllowed() const {
    // 0x10276530: the AI manager's enemies (DAT_1038D7B4 +0x54) read without a check
    if (!authorizeRagdoll_) return false;
    if (ragdoll280_ || ragdollUsed_) return true;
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
        case 0x3D: ragdollLimp_ = false; break;
        case 0x33:
        case 0x35:
        case 0x3C:
        case 0x3E: ragdollLimp_ = true; break;
        default: break;
    }
    if (e) e->zd_Command(command, value);  // vt+0x48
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
