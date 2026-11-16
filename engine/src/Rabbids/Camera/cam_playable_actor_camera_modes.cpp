// CAM_PlayableActorCamera's modes: the requests, the switches the view makes from them, the view
// relative to the puppet and the death's flag. docs/player.md, Camera, The modes.
#include "Rabbids/Camera/cam_playable_actor_camera.h"

#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Audio/Music/MusicManager.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Math/matrix.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {

// The action signal lists the view reads on the puppet's action (vt+0x64): 9000 asks for mode 2
// (request 3), 9001 for the first person
constexpr i64 kSignalThirdPerson = 9000, kSignalFirstPerson = 9001;

}  // namespace

void CAM_PlayableActorCamera::globalFrameSet(const core::Mat4& frame, bool setPosition) {
    // 0x10194570 -> 0x102FF000.
    globalAngle_ = matrixAngles(frame);
    if (setPosition && target_ && target_->puppet())
        m_Global_Offset = core::Vec3{frame.m[12], frame.m[13], frame.m[14]} - target_->puppet()->object->posGet();
}

void CAM_PlayableActorCamera::firstPersonRequest(bool noBlend) {
    // 0x101935F0
    request_ = 1;
    requestNoBlend_ = noBlend;
}

void CAM_PlayableActorCamera::thirdPersonRequest(i32 camMode) {
    // 0x10193630
    request_ = 2;
    request3_.camMode = camMode;
    requestNoBlend_ = false;
}

void CAM_PlayableActorCamera::thirdPersonRequest(const CamModeParams& params) {
    // 0x10193610 (0x10192EA0: the parameters copied)
    request_ = 3;
    request3_ = params;
}

void CAM_PlayableActorCamera::view(core::Mat4& m, f32 dt) {
    // vt+0x44 (0x10194DE0; the base's 0x10272340 does nothing). The view kept (+0x1F8)
    lastView_ = m;
    HumanPuppet* p = target_->puppet();  // the target's vt+0xC
    if (!p) return;

    // The puppet's action's signals: 9000 a request 3 (0x100F46A0's parameters with the mode 0,
    // the times 0 and −1, no focal), else 9001 a request 1 that blends back unless
    // m_ThirdToFirstBlendTime is 0
    if (p->signalNow(kSignalThirdPerson)) {
        CamModeParams q;
        q.camMode = 0;
        q.firstToThirdTime = 0.0f;
        q.thirdToFirstTime = -1.0f;
        q.focal = -1.0f;
        q.flag2C = true;
        q.flag2D = false;
        q.collide = true;
        request_ = 3;
        request3_ = q;
    } else if (p->signalNow(kSignalFirstPerson)) {
        request_ = 1;
        requestNoBlend_ = 1e-07f <= m_ThirdToFirstBlendTime;
    }

    switch (request_) {
        case 1:
            firstPersonSet(requestNoBlend_);
            break;
        case 2:
            thirdPersonSet(request3_.camMode);
            break;
        case 3:
            thirdPersonSet(request3_);
            break;
        default:
            break;
    }

    request_ = 0;

    // The view in the puppet's frame (0x1005F560, 0x10012790): the first person's kept in +0x164;
    // a third-person puppet's (kind 2) first moved by m_CamMode (thirdView), kept in +0x1A4
    core::Mat4 pm;
    p->object->matrixGetM44(&pm);  // vt+0x3C
    const core::Mat4 inv = inverseRows(pm);
    if (p->kind() == 1) {
        relFirst_ = mulRows(m, inv);
    } else if (p->kind() == 2) {
        thirdView(m, *p, pm, dt);
        relThird_ = mulRows(m, inv);
    }

    // The mode's change: at once when there's no blend (back in the first person: the view from
    // +0x164 again, m_CamMode 0, +0x2C cleared); during a blend, +0x40 is the first person's view
    // through the puppet's matrix (toward mode 2) or +0x1A4's (back; the identity in the first
    // person, so the puppet's own matrix), and the change completes the frame after the blend has
    // run out. With no way-back time the two swap, so the blend's factor 0 lands on the view
    if (mode_ == prevMode_) return;
    if (blend_ == 0.0f) {
        if (mode_ == 1) {
            m = mulRows(relFirst_, pm);
            lastView_ = m;
            camMode_ = 0;
            CAM_BaseCamera::contextSet(0);  // 0x10190A00
            flag1EC_ = false;
        }

        prevMode_ = mode_;
        return;
    }

    if (mode_ == 2) {
        blendFrom_ = mulRows(relFirst_, pm);
        return;
    }

    if (mode_ == 1) {
        blendFrom_ = mulRows(relThird_, pm);
        m = mulRows(relFirst_, pm);
        if (blendTime_ < 1e-07f) {
            const core::Mat4 s = blendFrom_;
            blendFrom_ = m;
            m = s;
        }

        lastView_ = m;
        if (flag1EC_) {
            CAM_BaseCamera::contextSet(0);  // 0x10190A00
            flag1EC_ = false;
        }
    }
}

void CAM_PlayableActorCamera::firstPersonSet(bool noBlend) {
    // 0x10192FE0: from the identity back to the focal kept at the switch (+0x23C) over
    // m_ThirdToFirstBlendTime, by m_ThirdToFirstBlendFactor
    if (mode_ == 1) return;
    blendStart(core::Mat4{}, m_ThirdToFirstBlendTime, savedFocal_, m_ThirdToFirstBlendFactor);
    mode_ = 1;
    prevMode_ = 2;
    flag1EC_ = !noBlend;
    flag1ED_ = false;
}

