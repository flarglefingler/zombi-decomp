// CAM_PlayableActorCamera's third-person views: 0x10194DE0's part for a puppet of kind 2, the view
// m_CamMode makes from the puppet's head frame (CamBox) and object, and the lag the pad's look
// gives it. docs/player.md, Camera, The third person's views.
#include "Rabbids/Camera/cam_playable_actor_camera.h"

#include <cmath>

#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Math/matrix.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Puppet/human_puppet.h"
#include "Rabbids/Math/vector.h"

#pragma clang fp contract(off)

namespace rabbids {

namespace {

// 0x10300440: the rows X, Y, Z set (their w 0), the translation kept, m[15] 1
void rotationSet(core::Mat4& m, const core::Vec3 rows[3]) {
    for (int k = 0; k < 3; k++) {
        m.m[4 * k] = rows[k].x;
        m.m[4 * k + 1] = rows[k].y;
        m.m[4 * k + 2] = rows[k].z;
        m.m[4 * k + 3] = 0.0f;
    }

    m.m[15] = 1.0f;
}

}  // namespace

void CAM_PlayableActorCamera::thirdView(core::Mat4& m, HumanPuppet& p, const core::Mat4& pm, f32 dt) {
    // 0x10194DE0 (kind 2), by m_CamMode (+0xD4). `m` is the head frame (vt+0x15C, CamBox), `pm` the
    // puppet object's matrix
    switch (camMode_) {
        case 0: {
            // Attached to the bone: the head frame, the way back's start (+0x1A4 through the puppet)
            // on the frame the first person comes back with +0x1EC; the lag
            if (mode_ != prevMode_ && mode_ == 1 && flag1EC_) m = mulRows(relThird_, pm);
            lastView_ = m;  // 0x10044650
            lagApply(m, p, dt);

            break;
        }
        case 1: {
            // Look to aim: the frame of the look and its up (vt+0xFC, vt+0x100; 0x102FF6F0), placed
            // at the object's position moved by m_Look_To_Aim_Offset along the frame's X, the
            // object's sight turned 0.9 of the way to the look, and the object's Z (no lag)
            const core::Vec3 look = p.look();
            const core::Vec3 up = p.lookUp();
            core::Vec3 rows[3];

            frameRows(look, up, rows);
            rotationSet(m, rows);
            const core::Vec3 sight = vecSlerp(p.object->sightGet(), look, 0.9f, true);  // 0x103006B0
            (void)vecSlerp(p.object->bankingGet(), up, 0.9f, true);  // (its result isn't read)
            const core::Vec3 z = p.object->bankingGet();  // vt+0x34
            const core::Vec3 pos = p.object->posGet();    // vt+0x18
            const core::Vec3 o = m_Look_To_Aim_Offset;
            const core::Vec3 x = rows[0];

            m.m[12] = z.x * o.z + ((x.x * o.x + pos.x) + sight.x * o.y);
            m.m[13] = z.y * o.z + ((pos.y + x.y * o.x) + sight.y * o.y);
            m.m[14] = z.z * o.z + ((pos.z + x.z * o.x) + sight.z * o.y);
            break;
        }
        case 2: {
            // A local offset: m_Local_Angle's rotation (0x102FF2B0) through the object's matrix, the
            // position moved by m_Local_Offset along the result's axes (no lag)
            m = mulRows(eulerRotation(localAngle_), pm);
            const core::Vec3 o = m_Local_Offset;
            const f32* r = m.m;
            const f32 tx = r[8] * o.z + (o.x * r[0] + r[4] * o.y);
            const f32 ty = r[9] * o.z + (r[1] * o.x + r[5] * o.y);
            const f32 tz = r[10] * o.z + (r[2] * o.x + r[6] * o.y);

            m.m[12] = tx + m.m[12];
            m.m[13] = m.m[13] + ty;
            m.m[14] = m.m[14] + tz;
            break;
        }
        case 3: {
            // A global offset: the object's position moved by m_Global_Offset, m_Global_Angle's
            // rotation; the lag
            const core::Vec3 t{m_Global_Offset.x + pm.m[12], m_Global_Offset.y + pm.m[13],
                               m_Global_Offset.z + pm.m[14]};
            m = eulerRotation(globalAngle_);
            m.m[12] = t.x;
            m.m[13] = t.y;
            m.m[14] = t.z;
            lastView_ = m;
            lagApply(m, p, dt);

            break;
        }
        case 4: {
            // Attached to an object (+0x138, while it's there: 0x100247C0): its matrix; the lag
            if (followed_) followed_->matrixGetM44(&m);
            lastView_ = m;
            lagApply(m, p, dt);

            break;
        }
        case 5: {
            // The custom camera: its skeleton's camera bone (0x9CC8DB4C) through its object's
            // matrix; the lag; its time
            if (customSkeleton_ && custom_) {
                core::Mat4 c;
                custom_->matrixGetM44(&c);
                g_AIFunctionTable->SKL_OwnerGet(customSkeleton_, 0x9CC8DB4C, &m);
                m = mulRows(m, c);
            }

            lastView_ = m;
            lagApply(m, p, dt);
            customTime_ = customTime_ + dt;
            break;
        }
        default:
            break;
    }
}

void CAM_PlayableActorCamera::lagApply(core::Mat4& m, HumanPuppet& p, f32 dt) {
    // 0x10194DE0's lag: with +0x1ED the puppet's actor's (+0xBC -> vt+0xAC -> vt+0x12C) pad look
    // (+0xC24, +0xC28), else none (DAT_1039A3B0); each side scaled by its limit (+0x154 left,
    // +0x158 right, +0x15C down, +0x160 up: a negative input by its absolute value)
    f32 x = 0.0f, y = 0.0f;
    if (flag1ED_)
        if (const auto* a = dynamic_cast<const PlayableActor*>(p.entity())) {
            const core::Vec3 in = a->rawLook();
            x = in.x;
            y = in.y;
        }
    x = x < 0.0f ? std::fabs(x) * limits_[0] : limits_[1] * x;
    y = y < 0.0f ? std::fabs(y) * limits_[2] : limits_[3] * y;
    const f32 k = dt * 3.3f;
    lag_[0] = (x * -1.0f - lag_[0]) * k + lag_[0];  // +0x1F0
    lag_[1] = (y - lag_[1]) * k + lag_[1];          // +0x1F4
    rotateWorldZ(m, lag_[0]);  // 0x10195BE0
    rotateLocalX(m, lag_[1]);  // 0x10024A40
}

}  // namespace rabbids
