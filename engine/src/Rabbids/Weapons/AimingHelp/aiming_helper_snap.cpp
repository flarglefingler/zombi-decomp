#include <bit>
#include <cmath>

#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Weapons/AimingHelp/aiming_helper.h"
#include "Rabbids/Math/vector.h"

namespace rabbids {

namespace {

// The initial bounds of the lowest and highest bone: 0x10320964 (3.402822e+38) and 0x1032ECF0 (its negative)
constexpr f32 kBoundsMax = std::bit_cast<f32>(0x7F7FFFF8u);

// How far past the bones' screen points the span's sides go (0x103212C8)
constexpr f32 kSpanExtension = 1.2f;

// The horizontal line through the crosshair runs from 1 left of the span's centre to 1 right of it (0x103193E0)
constexpr f32 kLineHalfLength = 1.0f;

// The bone every side of the span starts from, on the screen
constexpr size_t kPivotBone = 1;

// The helper's snap bones (m_ShapeSnapBones: four, the last handled like the first three)
constexpr size_t kBoneCount = 4;

// A vector turned by the 3 × 3 of the object's matrix (its rows the axes, a vector times it as a row), each
// component the x term plus the y term, plus the z term
core::Vec3 rotateByAxes(const core::Mat4& frame, core::Vec3 v) {
    const f32* m = frame.m;
    return {(m[0] * v.x + m[4] * v.y) + m[8] * v.z, (m[1] * v.x + m[5] * v.y) + m[9] * v.z,
            (m[2] * v.x + m[6] * v.y) + m[10] * v.z};
}

// A point of the object's frame in the world: turned by the axes, then the matrix's translation (m[12..14]) added
core::Vec3 toWorld(const core::Mat4& frame, core::Vec3 v) {
    const core::Vec3 turned = rotateByAxes(frame, v);
    return {frame.m[12] + turned.x, frame.m[13] + turned.y, frame.m[14] + turned.z};
}

// The end of the side that starts at the pivot and goes through `bone`, past it by kSpanExtension
core::Vec2 sideEnd(core::Vec2 pivot, core::Vec2 bone) {
    const f32 dx = bone.x - pivot.x;
    const f32 dy = bone.y - pivot.y;
    return {pivot.x + dx * kSpanExtension, pivot.y + dy * kSpanExtension};
}

}  // namespace

void AimingHelper::snapVector(core::Vec2* out, core::Vec2 point, i32 viewIndex) const {
    // 0x102B2750 (thiscall, ret 0xC: out, a pointer to the point, the view as an integer pushed with 0): the
    // object's matrix (vt+0x3C: rows X, Y, Z and the translation) first, 0x102B27BF..0x102B27CE
    core::Mat4 frame;
    object->matrixGetM44(&frame);
    snapVectorOf(out, point, viewIndex, m_ShapeSnapBones, m_ShapeSnapBoneOffSet, frame);
}

void AimingHelper::snapVectorOf(core::Vec2* out, core::Vec2 point, i32 viewIndex, const std::array<SnapBone, 4>& bones,
                                const f32 (&boneOffset)[2], const core::Mat4& frame) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // 0x102B2765..0x102B27BD: the view's position, horizon, sight and banking
    core::Vec3 viewPosition, horizon, sight, banking;
    ai.CAM_ViewPosGet(viewIndex, &viewPosition);
    ai.CAM_ViewHorizonGet(viewIndex, &horizon);

    // The sight is fetched and never read again (original dead call)
    ai.CAM_ViewSightGet(viewIndex, &sight);
    ai.CAM_ViewBankingGet(viewIndex, &banking);

    // 0x102B27D1..0x102B29DF: the four snap bones. Each one with a name: the lowest and the highest of them (by
    // the bone's z, the first to be lower or higher taking it), their positions' sum weighted by the bones'
    // factors, and the bone's place in the world projected to the screen
    core::Vec3 lowBone{0.0f, 0.0f, kBoundsMax};    // [ebp-0x38]: 0x102B2806..0x102B2814
    core::Vec3 highBone{0.0f, 0.0f, -kBoundsMax};  // [ebp-0x2c]: 0x102B2819..0x102B2827
    core::Vec3 weighted{};                         // the zero vector (0x1039A3B0): the sum of position × factor

    // [I] zero where the original leaves the slot of a bone without a name uninitialised on the stack
    core::Vec3 boneScreen[kBoneCount] = {};        // [ebp-0x160]: each bone's CAM_View3Dto2D, 12 bytes apart
    for (size_t k = 0; k < kBoneCount; k++) {
        const SnapBone& bone = bones[k];
        if (bone.id == 0) continue;  // 0x102B2845
        if (bone.position.z < lowBone.z) lowBone = bone.position;     // 0x102B284F..0x102B2864
        if (highBone.z < bone.position.z) highBone = bone.position;   // 0x102B2867..0x102B2878

        // 0x102B287B..0x102B28AB: the weighted sum (x, then y, then z, each the product plus the sum)
        weighted.x = bone.position.x * bone.factor + weighted.x;
        weighted.y = bone.position.y * bone.factor + weighted.y;
        weighted.z = bone.position.z * bone.factor + weighted.z;

        // 0x102B28AE..0x102B29A4: the bone in the world, and where it falls on the screen
        const core::Vec3 world = toWorld(frame, bone.position);
        ai.CAM_View3Dto2D(viewIndex, &world, &boneScreen[k]);
    }

    // 0x102B29DF..0x102B2C58: the lowest bone lowered by m_ShapeSnapBoneOffSet's first number and the highest
    // raised by its second (z only), the three points (those two and the weighted one) through the matrix into
    // the world
    lowBone.z = lowBone.z - boneOffset[0];
    highBone.z = boneOffset[1] + highBone.z;
    const core::Vec3 lowWorld = toWorld(frame, lowBone);
    const core::Vec3 highWorld = toWorld(frame, highBone);
    const core::Vec3 centre = toWorld(frame, weighted);

