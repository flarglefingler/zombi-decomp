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

// The headset's axes (x right, y up, -z ahead) on the game's (Z up)
struct ToGame {
    f32 originYaw;
    Gear::Vec3 forward, right, up;

    ToGame(ViewHeading heading, const HeadOrigin& origin)
        : originYaw(origin.yaw), right{std::sin(heading.yaw), -std::cos(heading.yaw), 0} {
        const Gear::Vec3 level{std::cos(heading.yaw), std::sin(heading.yaw), 0}, above{0, 0, 1};
        const f32 cosine = std::cos(heading.pitch), sine = std::sin(heading.pitch);
        forward = level * cosine + above * sine;
        up = above * cosine - level * sine;
    }

    Gear::Vec3 operator()(Gear::Vec3 v) const {
        const Gear::Vec3 level = turn(v, -originYaw);
        return right * level.x + up * level.y + forward * -level.z;
    }
};

Gear::Vec3 headForward(const EyePose& left, const EyePose& right) {
    return rotate(left.orientation, {0, 0, -1}) + rotate(right.orientation, {0, 0, -1});
}

}  // namespace

Gear::Vec3 turned(const Pose& pose, Gear::Vec3 direction) { return rotate(pose.orientation, direction); }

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

Gear::Mat4 placeInGame(Gear::Vec3 at, ViewHeading heading, const Pose& pose, const HeadOrigin& origin) {
    const ToGame toGame(heading, origin);
    const Gear::Vec3 columns[4] = {
        toGame(rotate(pose.orientation, {1, 0, 0})), toGame(rotate(pose.orientation, {0, 0, -1})),
        toGame(rotate(pose.orientation, {0, 1, 0})), at + toGame(pose.position - origin.position)};
    Gear::Mat4 place;
    for (int column = 0; column < 4; ++column) {
        place.m[column * 4] = columns[column].x;
        place.m[column * 4 + 1] = columns[column].y;
        place.m[column * 4 + 2] = columns[column].z;
    }

    return place;
}

Render::Camera eyeCamera(const Render::Camera& game, ViewHeading heading, const EyePose& eye,
                         const HeadOrigin& origin) {
    const ToGame toGame(heading, origin);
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
