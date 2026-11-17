#include "Rabbids/Weapons/AimingHelper.h"

#include <bit>
#include <cmath>
#include <cfloat>
#include <algorithm>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Abi/Physics.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"

// AimingHelper.cpp: the player's aim assist (docs/gameplay/firearms.md 7.4). Two classes:
//   AimingHelper      (rabbids::AimingHelper) one per target body: tests its screen shape against the crosshair
//                     (record), checks the clear line of sight to it (lineOfSight) and works out the snap that
//                     carries the crosshair onto its bones' span (snapVector)
//   AimingHelpManager (rabbids::AimingHelpManager) lists the helpers, picks the best target and the best snap
//                     target each frame (aimingUpdate) and holds the look stick's and the strafe's curves
// ObjOwner (rabbids::ObjOwner, header only) names the owner of an object, which the line of sight follows.
// Was: aiming_helper.cpp, aiming_helper_sight.cpp, aiming_helper_snap.cpp, AimingHelpManager.cpp.
// The unit is built with -ffp-contract=off (engine/CMakeLists.txt): its expressions keep their shape.

namespace Rabbids {

namespace {

// How many snap bones a helper has (m_ShapeSnapBones: four, the last handled like the first three)
constexpr size_t kBoneCount = 4;

// How many numbers m_ShapeSnapBoneOffSet holds: the lowest bone's drop, then the highest bone's rise
constexpr size_t kBoneOffsetCount = 2;

// The ellipse's test (0x102B2050): the size is taken to 0.7071 of itself (1 / sqrt 2) to reach the corner along the
// view's right plus up, and a radius under 0.0001 on the screen is no hit
constexpr f32 kEllipseCornerScale = 0.70710677f;
constexpr f32 kEllipseRadiusMin = 0.0001f;

// The ray's query mask for the bones' points (0x102B3678: +0x10 = 0x801, +0x14 = 0)
constexpr u32 kBoneRayMask = 0x801;

// How many of the two rays may be blocked for the helper to be kept (0x102B3772: below 2)
constexpr int kBlockedMax = 1;

// The initial bounds of the lowest and highest bone: 0x10320964 (3.402822e+38) and 0x1032ECF0 (its negative)
constexpr f32 kBoundsMax = std::bit_cast<f32>(0x7F7FFFF8u);

// How far past the bones' screen points the span's sides go (0x103212C8)
constexpr f32 kSpanExtension = 1.2f;

// The horizontal line through the crosshair runs from 1 left of the span's centre to 1 right of it (0x103193E0)
constexpr f32 kLineHalfLength = 1.0f;

// The bone every side of the span starts from, on the screen
constexpr size_t kPivotBone = 1;

// The manager's best distance before any helper is tested (the largest float, FLT_MAX)
constexpr f32 kDistanceNone = 3.4028235e+38f;

}  // namespace

AimingHelper::AimingHelper(const reflx::View& values) {
    // 0x102B3B80's fields (the constructor 0x102B1E10 zeroes the record and the curves)
    const Tuning tuning(values, kClassName);
    m_HelperShape = tuning.readInt("m_HelperShape");
    m_HelperShapeSize = tuning.readVec3("m_HelperShapeSize");
    m_HelperShapePosition = tuning.readVec3("m_HelperShapePosition");
    m_DistanceFactorCurve = curveGet(tuning.readKey("m_DistanceFactorCurve"));
    m_DistanceScaleCurve_X = curveGet(tuning.readKey("m_DistanceScaleCurve_X"));
    m_DistanceScaleCurve_Y = curveGet(tuning.readKey("m_DistanceScaleCurve_Y"));
    m_ShapeFactorCurve = curveGet(tuning.readKey("m_ShapeFactorCurve"));
    m_ShapeAimingScale = tuning.readVec3("m_ShapeAimingScale");
    for (size_t i = 0; i < m_ShapeSnapBones.size() && i < values.arraySize("m_ShapeSnapBones"); i++) {
        const Tuning bone(values.element("m_ShapeSnapBones", i), "rabbids::AimingHelper::ShapeSnapBonesParams");
        m_ShapeSnapBones[i].id = bone.readUint("m_ShapeSnapBoneId");
        m_ShapeSnapBones[i].factor = bone.readFloat("m_ShapeSnapBoneFactor");
        m_ShapeSnapBones[i].position = bone.readVec3("m_ShapeSnapBonePosition");
    }

    for (size_t i = 0; i < kBoneOffsetCount; i++) {
        if (const auto bits = values.keyElement("m_ShapeSnapBoneOffSet", i)) {
            m_ShapeSnapBoneOffSet[i] = std::bit_cast<f32>(*bits);
        }
    }

    m_SnapShapeFactorCurve = curveGet(tuning.readKey("m_SnapShapeFactorCurve"));
    m_SnapDistanceFactorCurve = curveGet(tuning.readKey("m_SnapDistanceFactorCurve"));
    m_SnapDistanceScaleCurve_X = curveGet(tuning.readKey("m_SnapDistanceScaleCurve_X"));
    m_SnapDistanceScaleCurve_Y = curveGet(tuning.readKey("m_SnapDistanceScaleCurve_Y"));
}

AimingHelper::~AimingHelper() {
    // 0x102B1F60: the manager's list (when there is one), the user manager's listener
    if (AimingHelpManager* manager = AimingHelpManager::instance()) manager->remove(this);
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->userRemove(this);
}

void AimingHelper::init() {
    // 0x102B39C0
    if (AimingHelpManager* manager = AimingHelpManager::instance()) manager->add(this);
    skeleton_ = g_AIFunctionTable->OBJ_MDFGet(object, 6, 0);
}

void AimingHelper::start() {
    // 0x102B3980
    puppet_ = instanceOf<Puppet>(object);  // 0x10140E70
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &callbackBeforeDestroy);
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->userAdd(this, LyNUserManagerInterface::kObjectPassEnd);
}

