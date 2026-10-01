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

std::unique_ptr<obj::Modifier> Modifier::copy() const { return std::make_unique<Modifier>(*this); }

void Modifier::enterWorld() {
    if (owner()) instantiate(owner()->world());
}

void Modifier::instantiate(const wor::Objects& world) {
    if (model_ || component_.className.empty()) return;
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
    // The object's init (0x632250 -> this modifier's vt+0x1C, 0x7032B0): the instance's vt+0x10.
    // [I] Its order against vt+0x14 isn't traced; the classes that have both do nothing in one of
    // them here (PlayableActor's reset isn't mirrored).
    model_->zd_Reset();
}

void Modifier::apply(f32 dt) {
    // 0x702FA0: the instance's vt+0x18 once, while the modifier's flag 0x10000000 is set (the
    // modifier's vt+0x1C, 0x7032B0, sets it after the instance's vt+0x10), then its update with
    // TIME's dt (unless the global pause bit, DAT_00D32724 +8 & 0x2000). [I] When the engine calls
    // the modifier's vt+0x1C isn't traced: here the flag is set from the start, and the
    // instance's vt+0x10 (a reset: 0x100E7C70 empties the actor, torch included) isn't called.
    if (!model_) return;
    if (!started_) {
        started_ = true;
        model_->zd_Start();
    }
    model_->zd_Update(dt);
}

}  // namespace ai