void CAM_PlayableActorCamera::thirdPersonSet(i32 camMode) {
    // 0x101934B0: the focal kept for the way back; the mode's focal (none for 4 and the others),
    // the lag cleared for 0, 3 and 4; the data's blend times; the blend toward the mode's focal over
    // m_FirstToThirdBlendTime, by m_FirstToThirdBlendFactor
    if (mode_ == 2) return;
    savedFocal_ = focaleCurrent;
    f32 f = -1.0f;
    bool lag = false;

    switch (camMode) {
        case 0:
            f = m_Attached_To_Bone_Focale;
            lag = true;
            break;
        case 1:
            f = m_Look_To_Aim_Focale;
            break;
        case 2:
            f = m_Local_Offset_Focale;
            break;
        case 3:
            f = m_Global_Offset_Focale;
            lag = true;
            break;
        case 4:
            lag = true;
            break;
        default:
            break;
    }

    if (lag) lag_[0] = lag_[1] = 0.0f;  // DAT_1039A3BC, DAT_1039A3C0
    m_ThirdToFirstBlendTime = thirdToFirstTime0_;
    m_FirstToThirdBlendTime = firstToThirdTime0_;
    blendStart(core::Mat4{}, firstToThirdTime0_, f, m_FirstToThirdBlendFactor);
    mode_ = 2;
    prevMode_ = 1;
    flag1EC_ = false;
    flag1ED_ = false;
    collide_ = true;
    CAM_BaseCamera::contextSet(1);  // 0x10190A00
    camMode_ = camMode;
    thirdPersonEnd();
}

void CAM_PlayableActorCamera::thirdPersonSet(const CamModeParams& q) {
    // 0x10193060: the same with the parameters' times, focal, offsets and flags
    if (mode_ == 2) return;
    savedFocal_ = focaleCurrent;
    f32 f = q.focal;

    if (f < 0.0f) {
        switch (q.camMode) {
            case 0:
                f = m_Attached_To_Bone_Focale;
                break;
            case 1:
                f = m_Look_To_Aim_Focale;
                break;
            case 2:
                f = m_Local_Offset_Focale;
                break;
            case 3:
                f = m_Global_Offset_Focale;
                break;
            case 4:
                f = m_Attached_To_Object_Focale;
                break;
            case 5:
                f = m_CustomCam_Focale;
                break;
            default:
                break;
        }
    }

    m_FirstToThirdBlendTime = q.firstToThirdTime < 0.0f ? firstToThirdTime0_ : q.firstToThirdTime;
    m_ThirdToFirstBlendTime = q.thirdToFirstTime < 0.0f ? thirdToFirstTime0_ : q.thirdToFirstTime;
    camMode_ = q.camMode;
    bool lag = false;

    switch (q.camMode) {
        case 0:
            m_Attached_To_Bone_Offset = q.offset;
            lag = true;
            break;
        case 1:
            m_Look_To_Aim_Offset = q.offset;
            break;
        case 2:
            m_Local_Offset = q.offset;
            localAngle_ = q.angle;
            break;
        case 3:
            m_Global_Offset = q.offset;
            globalAngle_ = q.angle;
            lag = true;
            break;
        case 4:
            followed_ = q.object;
            lag = true;
            break;  // 0x1000B810 on +0x138
        case 5:
            customSet(q);
            lag = true;
            break;
        default:
            break;
    }

    if (lag) lag_[0] = lag_[1] = 0.0f;
    blendStart(core::Mat4{}, m_FirstToThirdBlendTime, f, m_FirstToThirdBlendFactor);
    mode_ = 2;
    prevMode_ = 1;
    flag1EC_ = !q.flag2C;
    flag1ED_ = q.flag2D;
    collide_ = q.collide;
    CAM_BaseCamera::contextSet(1);  // 0x10190A00
    thirdPersonEnd();
}

void CAM_PlayableActorCamera::thirdPersonEnd() {
    // The target's puppet's actor's (vt+0xAC -> vt+0x12C) m_Rumble_Decorpo (+0xB28) to the pads'
    // rumble (0x10194510: the AI manager's +0x90, 0x102BE6B0).
    if (target_) target_->rumbleDecorpo();
}

void CAM_PlayableActorCamera::deadSet(bool dead) {
    // 0x10191E10. When it becomes set, unless the game flags' bit 6 ([DAT_10379E8C+0x10CC]+0x84,
    // multiplayer): the players list's sound helper (+0x11A4, on m_LoadingSoundBank) plays its item
    // 10 (0x1003A180(10, 0, 0, 0, 0, −1, 0)), and the music 0x29 (Mus_Endure_SafeHouse_Outro.set)
    // is asked for (0x102BBA80 on the AI manager's +0x88: priority 4000, 4000, at the zero vector
    // DAT_1039A3B0). In the Nightmare (the game flow's map +0xA8 at 0x68) only the music, 0x41
    // (Mus_Escape_Nightmare_Part2_Outro.set). [I] Without a game flow the flags are taken as clear
    if (dead_ == dead) return;
    dead_ = dead;
    if (!dead_) return;
    const GameFlow* gf = GameFlow::instance();
    if (gf && (gf->flags() & GameFlow::kFlagMultiplayer)) return;
    i32 music = 0x29;
    if (gf && gf->mapId() == 0x68) {
        music = 0x41;
    } else if (PlayerManager* pm = PlayerManager::instance()) {
        pm->loadingSounds().playItem(10, false, nullptr, 0, false, i64(0xFFFFFFFFu));
    }

    if (MusicManager* mm = MusicManager::instance()) mm->play(music, 4000, 4000, core::Vec3{});
}

}  // namespace rabbids