void AimingHelper::callbackBeforeDestroy(ai::Model* model) {
    // 0x102B1DE0 -> 0x102B2000
    AimingHelper* helper = static_cast<AimingHelper*>(model);
    if (AimingHelpManager* manager = AimingHelpManager::instance()) manager->remove(helper);
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->userRemove(helper);
}

void AimingHelper::objectPassEnd() {
    // vt+0x40 (0x102B3A30): while the object applies and has a skeleton, each bone's position in the object's
    // frame (SKL_OwnerGet's matrix translation) and the factor-weighted sum of them as the shape's position
    if (!object->controlAppliedGet() || !skeleton_) return;
    Gear::Mat4 unused;
    object->matrixGetM44(&unused);  // vt+0x3C (its result isn't read)
    Gear::Vec3 sum{};
    for (SnapBone& bone : m_ShapeSnapBones) {
        if (bone.id == 0) continue;

        Gear::Mat4 boneFrame;
        g_AIFunctionTable->SKL_OwnerGet(skeleton_, bone.id, &boneFrame);
        bone.position = {boneFrame.m[12], boneFrame.m[13], boneFrame.m[14]};
        const f32 factor = bone.factor;
        sum.y = bone.position.y * factor + sum.y;
        sum.x = bone.position.x * factor + sum.x;
        sum.z = factor * bone.position.z + sum.z;
    }

    m_HelperShapePosition = sum;
}

