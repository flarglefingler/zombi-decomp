#include "ai/modifier.h"

#include "ai/class_registrator.h"
#include "ai/reflection_files.h"
#include "core/log.h"
#include "obj/game_object.h"
#include "wor/objects.h"

namespace ai {

Modifier::Modifier(Component component, u32 fileKey, u32 objectKey)
    : obj::Modifier(kComponent, fileKey, objectKey), component_(std::move(component)) {
    // The apply flag from the file's (0x63EBC0: +0xC bit 2 from the header's bit 0): a modifier the
    // level switches on later (MDF_ControlApplySet: Exec_MdfActive, a cinematic's stop) starts off
    appliedSet((component_.headerFlags & 1) != 0);
}

Modifier::~Modifier() = default;

std::unique_ptr<Modifier> Modifier::load(const big::Library& library, u32 aiKey, u32 objectKey) {
    return std::make_unique<Modifier>(readComponent(library, aiKey), aiKey, objectKey);
}

std::unique_ptr<obj::Modifier> Modifier::copy() const { return std::make_unique<Modifier>(*this); }

void Modifier::zd_ApplyChanged(bool applies, bool) {
    // 0x703080: unlike render changes, no stateChange call.
    callbacksRun(applies ? kCallbackApplyOn : kCallbackApplyOff);
}

void Modifier::zd_RenderChanged(bool render) {
    // 0x7030C0
    stateChange(1);
    callbacksRun(render ? kCallbackRenderOn : kCallbackRenderOff);
}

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
    // The object's init (0x632250 -> this modifier's vt+0x1C, 0x7032B0): the instance's vt+0x10,
    // then its vt+0x14. [I] Where vt+0x14 is called isn't traced (0x702E20 / 0x61DAA0 call vt+0x34,
    // +0x2C and +0xC); the door's init reads what its reset computes (its frame, its modifiers, its
    // state machine stopped then started: docs/gpe/doors.md 4), so the reset comes first. The other
    // classes have only one of the two (PlayableActor's reset isn't mirrored).
    model_->zd_Reset();
    model_->zd_Init();
}

void Modifier::zd_Reinit() {
    // 0x7032B0: the instance's values applied again (0x704790, 0x7043D0: [I] not mirrored, the
    // gamecode reads its values once), its vt+0x10, the flag 0x10000000 set (vt+0x18 at the next apply)
    if (!model_) return;
    model_->zd_Reset();
    started_ = false;
}

void Modifier::zd_ReinitInit() {
    if (model_) model_->zd_Init();
}

void Modifier::apply(f32 dt) {
    // 0x702FA0: the instance's vt+0x18 once, while the modifier's flag 0x10000000 is set (the
    // modifier's vt+0x1C, 0x7032B0, sets it after the instance's vt+0x10), then its update with
    // TIME's dt (unless the global pause bit, DAT_00D32724 +8 & 0x2000). [I] The flag is set from
    // the start (init(), which stands for the object's init calling the modifier's vt+0x1C).
    if (!model_) return;
    if (!started_) {
        started_ = true;
        model_->zd_Start();
    }
    model_->zd_Update(dt);
}

}  // namespace ai
