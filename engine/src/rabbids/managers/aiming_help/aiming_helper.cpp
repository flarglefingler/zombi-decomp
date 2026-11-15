#include "rabbids/managers/aiming_help/aiming_helper.h"

#include <bit>
#include <cmath>

#include "rabbids/class_registration.h"
#include "rabbids/curves.h"
#include "rabbids/entity/actor.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/ai_manager.h"
#include "rabbids/managers/aiming_help/aiming_help_manager.h"
#include "rabbids/puppet/puppet.h"
#include "rabbids/tuning.h"

namespace rabbids {

AimingHelper::AimingHelper(const reflx::View& values) {
    // 0x102B3B80's fields (the constructor 0x102B1E10 zeroes the record and the curves)
    const Tuning t(values, kClassName);
    shape_ = t.i("m_HelperShape");
    shapeSize_ = t.v("m_HelperShapeSize");
    shapePosition_ = t.v("m_HelperShapePosition");
    distanceFactor_ = curveGet(t.key("m_DistanceFactorCurve"));
    distanceScaleX_ = curveGet(t.key("m_DistanceScaleCurve_X"));
    distanceScaleY_ = curveGet(t.key("m_DistanceScaleCurve_Y"));
    shapeFactor_ = curveGet(t.key("m_ShapeFactorCurve"));
    shapeAimingScale_ = t.v("m_ShapeAimingScale");
    for (size_t i = 0; i < bones_.size() && i < values.arraySize("m_ShapeSnapBones"); i++) {
        const Tuning bone(values.element("m_ShapeSnapBones", i), "rabbids::AimingHelper::ShapeSnapBonesParams");
        bones_[i].id = bone.u("m_ShapeSnapBoneId");
        bones_[i].factor = bone.f("m_ShapeSnapBoneFactor");
        bones_[i].position = bone.v("m_ShapeSnapBonePosition");
    }
    for (size_t i = 0; i < 2; i++)
        if (const auto v = values.keyElement("m_ShapeSnapBoneOffSet", i)) boneOffset_[i] = std::bit_cast<f32>(*v);
    snapShapeFactor_ = curveGet(t.key("m_SnapShapeFactorCurve"));
    snapDistanceFactor_ = curveGet(t.key("m_SnapDistanceFactorCurve"));
    snapDistanceScaleX_ = curveGet(t.key("m_SnapDistanceScaleCurve_X"));
    snapDistanceScaleY_ = curveGet(t.key("m_SnapDistanceScaleCurve_Y"));
}

AimingHelper::~AimingHelper() {
    // 0x102B1F60: the manager's list (when there is one), the user manager's listener
    if (AimingHelpManager* m = AimingHelpManager::instance()) m->remove(this);
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->zd_UserRemove(this);
}

void AimingHelper::zd_Init() {
    // 0x102B39C0
    if (AimingHelpManager* m = AimingHelpManager::instance()) m->add(this);
    skeleton_ = g_AIFunctionTable->OBJ_MDFGet(object, 6, 0);
}

void AimingHelper::zd_Start() {
    // 0x102B3980
    puppet_ = instanceOf<Puppet>(object);  // 0x10140E70
    g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &callbackBeforeDestroy);
    if (g_LyNUserManagerInterface)
        g_LyNUserManagerInterface->zd_UserAdd(this, LyNUserManagerInterface::kObjectPassEnd);
}

void AimingHelper::callbackBeforeDestroy(ai::Model* helper) {
    // 0x102B1DE0 -> 0x102B2000
    AimingHelper* h = static_cast<AimingHelper*>(helper);
    if (AimingHelpManager* m = AimingHelpManager::instance()) m->remove(h);
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->zd_UserRemove(h);
}

void AimingHelper::zd_ObjectPassEnd() {
    // vt+0x40 (0x102B3A30): while the object applies and has a skeleton, each bone's position in the object's
    // frame (SKL_OwnerGet's matrix translation) and the factor-weighted sum of them as the shape's position
    if (!object->zd_ControlAppliedGet() || !skeleton_) return;
    core::Mat4 unused;
    object->zd_MatrixGetM44(&unused);  // vt+0x3C (its result isn't read)
    core::Vec3 sum{};
    for (SnapBone& bone : bones_) {
        if (bone.id == 0) continue;
        core::Mat4 m;
        g_AIFunctionTable->SKL_OwnerGet(skeleton_, bone.id, &m);
        bone.position = {m.m[12], m.m[13], m.m[14]};
        const f32 factor = bone.factor;
        sum.y = bone.position.y * factor + sum.y;
        sum.x = bone.position.x * factor + sum.x;
        sum.z = factor * bone.position.z + sum.z;
    }
    shapePosition_ = sum;
}

