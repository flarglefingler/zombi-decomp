// rabbids::MiniMap's camera: above the player looking down, the player's sight up
// (docs/gameplay/minimap.md 3).
#include "Rabbids/UserInterface/GamePad/MiniMap/minimap.h"

#include "Rabbids/Library/interfaces.h"

namespace rabbids {

namespace {

// The blend's weight kept to 0..1 as the DLL does (each bound tested against the unkept value)
f32 kept(f32 t) {
    f32 w = t;
    if (t < 0.0f) w = 0.0f;
    if (1.0f - t < 0.0f) w = 1.0f;
    return w;
}

core::Vec3 lerp(const core::Vec3& from, const core::Vec3& to, f32 w) {
    return {(to.x - from.x) * w + from.x, (to.y - from.y) * w + from.y, (to.z - from.z) * w + from.z};
}

}  // namespace

void MiniMap::cameraUpdate(f32 dt) {
    // 0x101EC570
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The zoom's transition (2): its time over m_cameraZoomDuration; at its end the distance switched
    // (1 toggled, 2 cleared), else the distance's difference so far
    f32 zoom = 0.0f;
    if (state_ & 2) {
        zoomTime_ = dt / m_cameraZoomDuration + zoomTime_;
        if (1.0f <= zoomTime_) {
            state_ = (~state_ & 1u) | (state_ & ~3u);
            zoomTime_ = 0.0f;
        } else if (!(state_ & 1)) {
            zoom = (m_cameraDistanceClose - m_cameraDistanceFar) * zoomTime_;
        } else {
            zoom = (m_cameraDistanceFar - m_cameraDistanceClose) * zoomTime_;
        }
    }

    const core::Vec3 player = playerPos();   // 0x1019A150
    const core::Vec3 sight = playerSight();  // 0x1019A180
    const core::Vec3 moved{lastPlayer_.x - player.x, lastPlayer_.y - player.y, lastPlayer_.z - player.z};
    const core::Vec3 turned{lastSight_.x - sight.x, lastSight_.y - sight.y, lastSight_.z - sight.z};
    const bool hasMoved = ai.MTH_VecNullEpsilon(&moved) == 0;
    const bool hasTurned = ai.MTH_VecNullEpsilon(&turned) == 0;

    if (hasMoved) popupClose();  // 0x101EB770
    const f32 distance = (state_ & 1) ? m_cameraDistanceClose : m_cameraDistanceFar;
    if (!(state_ & 8)) {
        if (!hasMoved && !hasTurned) {
            // Left where it is, moved by the touch's scroll, at the distance above the last place; the
            // recal to come from there
            const core::Vec3 at = object->posGet();  // vt+0x18
            const core::Vec3 pos{cameraScroll_.x + at.x, cameraScroll_.y + at.y, distance + zoom + lastPlayer_.z};
            object->posSet(&pos);  // vt+0x1C
            state_ |= 0x10000;
            recalFrom_ = pos;
            recalFromSight_ = sight;
            recalTime_ = 0.0f;
        } else {
            state_ |= 8;
        }
    } else {
        core::Vec3 pos{player.x, player.y, distance + zoom + lastPlayer_.z};
        core::Vec3 up = playerSight();
        const core::Vec3 down{-0.0f, -0.0f, -1.0f};  // −DAT_1035C0E8

        if (state_ & 0x10000) {
            recalTime_ = dt / m_cameraAutoRecalDuration + recalTime_;
            if (1.0f <= recalTime_) {
                state_ &= ~0x10000u;
            } else {
                const f32 t =
                    m_cameraAutoRecalCurve ? ai.MTH_FloatCurve(m_cameraAutoRecalCurve, recalTime_) : recalTime_;
                const f32 w = kept(t);
                pos = lerp(recalFrom_, pos, w);
                up = lerp(recalFromSight_, up, w);
            }
        }

        object->posSet(&pos);                // vt+0x1C
        object->sightBankingSet(&down, &up);  // vt+0x30
    }

    lastPlayer_ = player;
    lastSight_ = sight;
}

}  // namespace rabbids
