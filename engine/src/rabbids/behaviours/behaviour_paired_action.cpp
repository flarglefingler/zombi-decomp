#include "rabbids/behaviours/behaviour_paired_action.h"

#include <cmath>

#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/entity/actor.h"
#include "rabbids/puppet/human_puppet.h"
#include "rabbids/managers/ai_manager.h"
#include "rabbids/entity/entity_command.h"
#include "rabbids/interfaces.h"
#include "rabbids/matrix.h"
#include "rabbids/puppet/puppet.h"

namespace rabbids {

namespace {

constexpr core::Vec3 kUp{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8

// The reference bones by +0x58
constexpr u32 kReferenceBones[4] = {0x9BD6CFAB, 0x02DF9E11, 0x75D8AE87, 0x9D9EEAFF};

core::Vec3 row(const core::Mat4& m, int r) { return {m.m[r * 4], m.m[r * 4 + 1], m.m[r * 4 + 2]}; }
void rowSet(core::Mat4& m, int r, core::Vec3 v) {
    m.m[r * 4] = v.x;
    m.m[r * 4 + 1] = v.y;
    m.m[r * 4 + 2] = v.z;
}

// 0x10012A20: every component within 1e-7 of 0
bool nullVec(core::Vec3 v) { return std::fabs(v.x) <= 1e-07f && std::fabs(v.y) <= 1e-07f && std::fabs(v.z) <= 1e-07f; }

// v × up, the DLL's operation order
core::Vec3 crossUp(core::Vec3 v) {
    return {v.y * kUp.z - v.z * kUp.y, v.z * kUp.x - v.x * kUp.z, v.x * kUp.y - v.y * kUp.x};
}

// The axis normalised, (y² + x²) + z² as the DLL sums it
core::Vec3 unit(core::Vec3 a) {
    const f32 inv = 1.0f / std::sqrt((a.y * a.y + a.x * a.x) + a.z * a.z);
    return {inv * a.x, inv * a.y, inv * a.z};
}

// 0x1025EC20's first step for each matrix: turned about its position so that its Z is up
void upright(core::Mat4& m) {
#pragma clang fp contract(off)
    const core::Vec3 z = row(m, 2);
    const core::Vec3 axis = crossUp(z);
    if (nullVec(axis)) return;
    const core::Vec3 a = unit(axis);
    const f32 angle = signedAngle(z, kUp, a);              // 0x10300540
    m = mulRows(m, rotationAbout(row(m, 3), a, angle));   // 0x102FF610, 0x10012790
}

// The tilt 0x1025EC20's modes 4 and 5 end with: about the ground's normal under the puppet
// (signal list 8001) or, without signal list 8002, by the slope from `from` to `to`; false
// when there's none
bool tilt(const Puppet& ground, bool noLift, core::Vec3 from, core::Vec3 to, core::Vec3& axis, f32& angle) {
#pragma clang fp contract(off)
    core::Vec3 n, s;
    if (ground.signalNow(0x1F41) && ground.groundContact(n, s)) {  // 0x10272740
        const core::Vec3 c = crossUp(n);
        if (!nullVec(c)) {
            axis = unit(c);
            angle = -signedAngle(n, kUp, axis);
            return true;
        }
    }

    if (!noLift) return false;
    const core::Vec3 d{to.x - from.x, to.y - from.y, to.z - from.z};
    const core::Vec3 v{d.x, d.y, 0.0f};
    if (!(d.y * d.y + d.x * d.x > 0.001f)) return false;
    const core::Vec3 c{d.y * kUp.z - d.z * kUp.y, d.z * kUp.x - d.x * kUp.z, 0.0f};
    if (nullVec(c)) return false;
    const f32 inv = 1.0f / std::sqrt(c.y * c.y + c.x * c.x);
    axis = {c.x * inv, c.y * inv, inv * 0.0f};
    angle = signedAngle(v, d, axis);

    return true;
}

}  // namespace

void zd_BehaviourPairedAction::configure(i32 generic, const Entity* partner, u32 update, i32 reference, i32 align,
                                         bool done, const core::Mat4& fixedFrame, f32 verticalScale) {
    // 0x100A3360 (+0x60..+0x9C the fixed alignment frame; +0xA4 = 1, 1, 1 by default)
    generic_ = generic;
    partner_ = partner ? g_AIFunctionTable->OBJ_ObjRefGet(partner->object) : nullptr;
    update_ = update;
    reference_ = reference;
    align_ = align;
    done_ = done;
    fixedFrame_ = fixedFrame;
    verticalScale_ = verticalScale;
}

i32 zd_BehaviourPairedAction::pairedUpdate(bool abort, bool player, void (*hook)(void*)) {
    // 0x10091A60 / 0x10101880
    i32 r = 0;
    auto* partner = dynamic_cast<Actor*>(zd_EntityOfRef(partner_));  // 0x10090330
    if (!partner) return 2;
    Puppet* p = owner_->puppet();
    switch (state_) {
        case 0: {
            if (player && update_ == u32(-1)) break;
            const AIManager* m = AIManager::instance();
            const u32 now = m ? m->updates() : 0;  // DAT_1038D7B4 +0x34
            if (now != update_) break;
            const zd_BehaviourRecord* rec = partner->behaviours().first(0x3D);  // 0x1025D940, 0x100A4620
            const auto* other = rec ? dynamic_cast<const zd_BehaviourPairedAction*>(rec->behaviour.get()) : nullptr;
            if (!other || other->update_ != now) break;
            if (p) {
                p->playGenericAction(generic_, false, false, 0);  // 0x1025BF90(generic, 0, 0)
                owner_->followModeSet(2);                         // +0x1A4
                p->updateDelegateSet(this, hook);                 // 0x10090BA0(this, the hook)
            }

            state_ = 1;
            break;
        }
        case 1:
            if (p && !p->actions().genericDone(generic_)) break;  // 0x1025BEA0 (true without a puppet)
            state_ = 2;
            [[fallthrough]];
        case 2:
            if (done_) r = 1;
            break;
        default:
            break;
    }

    // In states 1 and 2, pass the paired action's vertical root-motion scale to the steering.
    if (state_ == 1 || state_ == 2) {
        if (auto* human = dynamic_cast<HumanPuppet*>(p))
            human->steeringMutable().rootMotionVerticalScaleSet(verticalScale_);
        if (auto* enemy = dynamic_cast<BaseEnemy_Puppet*>(p))
            enemy->steeringMutable().rootMotionVerticalScaleSet(verticalScale_);
    }

    return abort ? 3 : r;
}

bool zd_BehaviourPairedAction::reference(core::Mat4& out) const {
    // 0x10091530 / 0x100F66D0
#pragma clang fp contract(off)
    const Puppet* p = owner_ ? owner_->puppet() : nullptr;
    if (!p) return false;
    const i32 action = p->genericLookup(generic_);  // 0x100D14C0 (−1 without a map, +0x218)
    if (action < 0) return false;
    const f32 duration = p->actionDuration(action);    // 0x102731E0
    const f32 ratio = p->actions().nodeRatio(action);  // 0x10273260
    const f32 t = ratio * duration;

    if (u32(reference_) < 4) p->actionBone(kReferenceBones[reference_], action, 0, t, out);  // 0x10273050
    return true;
}

bool zd_BehaviourPairedAction::align() {
    // 0x1025EC20
#pragma clang fp contract(off)
    const AIManager* mgr = AIManager::instance();
    const bool late = update_ + 1u < (mgr ? mgr->updates() : 0u);
    auto* partner = dynamic_cast<Actor*>(zd_EntityOfRef(partner_));
    Puppet* p = owner_->puppet();

    if (!p || !partner) return false;
    Puppet* pp = partner->puppet();
    if (!pp || !late) return false;

    // (the DLL reads the first 0x3D record's behaviour without a null check: a partner without one
    // never meets this here)
    zd_BehaviourRecord* rec = partner->behavioursMutable().first(0x3D);
    auto* other = rec ? dynamic_cast<zd_BehaviourPairedAction*>(rec->behaviour.get()) : nullptr;
    if (!other) return false;

    // Both still ask for their generic actions (0x100966E0: the puppet's +0x21C)
    if (generic_ != p->actions().generic() || other->generic_ != pp->actions().generic()) return false;
    if (p->signalNow(0x1F40) || pp->signalNow(0x1F40)) {
        align_ = 0;
        other->align_ = 0;
    }

    core::Mat4 ro, rp;
    if (!reference(ro) || !other->reference(rp) || align_ == 0) return false;
    core::Mat4 mo = p->matrix(), mp = pp->matrix();  // the objects' (vt+0x1C -> vt+0x3C)
    upright(mo);
    upright(mp);
    const core::Mat4 row_ = mulRows(ro, mo);
    core::Mat4 rpw = mulRows(rp, mp);
    switch (align_) {
        case 1:
            frame_ = rpw;
            return true;
        case 2:
            frame_ = row_;
            return true;
        case 3: {
            core::Mat4 x = matrixSlerp(row_, rpw, 0.5f);  // 0x102FEFB0

            // 0x10042BF0: the translations halfway
            const core::Vec3 a = row(row_, 3), b = row(rpw, 3);
            rowSet(x, 3, {(b.x - a.x) * 0.5f + a.x, (b.y - a.y) * 0.5f + a.y, (b.z - a.z) * 0.5f + a.z});
            frame_ = x;

            return true;
        }
        case 4: {
            if (!near3(row(row_, 1), row(rpw, 1), 0.01f) || !near3(row(row_, 2), row(rpw, 2), 0.01f)) {
                const core::Vec3 to = row(mo, 3), at = row(mp, 3);
                const f32 dx = to.x - at.x, dy = to.y - at.y;
                const f32 len = std::sqrt(dy * dy + dx * dx);

                if (len > 0.1f) {
                    const f32 inv = 1.0f / len;
                    const core::Vec3 dir{inv * dx, inv * dy, inv * 0.0f};
                    const core::Vec3 y = row(mo, 1);
                    const core::Vec3 ry = row(row_, 1), py = row(rpw, 1);
                    bool turn = 0.0f > (y.y * dir.y + y.x * dir.x) + y.z * dir.z;

                    if (!turn) turn = 0.0f > (py.y * ry.y + py.x * ry.x) + py.z * ry.z;
                    if (turn) {
                        // The partner's frame faced from it toward this one (0x102FF6F0 with its Z), its
                        // position kept, and its reference again
                        core::Vec3 rows[3];
                        frameRows(dir, row(mp, 2), rows);
                        core::Mat4 f;
                        rowSet(f, 0, rows[0]);
                        rowSet(f, 1, rows[1]);
                        rowSet(f, 2, rows[2]);
                        rowSet(f, 3, at);
                        mp = f;
                        rpw = mulRows(rp, mp);
                    }
                }
            }

            frame_ = rpw;
            const bool noLift = !p->signalNow(0x1F42) && !pp->signalNow(0x1F42);
            core::Vec3 axis;
            f32 angle = 0.0f;

            if (tilt(*pp, noLift, row(mo, 3), row(mp, 3), axis, angle))
                frame_ = mulRows(frame_, rotationAbout(row(mp, 3), axis, angle));
            return true;
        }
        case 5: {
            const core::Vec3 at = row(mo, 3), to = row(mp, 3);
            const f32 dx = to.x - at.x, dy = to.y - at.y;
            const f32 len = std::sqrt(dy * dy + dx * dx);
            bool face = false;
            core::Vec3 dir;

            if (len > 0.1f) {
                const f32 inv = 1.0f / len;
                dir = {dx * inv, dy * inv, inv * 0.0f};
                const core::Vec3 y = row(mo, 1);
                face = (y.y * dir.y + y.x * dir.x) + y.z * dir.z > 0.0f;
                if (!face) {
                    const core::Vec3 ry = row(row_, 1), py = row(rpw, 1);
                    face = 0.0f > (py.y * ry.y + py.x * ry.x) + py.z * ry.z;
                }
            }

            if (face) {
                // The object turned to face the partner where it stands (0x102FF6F0 with its Z), with
                // its reference
                core::Vec3 rows[3];
                frameRows(dir, row(mo, 2), rows);
                core::Mat4 f;
                rowSet(f, 0, rows[0]);
                rowSet(f, 1, rows[1]);
                rowSet(f, 2, rows[2]);
                rowSet(f, 3, at);
                frame_ = mulRows(ro, f);
            } else {
                // The object as its reference would be on the partner's, its position kept
                core::Mat4 y = mulRows(mulRows(mo, inverseRows(row_)), rpw);
                rowSet(y, 3, at);
                frame_ = mulRows(ro, y);
            }

            const bool noLift = !p->signalNow(0x1F42) && !pp->signalNow(0x1F42);
            core::Vec3 axis;
            f32 angle = 0.0f;

            if (tilt(*p, noLift, row(mo, 3), row(mp, 3), axis, angle))
                frame_ = mulRows(frame_, rotationAbout(row(mo, 3), axis, angle));
            return true;
        }
        case 6:
            frame_ = fixedFrame_;
            return true;  // +0x60
        default:
            return false;
    }
}

core::Mat4 zd_BehaviourPairedAction::placement(core::Mat4& before) {
    // 0x10091EB0 / 0x101061E0 up to the new matrix
#pragma clang fp contract(off)
    Puppet* p = owner_->puppet();
    core::Mat4 m = p->matrix();  // (+0x1C) vt+0x3C
    before = m;
    if (!align()) return m;      // vt+0x34
    const f32 dt = g_AIFunctionTable->TIME_GetDT();
    core::Mat4 t = frame_;       // 0x100914C0
    core::Mat4 r;

    if (!reference(r)) return m;  // vt+0x38
    const core::Mat4 a = mulRows(r, m);              // the reference in the world
    const core::Mat4 b = mulRows(m, inverseRows(a));  // the object in the reference's frame
    const f32 f = dt * 8.0f;
    f32 s = 0.0f <= f ? f : 0.0f;

    if (1.0f - f < 0.0f) s = 1.0f;
    const core::Vec3 at = row(a, 3), to = row(t, 3);
    const core::Vec3 pos{(to.x - at.x) * s + at.x, (to.y - at.y) * s + at.y, (to.z - at.z) * s + at.z};
    t = matrixSlerp(a, t, f);  // 0x102FEFB0 (by f itself)
    rowSet(t, 3, pos);

    return mulRows(b, t);
}

}  // namespace rabbids