bool AimingHelper::record(core::Vec2 point, const core::Mat4& view, i32 viewIndex, bool aiming) {
    // 0x102B2050
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    bool takesPart = puppet_ == nullptr;
    if (!takesPart && (puppet_->category(0) || puppet_->category(4))) {
        // its actor (the puppet's +0xBC), none or alive (vt+0xAC, then the health +0x1B4 above 0)
        Entity* owner = puppet_->entity();
        const Actor* actor = owner ? static_cast<const Actor*>(owner->zd_ActorGet()) : nullptr;
        takesPart = owner == nullptr || (actor != nullptr && 0.0f < actor->health());
    }
    if (!takesPart || !object->zd_ControlAppliedGet() || !object->zd_ControlRenderGet()) return false;
    const core::Vec3 position = object->zd_PosGet();
    const f32* m = view.m;
    const core::Vec3 eye{m[12], m[13], m[14]};
    // In front of the view's sight
    if (!(0.0f < (position.y - eye.y) * m[5] + (position.x - eye.x) * m[4] + (position.z - eye.z) * m[6])) return false;
    core::Vec3 local;
    ai.OBJ_VecLocalToGlobal(object, &shapePosition_, &local);
    core::Vec3 p{local.x + position.x, local.y + position.y, local.z + position.z};
    aimPoint_ = p;
    core::Vec3 centre;
    ai.CAM_View3Dto2D(viewIndex, &p, &centre);
    const core::Vec3 right{m[0], m[1], m[2]};
    const core::Vec3 up{m[8], m[9], m[10]};
    screen_ = {centre.x, centre.y};
    const f32 dx = (p.x - eye.x) * (p.x - eye.x);
    const f32 distance = std::sqrt(((p.y - eye.y) * (p.y - eye.y) + dx) + (p.z - eye.z) * (p.z - eye.z));
    distance_ = distance;
    // The shape's size by the distance curves (the snap box's by its own), the aiming scale on the first only
    f32 sizeX = ai.MTH_FloatCurve(distanceScaleX_, distance) * shapeSize_.x;
    f32 sizeY = ai.MTH_FloatCurve(distanceScaleY_, distance) * shapeSize_.y;
    const f32 snapSizeX = ai.MTH_FloatCurve(snapDistanceScaleX_, distance) * shapeSize_.x;
    const f32 snapSizeY = ai.MTH_FloatCurve(snapDistanceScaleY_, distance) * shapeSize_.y;
    if (aiming) {
        sizeX = shapeAimingScale_.x * sizeX;
        sizeY = shapeAimingScale_.y * sizeY;
    }
    if (shape_ == 0) {
        // The ellipse: a point 0.7071 of the size along the view's right plus up, projected, gives the radius
        sizeX = sizeX * 0.70710677f;
        core::Vec3 corner{sizeX * (up.x + right.x) + p.x, sizeX * (up.y + right.y) + p.y,
                          sizeX * (up.z + right.z) + p.z};
        ai.CAM_View3Dto2D(viewIndex, &corner, &corner);
        const f32 cx = (corner.x - centre.x) * (corner.x - centre.x);
        const f32 radius = std::sqrt((corner.y - centre.y) * (corner.y - centre.y) + cx);
        const f32 offset = std::sqrt((point.y - centre.y) * (point.y - centre.y) +
                                     (point.x - centre.x) * (point.x - centre.x));
        if (offset < radius && 0.0001f < radius) {
            ratio_ = offset / radius;
            score_ = ai.MTH_FloatCurve(shapeFactor_, ratio_);
            score_ = ai.MTH_FloatCurve(distanceFactor_, distance_) * score_;
            return true;
        }
    } else if (shape_ == 1) {
        // The box: a corner (right × x + up × y from the aim point), its distance to the centre on each axis
        core::Vec3 corner{right.x * sizeX + p.x + up.x * sizeY, right.y * sizeX + p.y + up.y * sizeY,
                          right.z * sizeX + p.z + up.z * sizeY};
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
            score_ = ai.MTH_FloatCurve(shapeFactor_, ratio_);
            score_ = ai.MTH_FloatCurve(distanceFactor_, distance_) * score_;
            inBox = true;
        }
        if (offsetX < snapHalfX && std::fabs(point.y - centre.y) < snapHalfY) {
            snapRatio_ = offsetX / snapHalfX;
            snapScore_ = ai.MTH_FloatCurve(snapShapeFactor_, snapRatio_);
            snapScore_ = ai.MTH_FloatCurve(snapDistanceFactor_, distance_) * snapScore_;
            return true;
        }
        return inBox;
    }
    return false;
}

}  // namespace rabbids
