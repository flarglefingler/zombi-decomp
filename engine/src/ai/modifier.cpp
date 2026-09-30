#include "ai/modifier.h"

#include "ai/class_registrator.h"
#include "ai/reflection_files.h"
#include "core/log.h"
#include "obj/game_object.h"
#include "wor/objects.h"

namespace ai {

Modifier::Modifier(Component component, u32 fileKey, u32 objectKey)
    : obj::Modifier(kComponent, fileKey, objectKey), component_(std::move(component)) {}

Modifier::~Modifier() = default;

std::unique_ptr<Modifier> Modifier::load(const big::Library& library, u32 aiKey, u32 objectKey) {
    return std::make_unique<Modifier>(readComponent(library, aiKey), aiKey, objectKey);
}

std::unique_ptr<obj::Modifier> Modifier::copy() const {
    return std::make_unique<Modifier>(component_, fileKey(), objectKey());
}

void Modifier::enterWorld() {
    if (model_ || component_.className.empty()) return;
    const wor::Objects& world = owner()->world();
    const reflx::zd_CreateFn create = world.classes().find(component_.className);
    if (!create) return;
    Model* m = nullptr;
    try {
        const ReflectionFiles files(world.library(), component_.reflxKey, component_.className);
        m = create(&files.instance(), files.defaults());
    } catch (const std::exception& e) {
        LOG_WARN("%s: %s", component_.className.c_str(), e.what());
    }
    if (!m) return;
    m->object = owner();
    m->modifier = handle();
    model_.reset(m);
}

void Modifier::init() {
    if (!model_ || initialised_) return;
    initialised_ = true;
    model_->zd_Init();
}

void Modifier::apply(f32 dt) {
    if (model_) model_->zd_Update(dt);
}

}  // namespace ai
