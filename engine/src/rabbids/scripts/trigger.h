#pragma once

#include <memory>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "abi/reflx.h"
#include "rabbids/reflx/reflection.h"

// ai::Trigger (hash 0x334E832A, a struct of 0x80 bytes; registration 0x102FEB90): a call, by its name's
// hash, to a script method of an object's AI instance, with its parameters (docs/gameplay/flow/
// scripts.md 2). The level scripts' tests and execs, and the lists of doors, cinematics, loading
// objects and the like, are lists of them.
namespace ai {

class Trigger {
public:
    Trigger() = default;
    // A reflected trigger (a list's element): m_operationId (+8, the method's name hash), m_obj (+0xC,
    // the object), m_classId (+0x10, the instance's class), m_paramId (+0x14, the parameters' class),
    // m_fileBuffer (+0x18, the parameters: one reflection node tree)
    explicit Trigger(const reflx::View& v);

    // The binding: the engine's resolution of m_obj when it's read (ai::EngineInterface vt+0x24,
    // 0x6DBA50: the object's AI modifier, OBJ_MDFGet 0x45, whose instance's class, vt+0x20, is
    // m_classId; m_obj 0: the AI modifier being loaded, vt+0x34, here `owner`'s), then the class hook
    // after the load (0x102FEE20 -> 0x102FE760): the method of that class (the class registrator's
    // vt+0x48 with the class's hash and m_operationId, +0x28) on that modifier (+0x2C). [I] Here once,
    // when the owner initialises (the original binds at the owner's load): an object the level hasn't
    // loaded leaves the trigger unbound. The class test compares the .ai's class name's hash (the
    // engine's zd_ModelClassNameGet) where the original asks the instance (vt+0x20).
    void bind(zd_MDF* owner);
    // 0x102FE8D0: -2 without a method; the parameters' reader rewound over m_fileBuffer (+0x60, vt+0x24,
    // vt+0x30): -1 when they're empty or the instance is missing; else the method on the instance
    // (its +0x1C, ai::Model) with the trigger's view (0x102FE670) and its result
    i32 run() const;
    // Tools: the trace of one result (ZD_TRIGGER_TRACE, docs/engine.md)
    void trace(i32 result) const;
    // 0x841960 invokes the same bound method with a 0x8C-byte cue stock
    // (class 0xA423B612), bypassing the trigger parameter reader.
    i32 runCueStock(u32 lineKey, f32 cueDuration) const;

    void resetState() { state_.reset(); }
    bool hasMethod() const { return method_ != nullptr; }  // +0x28
    u32 operation() const { return operation_; }           // m_operationId
    u32 objectKey() const { return objectKey_; }           // m_obj
    u32 classId() const { return classId_; }               // m_classId
    zd_MDF* modifier() const { return modifier_; }         // +0x2C
    // The parameters: m_fileBuffer's node tree (the parameters' struct node), invalid when empty
    const reflx::View& params() const { return params_; }
    // A method's trigger from its view (0x102FE670's: the trigger's struct); null for another view
    static const Trigger* from(const reflx::zd_MethodParams* p);
    // The parameters' struct a method decodes once and keeps in the trigger (its +0x78: the methods'
    // decode allocates it on the first call, 0x100201C0), with what the method writes back into it
    // (Test_Timer's clock, Test_PivotInBV's last state): made by `make` on the first call
    template <class T, class Make>
    T& state(Make make) const {
        if (!state_) state_ = std::make_shared<T>(make());
        return *static_cast<T*>(state_.get());
    }

private:
    mutable std::shared_ptr<void> state_;  // +0x78
    // Tools (ZD_TRIGGER_TRACE): the result the trace last printed for this trigger
    mutable i32 traceLast_ = 0x7FFFFFFF;
    u32 operation_ = 0;  // +8
    u32 objectKey_ = 0;  // +0xC
    u32 classId_ = 0;    // +0x10
    u32 paramId_ = 0;    // +0x14
    reflx::View params_;     // +0x18 (+0x1C data, +0x20 size)
    size_t paramsSize_ = 0;
    const reflx::zd_Method* method_ = nullptr;  // +0x28
    zd_MDF* modifier_ = nullptr;                // +0x2C
};

// The EXE's EVE stock path (0x83B340 -> 0x700CD0): the engine owns the
// serialized stock, while the DLL owns ai::Trigger and its reflected methods.
// Registered with the engine's class registrator at DLL start.
std::unique_ptr<reflx::zd_TriggerStock> zd_TriggerStockCreate(const reflx::zd_Resource& resource);
i32 zd_EventTriggerRun(const u8* stock, u64 size, zd_OBJ* eventOwner);
i32 zd_EventDialogueRun(const u8* stock, u64 size, zd_OBJ* eventOwner,
                        u32 lineKey, f32 cueDuration);

}  // namespace ai
