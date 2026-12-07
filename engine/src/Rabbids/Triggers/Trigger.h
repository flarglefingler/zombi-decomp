#pragma once

#include <memory>
#include <span>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Abi/Reflection.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Library/Library.h"

// ai::Trigger, a call by method-name hash to a script method of an object's AI instance, and below it the
// helpers every script method's body shares (the methods' registration, the parameters' view, the SCR stock's
// words and objects, the objects a parameter names). Implemented in Trigger.cpp.
// Was: trigger.h (ai::Trigger and the EVE stock path), methods.h (the Rabbids helpers).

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
    explicit Trigger(const reflx::View& values);

    // Ours (co-op, docs/after-finishing/coop.md 12.5): a bound trigger is named by what it is and where it points (its method,
    // object, class, parameters' bytes and the instance's object), the same on every machine that loaded the same data,
    // so the host names the exec it ran and a guest finds its own copy and runs that
    Trigger(const Trigger&) = default;
    Trigger(Trigger&&) = default;
    Trigger& operator=(const Trigger&) = default;
    Trigger& operator=(Trigger&&) = default;
    ~Trigger();
    u64 coopId() const { return coopId_; }
    static const Trigger* coopFind(u64 id);
    i32 runReplayed() const;  // run() as the host's replay: not held back on a guest

    // The binding: the engine's resolution of m_obj when it's read (ai::EngineInterface vt+0x24,
    // 0x6DBA50: the object's AI modifier, OBJ_MDFGet 0x45, whose instance's class, vt+0x20, is
    // m_classId; m_obj 0: the AI modifier being loaded, vt+0x34, here `owner`'s), then the class hook
    // after the load (0x102FEE20 -> 0x102FE760): the method of that class (the class registrator's
    // vt+0x48 with the class's hash and m_operationId, +0x28) on that modifier (+0x2C). [I] Here once,
    // when the owner initialises (the original binds at the owner's load): an object the level hasn't
    // loaded leaves the trigger unbound. The class test compares the .ai's class name's hash (the
    // engine's modelClassNameGet) where the original asks the instance (vt+0x20).
    void bind(MDF* owner);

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
    const char* methodName() const { return method_ ? method_->name : "-"; }  // ours (co-op's traces)
    u32 operation() const { return operation_; }           // m_operationId
    u32 objectKey() const { return objectKey_; }           // m_obj
    u32 classId() const { return classId_; }               // m_classId
    MDF* modifier() const { return modifier_; }         // +0x2C

    // The parameters: m_fileBuffer's node tree (the parameters' struct node), invalid when empty
    const reflx::View& params() const { return params_; }

    // A method's trigger from its view (0x102FE670's: the trigger's struct); null for another view
    static const Trigger* from(const reflx::MethodParams* params);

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
    // (0x7FFFFFFF, the largest i32: nothing printed yet, so no real result equals it)
    mutable i32 traceLast_ = 0x7FFFFFFF;
    u64 contentHash_ = 0;  // ours (co-op): the parameters' bytes, with the method, object and classes
    u64 coopId_ = 0;       // ours: set when bound
    u32 operation_ = 0;  // +8
    u32 objectKey_ = 0;  // +0xC
    u32 classId_ = 0;    // +0x10
    u32 paramId_ = 0;    // +0x14
    reflx::View params_;     // +0x18 (+0x1C data, +0x20 size)
    size_t paramsSize_ = 0;
    const reflx::Method* method_ = nullptr;  // +0x28
    MDF* modifier_ = nullptr;                // +0x2C
};

// The EXE's EVE stock path (0x83B340 -> 0x700CD0): the engine owns the
// serialized stock, while the DLL owns ai::Trigger and its reflected methods.
// Registered with the engine's class registrator at DLL start.
std::unique_ptr<reflx::TriggerStock> triggerStockCreate(const reflx::Resource& resource);
i32 eventTriggerRun(const u8* stock, u64 size, OBJ* eventOwner);
i32 eventDialogueRun(const u8* stock, u64 size, OBJ* eventOwner, u32 lineKey, f32 cueDuration);

}  // namespace ai

namespace Rabbids {

// The script methods' common parts (docs/gameplay/flow/scripts.md 2): their registration with the
// class registrator right after their class (vt+0x28 with a static record {name, hash(name), 0,
// function}: sharedLib::TriggerExec's 0x10027890), and what their bodies share: the parameters' view
// and the object references they name.
// The records registered for the class (their hashes filled in first): the registrator keeps
// pointers to them, so they're static. [I] Only the methods the gamecode mirrors are registered: a
// trigger naming another stays unbound (its run -2: a test never true, an exec never run;
// docs/deviations.md)
void methodsRegister(const char* className, std::span<reflx::Method> methods);

// The trigger's parameters (m_fileBuffer's tree) for a method's view; an invalid view without one
// (a method's "no parameters" path: it returns 0)
const reflx::View* methodParams(const reflx::MethodParams* params);

// 0x6688B0 passes SCR calls as a 140-byte struct of class 0xA423B612, instead of a Trigger.
std::span<const u8> methodStock(const reflx::MethodParams* params);

// The same stock for a method that writes its results into it (Exec_ZombieInfoGet, 0x1023CE50):
// the SCR caller reads them back from its own stock after the call.
std::span<u8> methodStockOut(const reflx::MethodParams* params);
u32 stockWord(std::span<const u8> stock, size_t offset);
f32 stockFloat(std::span<const u8> stock, size_t offset);
void stockWordSet(std::span<u8> stock, size_t offset, u32 value);

// An object field of the stock (an OBJ* on PC, 0x1000B810's handle on it): null without one
// (ai::EngineInterface's scrObjectGet, docs/deviations.md T108)
OBJ* stockObject(std::span<const u8> stock, size_t offset);
void stockObjectSet(std::span<u8> stock, size_t offset, OBJ* object);

// An object a parameter names (a key: the world's object of it, ai::EngineInterface's
// levelObjectGet), null when it names none or the world has none (the handle's test: +8 > 0, +4)
OBJ* paramObject(const reflx::View& values, const char* name);

// An array of object keys' objects (m_objects): every element, null for one the world doesn't have
std::vector<OBJ*> paramObjects(const reflx::View& values, const char* name);

}  // namespace Rabbids