bool AimingHelper::record(Gear::Vec2 point, const Gear::Mat4& view, i32 viewIndex, bool aiming) {
    // 0x102B2050
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    bool takesPart = puppet_ == nullptr;

    // [I] the puppet's categories 0 and 4 (what they stand for is not traced here: Puppet::category)
    if (!takesPart && (puppet_->category(0) || puppet_->category(4))) {
        // its actor (the puppet's +0xBC), none or alive (vt+0xAC, then the health +0x1B4 above 0)
        Entity* entity = puppet_->entity();
        const Actor* actor = entity ? static_cast<const Actor*>(entity->actorGet()) : nullptr;
        takesPart = entity == nullptr || (actor != nullptr && 0.0f < actor->health());
    }

    if (!takesPart || !object->controlAppliedGet() || !object->controlRenderGet()) return false;

    const Gear::Vec3 position = object->posGet();
    const f32* viewMatrix = view.m;
    const Gear::Vec3 eye{viewMatrix[12], viewMatrix[13], viewMatrix[14]};

    // In front of the view's sight
    if (!(0.0f < (position.y - eye.y) * viewMatrix[5] + (position.x - eye.x) * viewMatrix[4] +
                     (position.z - eye.z) * viewMatrix[6])) {
        return false;
    }

    Gear::Vec3 shapeOffset;
    ai.OBJ_VecLocalToGlobal(object, &m_HelperShapePosition, &shapeOffset);
    Gear::Vec3 aim{shapeOffset.x + position.x, shapeOffset.y + position.y, shapeOffset.z + position.z};
    aimPoint_ = aim;

    Gear::Vec3 centre;
    ai.CAM_View3Dto2D(viewIndex, &aim, &centre);
    const Gear::Vec3 right{viewMatrix[0], viewMatrix[1], viewMatrix[2]};
    const Gear::Vec3 up{viewMatrix[8], viewMatrix[9], viewMatrix[10]};
    screen_ = {centre.x, centre.y};

    const f32 squaredX = (aim.x - eye.x) * (aim.x - eye.x);
    const f32 distance = std::sqrt(((aim.y - eye.y) * (aim.y - eye.y) + squaredX) + (aim.z - eye.z) * (aim.z - eye.z));
    distance_ = distance;

    // The shape's size by the distance curves (the snap box's by its own), the aiming scale on the first only
    f32 sizeX = ai.MTH_FloatCurve(m_DistanceScaleCurve_X, distance) * m_HelperShapeSize.x;
    f32 sizeY = ai.MTH_FloatCurve(m_DistanceScaleCurve_Y, distance) * m_HelperShapeSize.y;
    const f32 snapSizeX = ai.MTH_FloatCurve(m_SnapDistanceScaleCurve_X, distance) * m_HelperShapeSize.x;
    const f32 snapSizeY = ai.MTH_FloatCurve(m_SnapDistanceScaleCurve_Y, distance) * m_HelperShapeSize.y;

    if (aiming) {
        sizeX = m_ShapeAimingScale.x * sizeX;
        sizeY = m_ShapeAimingScale.y * sizeY;
    }

    if (m_HelperShape == 0) {
        // The ellipse: a point 0.7071 of the size along the view's right plus up, projected, gives the radius
        sizeX = sizeX * kEllipseCornerScale;
        Gear::Vec3 corner{sizeX * (up.x + right.x) + aim.x, sizeX * (up.y + right.y) + aim.y,
                          sizeX * (up.z + right.z) + aim.z};
        ai.CAM_View3Dto2D(viewIndex, &corner, &corner);

        const f32 cornerSquaredX = (corner.x - centre.x) * (corner.x - centre.x);
        const f32 radius = std::sqrt((corner.y - centre.y) * (corner.y - centre.y) + cornerSquaredX);
        const f32 offset =
            std::sqrt((point.y - centre.y) * (point.y - centre.y) + (point.x - centre.x) * (point.x - centre.x));

        if (offset < radius && kEllipseRadiusMin < radius) {
            ratio_ = offset / radius;
            score_ = ai.MTH_FloatCurve(m_ShapeFactorCurve, ratio_);
            score_ = ai.MTH_FloatCurve(m_DistanceFactorCurve, distance_) * score_;
            return true;
        }
    } else if (m_HelperShape == 1) {
        // The box: a corner (right × x + up × y from the aim point), its distance to the centre on each axis
        Gear::Vec3 corner{right.x * sizeX + aim.x + up.x * sizeY, right.y * sizeX + aim.y + up.y * sizeY,
                          right.z * sizeX + aim.z + up.z * sizeY};
        ai.CAM_View3Dto2D(viewIndex, &corner, &corner);

        const f32 halfX = std::fabs(corner.x - centre.x);
        const f32 halfY = std::fabs(corner.y - centre.y);
        f32 snapHalfX = halfX;
        f32 snapHalfY = halfY;

        if (0.0f < sizeX && sizeY != 0.0f) {
            snapHalfX = (snapSizeX / sizeX) * halfX;
            snapHalfY = (snapSizeY / sizeY) * halfY;
        }

        const f32 offsetX = std::fabs(point.x - centre.x);

        // 0x102B3960: the record's score, ratio and snap numbers cleared
        score_ = 0.0f;
        ratio_ = 0.0f;
        snapScore_ = 0.0f;
        snapRatio_ = 0.0f;

        bool inBox = false;
        if (offsetX < halfX && std::fabs(point.y - centre.y) < halfY) {
            ratio_ = offsetX / halfX;
            score_ = ai.MTH_FloatCurve(m_ShapeFactorCurve, ratio_);
            score_ = ai.MTH_FloatCurve(m_DistanceFactorCurve, distance_) * score_;
            inBox = true;
        }

        if (offsetX < snapHalfX && std::fabs(point.y - centre.y) < snapHalfY) {
            snapRatio_ = offsetX / snapHalfX;
            snapScore_ = ai.MTH_FloatCurve(m_SnapShapeFactorCurve, snapRatio_);
            snapScore_ = ai.MTH_FloatCurve(m_SnapDistanceFactorCurve, distance_) * snapScore_;
            return true;
        }

        return inBox;
    }

    return false;
}

