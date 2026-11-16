#include "Motion/physics.h"

#include "Motion/physics_world.h"

namespace LyN::Motion {

namespace {

Physics* g_instance = nullptr;  // DAT_00D327E8

}  // namespace

Physics::Physics() {
    // 0x645850
    auto main = std::make_unique<PhysicsWorld>("Physics Main World");
    main->flags = 1;
    main->stepMode = 0;
    main->maxSteps = 2;
    worlds_.push_back(std::move(main));
    auto zde = std::make_unique<PhysicsWorld>("Physics Zde World");
    zde->flags = 1;
    zde->stepMode = 0;
    zde->maxSteps = 1;
    zde->library().desc().velocityIterations = 1;  // 0x877BF0
    worlds_.push_back(std::move(zde));
}

Physics::~Physics() {
    if (g_instance == this) g_instance = nullptr;
}

Physics* Physics::instance() { return g_instance; }
void Physics::setInstance(Physics* p) { g_instance = p; }

f32 Physics::stepDt(f32 frameDt) const {
    // 0x645620
    if (maxDt_ <= 0.0f || frameDt <= maxDt_) return frameDt;
    return maxDt_;
}

void Physics::update(f32 frameDt) {
    // 0x647E00(1)
    if (paused) return;
    const f32 dt = stepDt(frameDt);
    const size_t n = worlds_.size();
    for (size_t i = 0; i < n; i++) worlds_[i]->step(dt);
    frame_++;
    time_ = time_ + dt;
}

}  // namespace LyN::Motion
