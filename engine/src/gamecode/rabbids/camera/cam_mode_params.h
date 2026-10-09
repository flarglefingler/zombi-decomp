#pragma once

#include <vector>

#include "abi/handles.h"
#include "core/math.h"

// The parameters of the player camera's switch to a third-person mode by request 3 (0x10193610;
// rabbids::CAM_PlayableActorCamera, cam_playable_actor_camera.h): the block 0x100F46A0 makes (these
// defaults; 0x100F4F50 lets its object reference go) and 0x10192EA0 copies into the camera's
// +0x27C. Negative times and focal take the camera's own. docs/player.md, Camera, The modes.
namespace rabbids {

struct zd_CamModeParams {
    i32 camMode = 1;               // +0: m_CamMode's values (0 attached to the bone .. 5 custom)
    f32 firstToThirdTime = 0;      // +4
    f32 thirdToFirstTime = 0;      // +8
    f32 focal = -1;                // +0xC
    core::Vec3 offset{};           // +0x10: the mode's offset (modes 0 to 3)
    core::Vec3 angle{};            // +0x1C: the mode's angle (modes 2 and 3)
    zd_OBJ* object = nullptr;      // +0x28: the object of modes 4 (followed) and 5 (the custom camera's)
    bool flag2C = true;            // +0x2C: the camera's +0x1EC is its negation
    bool flag2D = false;           // +0x2D: the camera's +0x1ED (the view's lag follows the pad)
    std::vector<i32> actions;      // +0x30 (+0x34 its data, +0x38 its count): the custom camera's
    core::Mat4 matrix;             // +0x40: the custom camera's frame in the object's
    bool collide = true;           // +0x80: the camera's +0x238
};

// 0x100F5290: a block for the custom camera (mode 5) on `object`, its frame `matrix` there, its
// times, focal and flags, and its actions by `actionSet`: a hundred g (0 to 10) with 0 gives the
// four actions 20 g + 1 to 20 g + 4, with 1 to 4 that one of them (behaviour 0x43's 0: 1 to 4);
// any other none
zd_CamModeParams zd_CamModeParamsCustom(zd_OBJ* object, i32 actionSet, const core::Mat4& matrix, f32 firstToThird,
                                        f32 thirdToFirst, f32 focal, bool flag2C, bool flag2D, bool collide);

}  // namespace rabbids