// rabbids::AimingHelper's line of sight (0x102B31D0), what the manager asks of its best target and snap target.
namespace {

// One ray from `from` along `delta`, the player's puppet's bodies ignored; whether what it meets first is not the
// helper's object (nor an object whose rabbids::ObjOwner names it): 0x102B3500..0x102B372A, and the aim point's
// 0x102B3786..0x102B3950 (the default query mask there). `maskSet` makes the bones' rays' mask 0x801.
bool blocked(const AimingHelper* helper, OBJ* helperObject, OBJ* ignored, const Gear::Vec3& from,
             const Gear::Vec3& delta, bool maskSet) {
    physics::Interface& physics = *g_physics_Interface;
    physics::QueryParams* params = physics.queryParamsNew();  // vt+0xF4
    physics::Ray* ray = physics.rayNew();                     // vt+0xBC

    ray->set(&from, &delta);
    params->ignoreObject(ignored);  // vt+0xC on the player's puppet's object
    if (maskSet) params->queryMaskSet(kBoneRayMask, 0);
    physics::World* world = physics.worldGet(0);
    ray->commit();
    params->commit();
    physics::Result* result = physics.castRayWorld(0, world, ray, 1, params);  // vt+0x84: context 0, one hit
    physics.queriesRun(0);                                                         // vt+0xFC
    bool isBlocked = false;
    if (result && result->countGet() != 0) {
        OBJ* hit = result->hitGet(0)->objectGet();
        if (hit != helperObject) {
            // 0x1008EB10: the hit object's rabbids::ObjOwner, its owner against the helper's object
            const ObjOwner* owner = instanceOf<ObjOwner>(hit);
            isBlocked = !(owner && owner->owner() == helperObject);
        }
    }

    if (result) physics.resultRelease(result);  // vt+0xB8
    physics.queryParamsRelease(params);         // vt+0xF8
    physics.rayRelease(ray);                    // vt+0xC0
    (void)helper;

    return isBlocked;
}

}  // namespace

