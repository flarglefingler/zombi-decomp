#include "VR/EyeCamera.h"

#include <cmath>

namespace Host::VR {
namespace {

constexpr f32 kGameAspect = 16.0f / 9.0f;  // the picture the game's field of view is for (0x48D2D0)

// `v` turned by the unit quaternion `q`
Gear::Vec3 rotate(const f32 q[4], Gear::Vec3 v) {
    const Gear::Vec3 axis{q[0], q[1], q[2]};
    const Gear::Vec3 twice = Gear::cross(axis, v) * 2.0f;
    return v + twice * q[3] + Gear::cross(axis, twice);
}

// `v` turned around the headset's +y by `angle`
Gear::Vec3 turn(Gear::Vec3 v, f32 angle) {
    const f32 cosine = std::cos(angle);
    const f32 sine = std::sin(angle);
    return {cosine * v.x + sine * v.z, v.y, cosine * v.z - sine * v.x};
}

Gear::Vec3 headForward(const EyePose& left, const EyePose& right) {
    return rotate(left.orientation, {0, 0, -1}) + rotate(right.orientation, {0, 0, -1});
}

}  // namespace

HeadOrigin headOriginOf(const EyePose& left, const EyePose& right) {
    HeadOrigin origin;
    origin.position = (left.position + right.position) * 0.5f;
    const Gear::Vec3 forward = headForward(left, right);
    origin.yaw = std::atan2(-forward.x, -forward.z);
    return origin;
}

void headAngles(const EyePose& left, const EyePose& right, const HeadOrigin& origin, f32& yaw, f32& pitch) {
    const Gear::Vec3 forward = headForward(left, right);
    yaw = std::atan2(-forward.x, -forward.z) - origin.yaw;
    pitch = std::atan2(forward.y, std::sqrt(forward.x * forward.x + forward.z * forward.z));
}

void turnAroundHead(HeadOrigin& origin, const EyePose& left, const EyePose& right, f32 angle) {
    const Gear::Vec3 head = (left.position + right.position) * 0.5f;
    origin.position = head - turn(head - origin.position, -angle);
}

Render::Camera eyeCamera(const Render::Camera& game, f32 heading, const EyePose& eye, const HeadOrigin& origin) {
    const Gear::Vec3 forward{std::cos(heading), std::sin(heading), 0};
    const Gear::Vec3 right{std::sin(heading), -std::cos(heading), 0};

    // The headset's axes (x right, y up, -z ahead) on the game's (Z up)
    const auto toGame = [&](Gear::Vec3 v) {
        const Gear::Vec3 level = turn(v, -origin.yaw);
        return right * level.x + Gear::Vec3{0, 0, level.y} + forward * -level.z;
    };

    Render::Camera camera = game;
    camera.position = game.position + toGame(eye.position - origin.position);
    camera.look = toGame(rotate(eye.orientation, {0, 0, -1}));
    camera.up = toGame(rotate(eye.orientation, {0, 1, 0}));

    // The off-centre projection: the centred one of the same extent, moved by the centre's offset
    const f32 width = eye.tanRight - eye.tanLeft;
    const f32 height = eye.tanUp - eye.tanDown;
    camera.gameFovY = game.gameFovY > 0 ? game.gameFovY : game.fovY;
    camera.gameAspect = kGameAspect;
    camera.fovY = 2.0f * std::atan(height * 0.5f);
    camera.aspect = width / height;
    camera.ndcOffset[0] = -(eye.tanRight + eye.tanLeft) / width;
    camera.ndcOffset[1] = -(eye.tanUp + eye.tanDown) / height;
    return camera;
}

}  // namespace Host::VR
