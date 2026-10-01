#include "rabbids/actor_detector.h"

namespace rabbids {

ActorDetector::ActorDetector(const reflx::View& values, const char* className)
    : Actor(values.base("rabbids::Actor"), className) {
    // 0x102579E0: the reflected fields (0x102594A0)
    detectorType_ = values.i32Field("m_DetectorType").value_or(0);
    detectionDistance_ = values.f32Field("m_detectionDistance").value_or(0.0f);
    detectionHeight_ = values.f32Field("m_detectionHeight").value_or(0.0f);
    sightAngle_ = values.f32Field("m_SightAngle").value_or(0.0f);
    targetLifeTime_ = values.f32Field("m_targetLifeTime").value_or(0.0f);
    flashLightRadius_ = values.f32Field("m_detectFlashLight_Radius").value_or(0.0f);
    visualDetection_[0] = values.f32Field("m_VisualDetection_MinDuration").value_or(0.0f);
    visualDetection_[1] = values.f32Field("m_VisualDetection_MaxDuration").value_or(0.0f);
    soundDetection_[0] = values.f32Field("m_SoundDetection_MinDuration").value_or(0.0f);
    soundDetection_[1] = values.f32Field("m_SoundDetection_MaxDuration").value_or(0.0f);
    smellDetection_[0] = values.f32Field("m_SmellDetection_MinDuration").value_or(0.0f);
    smellDetection_[1] = values.f32Field("m_SmellDetection_MaxDuration").value_or(0.0f);
    perceptionCapacity_ = values.u32Field("m_PerceptionCapacity").value_or(0);
}

void ActorDetector::detectorReset() {
    // 0x10259420, after the Actor's reset
    savedType_ = detectorType_;
    savedDistance_ = detectionDistance_;
    capacity_ = perceptionCapacity_;
    savedLifeTime_ = targetLifeTime_;
}

}  // namespace rabbids