bool AimingHelper::lineOfSight(i32 viewIndex, const PlayableActor& actor) const {
    // 0x102B31D0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::Vec3 eye;
    ai.CAM_ViewPosGet(viewIndex, &eye);
    Gear::Mat4 frame;
    object->matrixGetM44(&frame);  // vt+0x3C

    // The player's puppet (vt+0x94(0)): its object is the one the rays ignore
    HumanPuppet* humanPuppet = actor.puppet();
    Puppet* puppetOfKind0 = humanPuppet ? humanPuppet->puppetOfKind(0) : nullptr;
    OBJ* ignored = puppetOfKind0 ? puppetOfKind0->object : nullptr;

    // The bones' lowest and highest points (by z) and their weighted sum, in the object's frame
    f32 lowZ = FLT_MAX;
    f32 highZ = -FLT_MAX;
    Gear::Vec3 high{};
    Gear::Vec3 sum{};
    bool anyBone = false;

    for (const SnapBone& bone : m_ShapeSnapBones) {
        if (bone.id == 0) continue;
        if (bone.position.z < lowZ) lowZ = bone.position.z;

        if (highZ < bone.position.z) {
            highZ = bone.position.z;
            high = bone.position;
        }

        sum = {bone.position.x * bone.factor + sum.x, bone.position.y * bone.factor + sum.y,
               bone.position.z * bone.factor + sum.z};
        anyBone = true;
    }

    if (!anyBone) {
        // No bone: the one ray to the aim point (the record's +0xF4) with the default query mask
        const Gear::Vec3 delta{aimPoint_.x - eye.x, aimPoint_.y - eye.y, aimPoint_.z - eye.z};
        return !blocked(this, object, ignored, eye, delta, false);
    }

    // The bones' rays: the weighted centre, then the highest bone raised by m_ShapeSnapBoneOffSet's second number
    // (the lowest bone's point, lowered by its first, is computed too but the loop of 2 never reaches it)
    const Gear::Vec3 points[2] = {sum, {high.x, high.y, m_ShapeSnapBoneOffSet[1] + highZ}};
    int blockedCount = 0;
    for (const Gear::Vec3& bonePoint : points) {
        const f32 x = bonePoint.x;
        const f32 y = bonePoint.y;
        const f32 z = bonePoint.z;
        const Gear::Vec3 world{(x * frame.m[0] + y * frame.m[4] + z * frame.m[8]) + frame.m[12],
                               (x * frame.m[1] + y * frame.m[5] + z * frame.m[9]) + frame.m[13],
                               (x * frame.m[2] + y * frame.m[6] + z * frame.m[10]) + frame.m[14]};
        const Gear::Vec3 delta{world.x - eye.x, world.y - eye.y, world.z - eye.z};

        if (blocked(this, object, ignored, eye, delta, true)) blockedCount++;
    }

    return blockedCount <= kBlockedMax;
}

namespace {

// A vector turned by the 3 × 3 of the object's matrix (its rows the axes, a vector times it as a row), each
// component the x term plus the y term, plus the z term
Gear::Vec3 rotateByAxes(const Gear::Mat4& frame, Gear::Vec3 v) {
    const f32* m = frame.m;
    return {(m[0] * v.x + m[4] * v.y) + m[8] * v.z, (m[1] * v.x + m[5] * v.y) + m[9] * v.z,
            (m[2] * v.x + m[6] * v.y) + m[10] * v.z};
}

// A point of the object's frame in the world: turned by the axes, then the matrix's translation (m[12..14]) added
Gear::Vec3 toWorld(const Gear::Mat4& frame, Gear::Vec3 v) {
    const Gear::Vec3 turned = rotateByAxes(frame, v);
    return {frame.m[12] + turned.x, frame.m[13] + turned.y, frame.m[14] + turned.z};
}

// The end of the side that starts at the pivot and goes through `bone`, past it by kSpanExtension
Gear::Vec2 sideEnd(Gear::Vec2 pivot, Gear::Vec2 bone) {
    const f32 dx = bone.x - pivot.x;
    const f32 dy = bone.y - pivot.y;
    return {pivot.x + dx * kSpanExtension, pivot.y + dy * kSpanExtension};
}

}  // namespace

