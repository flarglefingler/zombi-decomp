#include "Rabbids/UserInterface/GamePad/MountedWeapon/app_mounted_weapon.h"

#include "Rabbids/Library/interfaces.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "Rabbids/Gameplay/MountedWeapon/mounted_weapon.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Puppet/human_puppet.h"
#include "Rabbids/Math/vector.h"

namespace rabbids {

void AppMountedWeapon::bodyBlend() {
    // 0x1020D1F0: these are raw puppet actions, not generic-action-map IDs.
    HumanPuppet* human = player_ && player_->actor ? player_->actor->puppet() : nullptr;
    if (!human || !weapon_) return;
    const i32 action = firing_ ? 0x179 : 0x178;
    Puppet* puppet = human->puppetOfKind(0);
    if (!puppet) return;
    if (human->actions().action() != action) {
        human->playAction(action, false, false, 0);  // 0x1025BF60 -> vt+0x128
        return;
    }

    const auto& ai = *g_AIFunctionTable;
    core::Mat4 local, global;
    ai.SKL_LocalGet(weapon_->skeleton_, 0x4CA613DD, &local);
    ai.SKL_GlobalGet(weapon_->skeleton_, 0x4CA613DD, &global);
    const core::Vec3 initialWorld{weapon_->barrelWorldSight_.x, weapon_->barrelWorldSight_.y, 0};
    const core::Vec3 currentWorld{global.at(0, 1), global.at(1, 1), 0};
    const f32 yaw = -vecAngle(initialWorld, currentWorld, {0, 0, 1});
    const core::Vec3 initialLocal{0, weapon_->barrelSight_.y, weapon_->barrelSight_.z};
    const core::Vec3 currentLocal{0, local.at(1, 1), local.at(2, 1)};
    const f32 pitch = vecAngle(initialLocal, currentLocal, {1, 0, 0});
    const f32 horizontal = weapon_->maxHorizontalAngle_ * 0.017453292f;
    const f32 vertical = weapon_->maxVerticalAngle_ * -0.017453292f;
    const f32 slope = vertical / horizontal;
    core::Vec3 a, b;
    i32 quadrant;

    if (-slope * yaw < pitch) {
        if (pitch <= slope * yaw) {
            quadrant = 2;
            a = {horizontal, vertical, 0};
            b = {horizontal, -vertical, 0};
        } else {
            quadrant = 3;
            a = {horizontal, -vertical, 0};
            b = {-horizontal, -vertical, 0};
        }
    } else if (slope * yaw <= pitch) {
        quadrant = 4;
        a = {-horizontal, -vertical, 0};
        b = {-horizontal, vertical, 0};
    } else {
        quadrant = 1;
        a = {-horizontal, vertical, 0};
        b = {horizontal, vertical, 0};
    }

    std::array<f32, 5> weights{};
    const core::Vec3 aim{yaw, pitch, 0};
    if (core::dot(a, a) == 0 || core::dot(b, b) == 0 || core::dot(aim, aim) == 0 ||
        (std::fabs(yaw / horizontal) <= 0.001f && std::fabs(pitch / vertical) <= 0.001f)) {
        weights[0] = 1;
    } else {
        const f32 area = core::length(core::cross(a, b)) * 0.5f;
        if (area != 0) {
            const f32 areaA = core::length(core::cross(a, aim)) * 0.5f;
            const f32 areaB = core::length(core::cross(b, aim)) * 0.5f;
            weights[0] = (area - (areaB + areaA)) / area;
            switch (quadrant) {
                case 1:
                    weights[4] = areaB / area;
                    weights[3] = areaA / area;
                    break;
                case 2:
                    weights[1] = areaB / area;
                    weights[4] = areaA / area;
                    break;
                case 3:
                    weights[2] = areaB / area;
                    weights[1] = areaA / area;
                    break;
                case 4:
                    weights[2] = areaA / area;
                    weights[3] = areaB / area;
                    break;
            }
        }
    }

    for (i32 i = 0; i < 5; ++i) puppet->actionVariableSet(action, i, std::max(0.0f, weights[i]));
}

}  // namespace rabbids