    // 0x102B2C58..0x102B2CFA: the span's ends on the line through the centre along the banking (the vertical
    // axis of the view's frame): the lowest and highest points projected onto it
    const core::Vec3 lineEnd{banking.x + centre.x, banking.y + centre.y, banking.z + centre.z};
    const core::Vec3 lowOnAxis = projectOnLine(lowWorld, centre, lineEnd);
    const core::Vec3 highOnAxis = projectOnLine(highWorld, centre, lineEnd);

    // 0x102B2CFF..0x102B2D1B: the centre on the screen: its x, the crosshair's y, its depth
    core::Vec3 centre2D;
    ai.CAM_View3Dto2D(viewIndex, &centre, &centre2D);
    core::Vec3 target{centre2D.x, point.y, centre2D.z};  // [ebp-0x50]: the crosshair's height on the span's line

    // 0x102B2D2D..0x102B2DB1: the ends on the screen (and out and in of the screen's space again: the results
    // of the CAM_View2Dto3D calls land in the ends and are never read again, original dead calls)
    core::Vec3 low2D, high2D;
    ai.CAM_View3Dto2D(viewIndex, &lowOnAxis, &low2D);
    core::Vec3 lowBack;
    ai.CAM_View2Dto3D(viewIndex, &low2D, &lowBack);
    ai.CAM_View3Dto2D(viewIndex, &highOnAxis, &high2D);
    core::Vec3 highBack;
    ai.CAM_View2Dto3D(viewIndex, &high2D, &highBack);

    // 0x102B2DB3..0x102B2DF1: the crosshair's height kept between the ends' (above the low end it goes to the
    // low end's y, below the high end's to the high end's); either one is the pitch's flag
    bool pitchClamped = false;  // [ebp+0x13] (the argument slot's top byte)
    if (target.y > low2D.y) {
        target.y = low2D.y;
        pitchClamped = true;
    }

    if (high2D.y > target.y) {
        target.y = high2D.y;
        pitchClamped = true;
    }

    // 0x102B2DF1..0x102B3048: the target's x: the horizontal line through the (clamped) height, a unit left of
    // the centre to a unit right of it, crossed with the span's three sides, all from the pivot bone (1) out
    // through bone 0, 2 and 3, 1.2 times as far. Bone 0's side first, from its far end to the pivot; bones 2's
    // and 3's from the pivot out. The first side's cross is the target; else the second's (or the centre's x),
    // the third's replacing it when it is nearer the crosshair's x
    const core::Vec2 lineLeft{centre2D.x - kLineHalfLength, target.y};
    const core::Vec2 lineRight{centre2D.x + kLineHalfLength, target.y};
    const core::Vec2 pivot{boneScreen[kPivotBone].x, boneScreen[kPivotBone].y};
    const core::Vec2 bone0{boneScreen[0].x, boneScreen[0].y};
    const core::Vec2 bone2{boneScreen[2].x, boneScreen[2].y};
    const core::Vec2 bone3{boneScreen[3].x, boneScreen[3].y};
    core::Vec2 cross;

    if (segmentCross2D(&cross, lineLeft, lineRight, sideEnd(pivot, bone0), pivot)) {  // 0x102B2E84..0x102B2EA3
        target.x = cross.x;
    } else {
        target.x = centre2D.x;  // [ebp+0xc]

        // 0x102B2EBE..0x102B2F5D
        if (segmentCross2D(&cross, lineLeft, lineRight, pivot, sideEnd(pivot, bone2))) target.x = cross.x;

        // 0x102B2F73..0x102B3043
        if (segmentCross2D(&cross, lineLeft, lineRight, pivot, sideEnd(pivot, bone3)) &&
            std::fabs(point.x - cross.x) < std::fabs(point.x - target.x)) {
            target.x = cross.x;
        }
    }

    // 0x102B3048..0x102B3092: the target and the crosshair (the point's x and y at the centre's depth) back
    // from the screen into the world
    core::Vec3 targetWorld;
    ai.CAM_View2Dto3D(viewIndex, &target, &targetWorld);
    const core::Vec3 crosshair2D{point.x, point.y, centre2D.z};
    core::Vec3 crosshairWorld;
    ai.CAM_View2Dto3D(viewIndex, &crosshair2D, &crosshairWorld);

    // 0x102B3092..0x102B3125: from the view's position to each
    const core::Vec3 toCrosshair{crosshairWorld.x - viewPosition.x, crosshairWorld.y - viewPosition.y,
                                 crosshairWorld.z - viewPosition.z};
    const core::Vec3 toTarget{targetWorld.x - viewPosition.x, targetWorld.y - viewPosition.y,
                              targetWorld.z - viewPosition.z};

    // 0x102B3125..0x102B3168: the yaw: both taken onto the plane of the banking, the angle from the crosshair's
    // to the target's about it
    const core::Vec3 crosshairFlat = projectOnPlane(toCrosshair, banking);
    const core::Vec3 targetFlat = projectOnPlane(toTarget, banking);
    out->x = vecAngle(crosshairFlat, targetFlat, banking);

    // 0x102B3168..0x102B31C8: the pitch, the same about the horizon, when the height was clamped; else 0
    if (!pitchClamped) {
        out->y = 0.0f;
        return;
    }

    const core::Vec3 crosshairSide = projectOnPlane(toCrosshair, horizon);
    const core::Vec3 targetSide = projectOnPlane(toTarget, horizon);
    out->y = vecAngle(crosshairSide, targetSide, horizon);
}

}  // namespace rabbids