void AimingHelper::snapVector(Gear::Vec2* out, Gear::Vec2 point, i32 viewIndex) const {
    // 0x102B2750 (thiscall, ret 0xC: out, a pointer to the point, the view as an integer pushed with 0): the
    // object's matrix (vt+0x3C: rows X, Y, Z and the translation) first, 0x102B27BF..0x102B27CE
    Gear::Mat4 frame;
    object->matrixGetM44(&frame);
    snapVectorOf(out, point, viewIndex, m_ShapeSnapBones, m_ShapeSnapBoneOffSet, frame);
}

void AimingHelper::snapVectorOf(Gear::Vec2* out, Gear::Vec2 point, i32 viewIndex, const std::array<SnapBone, 4>& bones,
                                const f32 (&boneOffsets)[2], const Gear::Mat4& frame) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // 0x102B2765..0x102B27BD: the view's position, horizon, sight and banking
    Gear::Vec3 viewPosition;
    Gear::Vec3 horizon;
    Gear::Vec3 sight;
    Gear::Vec3 banking;

    ai.CAM_ViewPosGet(viewIndex, &viewPosition);
    ai.CAM_ViewHorizonGet(viewIndex, &horizon);

    // The sight is fetched and never read again (original dead call)
    ai.CAM_ViewSightGet(viewIndex, &sight);
    ai.CAM_ViewBankingGet(viewIndex, &banking);

    // 0x102B27D1..0x102B29DF: the four snap bones. Each one with a name: the lowest and the highest of them (by
    // the bone's z, the first to be lower or higher taking it), their positions' sum weighted by the bones'
    // factors, and the bone's place in the world projected to the screen
    Gear::Vec3 lowBone{0.0f, 0.0f, kBoundsMax};    // [ebp-0x38]: 0x102B2806..0x102B2814
    Gear::Vec3 highBone{0.0f, 0.0f, -kBoundsMax};  // [ebp-0x2c]: 0x102B2819..0x102B2827
    Gear::Vec3 weighted{};                         // the zero vector (0x1039A3B0): the sum of position × factor

    // [I] zero where the original leaves the slot of a bone without a name uninitialised on the stack
    Gear::Vec3 boneScreen[kBoneCount] = {};        // [ebp-0x160]: each bone's CAM_View3Dto2D, 12 bytes apart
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
        const Gear::Vec3 world = toWorld(frame, bone.position);
        ai.CAM_View3Dto2D(viewIndex, &world, &boneScreen[k]);
    }

    // 0x102B29DF..0x102B2C58: the lowest bone lowered by m_ShapeSnapBoneOffSet's first number and the highest
    // raised by its second (z only), the three points (those two and the weighted one) through the matrix into
    // the world
    lowBone.z = lowBone.z - boneOffsets[0];
    highBone.z = boneOffsets[1] + highBone.z;
    const Gear::Vec3 lowWorld = toWorld(frame, lowBone);
    const Gear::Vec3 highWorld = toWorld(frame, highBone);
    const Gear::Vec3 centre = toWorld(frame, weighted);

    // 0x102B2C58..0x102B2CFA: the span's ends on the line through the centre along the banking (the vertical
    // axis of the view's frame): the lowest and highest points projected onto it
    const Gear::Vec3 lineEnd{banking.x + centre.x, banking.y + centre.y, banking.z + centre.z};
    const Gear::Vec3 lowOnAxis = projectOnLine(lowWorld, centre, lineEnd);
    const Gear::Vec3 highOnAxis = projectOnLine(highWorld, centre, lineEnd);

    // 0x102B2CFF..0x102B2D1B: the centre on the screen: its x, the crosshair's y, its depth
    Gear::Vec3 centre2D;
    ai.CAM_View3Dto2D(viewIndex, &centre, &centre2D);
    Gear::Vec3 target{centre2D.x, point.y, centre2D.z};  // [ebp-0x50]: the crosshair's height on the span's line

    // 0x102B2D2D..0x102B2DB1: the ends on the screen (and out and in of the screen's space again: the results
    // of the CAM_View2Dto3D calls land in the ends and are never read again, original dead calls)
    Gear::Vec3 low2D;
    Gear::Vec3 high2D;
    ai.CAM_View3Dto2D(viewIndex, &lowOnAxis, &low2D);
    Gear::Vec3 lowBack;
    ai.CAM_View2Dto3D(viewIndex, &low2D, &lowBack);
    ai.CAM_View3Dto2D(viewIndex, &highOnAxis, &high2D);
    Gear::Vec3 highBack;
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
    const Gear::Vec2 lineLeft{centre2D.x - kLineHalfLength, target.y};
    const Gear::Vec2 lineRight{centre2D.x + kLineHalfLength, target.y};
    const Gear::Vec2 pivot{boneScreen[kPivotBone].x, boneScreen[kPivotBone].y};
    const Gear::Vec2 bone0{boneScreen[0].x, boneScreen[0].y};
    const Gear::Vec2 bone2{boneScreen[2].x, boneScreen[2].y};
    const Gear::Vec2 bone3{boneScreen[3].x, boneScreen[3].y};
    Gear::Vec2 cross;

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
    Gear::Vec3 targetWorld;
    ai.CAM_View2Dto3D(viewIndex, &target, &targetWorld);
    const Gear::Vec3 crosshair2D{point.x, point.y, centre2D.z};
    Gear::Vec3 crosshairWorld;
    ai.CAM_View2Dto3D(viewIndex, &crosshair2D, &crosshairWorld);

    // 0x102B3092..0x102B3125: from the view's position to each
    const Gear::Vec3 toCrosshair{crosshairWorld.x - viewPosition.x, crosshairWorld.y - viewPosition.y,
                                 crosshairWorld.z - viewPosition.z};
    const Gear::Vec3 toTarget{targetWorld.x - viewPosition.x, targetWorld.y - viewPosition.y,
                              targetWorld.z - viewPosition.z};

    // 0x102B3125..0x102B3168: the yaw: both taken onto the plane of the banking, the angle from the crosshair's
    // to the target's about it
    const Gear::Vec3 crosshairFlat = projectOnPlane(toCrosshair, banking);
    const Gear::Vec3 targetFlat = projectOnPlane(toTarget, banking);
    out->x = vecAngle(crosshairFlat, targetFlat, banking);

    // 0x102B3168..0x102B31C8: the pitch, the same about the horizon, when the height was clamped; else 0
    if (!pitchClamped) {
        out->y = 0.0f;
        return;
    }

    const Gear::Vec3 crosshairSide = projectOnPlane(toCrosshair, horizon);
    const Gear::Vec3 targetSide = projectOnPlane(toTarget, horizon);
    out->y = vecAngle(crosshairSide, targetSide, horizon);
}

