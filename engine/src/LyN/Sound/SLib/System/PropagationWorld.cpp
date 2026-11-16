#include "Sound/SLib/System/PropagationWorld.h"

#include "Gear/Logging/Log.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "NavigationModifier/NavModifier.h"

namespace LyN::Sound {

PropagationWorld::PropagationWorld(const LyN::BigFile::Library& library, const LyN::K3D::Scene& scene,
                                   const std::vector<u32>& worlds) {
    previous_ = LyN::Motion::Physics::instance();
    LyN::Motion::Physics::setInstance(&physics_);
    physics_.queries = &queries_;
    for (u32 w : worlds)
        for (auto& m : LyN::NavigationModifier::Modifier::loadWorld(library, w, editor_)) nav_.push_back(std::move(m));
    for (const LyN::K3D::SceneMotionObject& o : scene.motionObjects) {
        try {
            bodies_.push_back(LyN::Motion::Modifier::level(library, o.mtnKey, o.objectKey, o.transform));
        } catch (const Gear::LoadError& e) {
            Gear::logCoded("Sound", Gear::Severity::Warning, 9003, "motion $k%08X: %s", o.mtnKey, e.what());
        }
    }
}

PropagationWorld::~PropagationWorld() {
    bodies_.clear();
    nav_.clear();
    LyN::Motion::Physics::setInstance(previous_);
}

}  // namespace LyN::Sound
