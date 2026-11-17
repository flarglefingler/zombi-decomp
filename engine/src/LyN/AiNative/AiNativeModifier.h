#pragma once

#include <memory>

#include "Abi/AiModel.h"
#include "AiNative/Instance.h"
#include "BigFile/Archive.h"
#include "Objects/ObjectModifier.h"

namespace LyN::World {
class Objects;
}

// The AI modifier (component class 69, .ai): an object's gamecode instance. Its .ai names the
// class and its values (.reflx); in the world, the modifier creates the instance through the
// gamecode's class registrator (AiNative/ClassRegistrator.h) with those values over the class
// defaults, initialises it once the object is complete, and updates it in the object pass. A
// model object's AI modifier has no instance; its copies get their own. A class the gamecode
// doesn't implement yet leaves the modifier without an instance.
namespace LyN::AiNative {

constexpr u32 kComponent = 69;

class Modifier final : public LyN::Objects::Modifier {
public:
    Modifier(Component component, u32 fileKey, u32 objectKey);

    // A copy has the component, not the instance.
    Modifier(const Modifier& o) : LyN::Objects::Modifier(o), component_(o.component_) {}
    ~Modifier() override;

    // Reads the .ai. Throws core::LoadError.
    static std::unique_ptr<Modifier> load(const LyN::BigFile::Library& library, u32 aiKey, u32 objectKey);

    const Component& component() const { return component_; }
    ::ai::Model* model() const override { return model_.get(); }

    void enterWorld() override;

    // The instance, made through the world's class registrator (a world's own AI modifier, which has
    // no object, is made this way: wor::Objects::loadWorldModifiers).
    void instantiate(const LyN::World::Objects& world);
    void init() override;
    void initReset() override;
    void initFinish() override;

    // The world's reinit (Objects/ObjectModifier.h): 0x7032B0, the instance's vt+0x10 and its vt+0x18 armed
    // again; then its vt+0x14 (0x702F30)
    void reinit() override;
    void reinitInit() override;
    void objectReinit() override;

    // The instance's first-apply call (ai::Model vt+0x18), then its update (vt+0x1C) with the
    // frame's dt.
    void apply(f32 dt) override;

    // vt+0xA0 (0x7030C0, MDF_ControlRenderSet's or the object's rendered change, for a modifier
    // with the render flag): its vt+0x40(1), then its callbacks of 0x16FFFF when rendered, 0x17FFFF
    // when not.
    void renderChanged(bool render) override;

    // vt+0x9C (0x703080, the object's apply change 0x630A10, for an applied modifier): its
    // callbacks of 0x14FFFF when its object applies, 0x15FFFF when it stops (the gamecode's
    // ApplyOn_CB / ApplyOff_CB, hooked by 0x1000B280)
    void applyChanged(bool applies, bool flag) override;
    std::unique_ptr<LyN::Objects::Modifier> copy() const override;

private:
    Component component_;
    std::unique_ptr<::ai::Model> model_;
    bool initialised_ = false;
    bool initPending_ = false;
    bool started_ = false;  // vt+0x18 called (the modifier's flag 0x10000000 cleared)
};

}  // namespace LyN::AiNative