AimingHelpManager::AimingHelpManager(const reflx::View& values) {
    // 0x102B4770's fields (the constructor 0x102B4150 makes the list empty)
    const Tuning tuning(values, kClassName);
    rotationStickFactor_ = curveGet(tuning.readKey("m_RotationStickFactorCurve"));
    strafeShapeFactor_ = curveGet(tuning.readKey("m_StrafeShapeFactorCurve"));
    strafeSpeedFactor_ = curveGet(tuning.readKey("m_StrafeSpeedFactorCurve"));
    strafeDistanceFactor_ = curveGet(tuning.readKey("m_StrafeDistanceFactorCurve"));
}

AimingHelpManager::~AimingHelpManager() {
    // 0x102B41D0
    if (AIManager* aiManager = AIManager::instance(); aiManager && aiManager->aimingHelp() == this) {
        aiManager->aimingHelpSet(nullptr);
    }
}

void AimingHelpManager::init() {
    // vt+0x0C (0x102B4720)
    if (AIManager* aiManager = AIManager::instance()) aiManager->aimingHelpSet(this);
}

AimingHelpManager* AimingHelpManager::instance() {
    const AIManager* aiManager = AIManager::instance();
    return aiManager ? aiManager->aimingHelp() : nullptr;
}

void AimingHelpManager::managerReset() {
    // 0x102B4660: the count back to 0 (the buffer's reallocation to one slot is the vector's capacity)
    helpers_.clear();
}

void AimingHelpManager::remove(const AimingHelper* helper) {
    // 0x102B46D0: the first entry of that helper, the ones after it shifted down
    const auto it = std::find(helpers_.begin(), helpers_.end(), helper);
    if (it != helpers_.end()) helpers_.erase(it);
}

f32 AimingHelpManager::aimingUpdate(Gear::Vec2 point, i32 view, const PlayableActor& actor) {
    // 0x102B4280
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    f32 bestScore = 0.0f;

    // The view's world matrix from its horizon, sight, banking and position (MTH_M44HorizonSet,
    // SightSet, BankingSet, TranslationSet on the identity at 0x1035C090): its rows X, Y, Z and T
    Gear::Vec3 horizon;
    Gear::Vec3 sight;
    Gear::Vec3 banking;
    Gear::Vec3 position;

    ai.CAM_ViewHorizonGet(view, &horizon);
    ai.CAM_ViewSightGet(view, &sight);
    ai.CAM_ViewBankingGet(view, &banking);
    ai.CAM_ViewPosGet(view, &position);
    Gear::Mat4 frame = Gear::Mat4::identity();
    const Gear::Vec3* rows[4] = {&horizon, &sight, &banking, &position};
    for (int r = 0; r < 4; r++) {
        frame.m[r * 4 + 0] = rows[r]->x;
        frame.m[r * 4 + 1] = rows[r]->y;
        frame.m[r * 4 + 2] = rows[r]->z;
    }

    const bool aiming = actor.aiming();  // vt+0x1CC
    best_ = nullptr;
    snap_ = nullptr;
    f32 bestDistance = kDistanceNone;
    f32 snapScore = 0.0f;

    // The list can't change while it's walked (a helper registers at its init, leaves at its destruction)
    for (AimingHelper* helper : helpers_) {
        if (!helper->record(point, frame, view, aiming)) continue;

        // A record with a score above 0 and a distance under the best's takes its place
        if (helper->distance() < bestDistance && 0.0f < helper->score()) {
            best_ = helper;
            bestDistance = helper->distance();
            bestScore = ai.MTH_FloatMax(helper->score(), bestScore);
        }

        if (snapScore < helper->snapScore()) {
            snap_ = helper;
            snapScore = helper->snapScore();
        }
    }

    AimingHelper* const firstBest = best_;
    AimingHelper* const firstSnap = snap_;

    // The best must pass the line of sight (else score 0, no best), then the snap target, unless it's the best
    if (firstBest && !firstBest->lineOfSight(view, actor)) {
        bestScore = 0.0f;
        best_ = nullptr;
    }

    if (firstBest != firstSnap) {
        if (snap_ && !snap_->lineOfSight(view, actor)) snap_ = nullptr;
        return bestScore;
    }

    snap_ = best_;
    return bestScore;
}

f32 AimingHelpManager::rotationStickFactor(f32 lengthSquared) const {
    // 0x102B4590
    return g_AIFunctionTable->MTH_FloatCurve(rotationStickFactor_, lengthSquared);
}

f32 AimingHelpManager::strafeFactor(f32 shape, f32 speed, f32 distance) const {
    // 0x102B45C0: the shape's curve, the speed's and the distance's, multiplied the last first
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const f32 shapeFactor = ai.MTH_FloatCurve(strafeShapeFactor_, shape);
    const f32 speedFactor = ai.MTH_FloatCurve(strafeSpeedFactor_, speed);
    const f32 distanceFactor = ai.MTH_FloatCurve(strafeDistanceFactor_, distance);

    return distanceFactor * speedFactor * shapeFactor;
}

}  // namespace Rabbids
