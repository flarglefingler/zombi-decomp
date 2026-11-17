#include "Script/Environment.h"

#include "Gear/Logging/Log.h"
#include "K3D/MaterialAnimation/MaterialAnimation.h"
#include "Objects/GameObject.h"
#include "Objects/ObjectModifier.h"
#include "Objects/ObjectNatives.h"
#include "Script/modifier.h"
#include "World/Objects.h"
#include "Gear/Logging/Trace.h"

namespace LyN::Script {

Environment::Environment(LyN::World::Objects& world, LyN::Objects::Modifier* script) : world_(world), script_(script) {}

std::optional<u32> Environment::script() {
    return script_ && world_.worldModifierAlive(script_) ? std::optional<u32>(handle(script_)) : std::nullopt;
}

std::vector<u8>* Environment::scriptGlobals(u32 id) {
    // 0x6F7630's selected modifier read as an SCR modifier: its live variables
    auto* selected = dynamic_cast<LyN::Script::Modifier*>(modifier(id));
    return selected ? selected->globals() : nullptr;
}

bool Environment::sectionInactive(u16 sector) const { return world_.sectorInactive(sector); }

LyN::Objects::GameObject* Environment::object(u32 keyOrToken) {
    // A resolved SCR object reference is a pointer on PC. The world's 32-bit token retains
    // its live object serial, including copies that share a resource key (0x606D50); the
    // gamecode's raw-stock methods resolve the same words (wor::Objects::scrObject).
    const bool loaded = world_.loadedObject(keyOrToken) != nullptr;
    LyN::Objects::GameObject* result = world_.scrObject(keyOrToken);
    if (result && !loaded && result->key() == keyOrToken && Gear::traceOn(Gear::Channel::Scr))
        Gear::trace(Gear::Channel::Scr, "SCR take-in %08X %s\n", keyOrToken,
                    world_.library().nameOf(keyOrToken).c_str());

    return result;
}

std::optional<u32> Environment::objectRef(u32 serial) {
    // 0x66E120 -> 0x606D50 returns null for a dead or absent reference. The DLL's
    // Exec_GetPlayerObject (0x102DF010) obtains OBJ_ObjRefGet; its 64-bit host wrapper
    // returns the object's serial to the SCR interpreter [I, T108].
    if (!serial) return 0;
    LyN::Objects::GameObject* selected = world_.loadedObjectBySerial(serial);
    if (!selected) return 0;
    const u32 word = world_.scrObjectWord(selected);
    if (!word) return std::nullopt;

    return word;
}

u32 Environment::nextToken() {
    // The PC stores an even pointer. The bytecode is 32-bit, so a 64-bit host keeps an
    // even stable ID and maps it back at the native boundary (T108).
    const u32 id = nextHandle_;
    nextHandle_ += 2;

    return id;
}

u32 Environment::handle(LyN::Objects::Modifier* modifier) {
    if (!modifier) return 0;
    if (const auto found = reverseHandles_.find(modifier); found != reverseHandles_.end()) return found->second;
    const u32 id = nextToken();
    handles_.emplace(id, Handle{modifier->owner() ? modifier->owner()->serial : 0, modifier});
    reverseHandles_.emplace(modifier, id);

    return id;
}

LyN::Objects::Modifier* Environment::modifier(u32 id) const {
    if (!id) return nullptr;
    const auto found = handles_.find(id);
    if (found == handles_.end()) return nullptr;
    if (!found->second.ownerSerial)
        return world_.worldModifierAlive(found->second.pointer) ? found->second.pointer : nullptr;
    LyN::Objects::GameObject* owner = world_.loadedObjectBySerial(found->second.ownerSerial);
    if (!owner) return nullptr;
    for (const auto& item : owner->modifiers())
        if (item.get() == found->second.pointer) return item.get();

    return nullptr;
}

std::optional<u32> Environment::modifierRef(u32 reference, u32 selectedObject) {
    // 0x66E140: bit 0 marks an encoded reference, bits 17..31 its component type,
    // bits 1..15 its ordinal, and bit 16 selects the main world rather than the
    // object in the SCR interpreter's +0x24008 slot (0x6FBD40).
    if (!(reference & 1u)) return reference;
    const u32 type = reference >> 17;
    const i32 ordinal = i32((reference & 0xffffu) >> 1);
    LyN::Objects::Modifier* selected = nullptr;

    if (reference & 0x10000u) {
        // [I, T108] The host's combined world-modifier list represents the PC
        // main world at DAT_00D32724+0xC. The type/ordinal lookup itself is
        // 0x6A2980 -> 0x6A2B50.
        selected = world_.worldModifierByGlobalIndex(type, ordinal);
    } else {
        LyN::Objects::GameObject* target = object(selectedObject);
        selected = target ? LyN::Objects::Modifier::from(LyN::Objects::OBJ_MDFGet(target, type, ordinal)) : nullptr;
    }

    return handle(selected);  // PC 0x6339A0 returns null for an absent component.
}

u32 Environment::animHandle(LyN::K3D::MatAnimInstance* instance) {
    if (!instance) return 0;
    if (const auto old = reverseAnimHandles_.find(instance); old != reverseAnimHandles_.end()) {
        const auto live = animHandles_.at(old->second).lock();
        if (live && live.get() == instance) return old->second;
    }

    const u32 id = nextToken();
    animHandles_[id] = instance->shared_from_this();
    reverseAnimHandles_[instance] = id;
    return id;
}

std::shared_ptr<LyN::K3D::MatAnimInstance> Environment::anim(u32 id) const {
    const auto found = animHandles_.find(id);
    return found == animHandles_.end() ? nullptr : found->second.lock();
}

u32 Environment::subFxToken(u32 modifierHandle, LyN::Particles::Emitter* emitter) {
    if (!emitter) return 0;
    if (auto found = reverseSubFxTokens_.find(emitter); found != reverseSubFxTokens_.end()) return found->second;
    const u32 token = nextToken();
    subFxTokens_.emplace(token, SubFx{modifierHandle, emitter});
    reverseSubFxTokens_.emplace(emitter, token);

    return token;
}

std::optional<Environment::SubFx> Environment::subFx(u32 token) const {
    const auto found = subFxTokens_.find(token);
    return found == subFxTokens_.end() ? std::nullopt : std::optional<SubFx>(found->second);
}

u32 Environment::materialToken(u32 visualHandle) {
    const u32 token = nextToken();
    materialTokens_.emplace(token, visualHandle);
    return token;
}

std::optional<u32> Environment::materialVisual(u32 token) const {
    const auto found = materialTokens_.find(token);
    return found == materialTokens_.end() ? std::nullopt : std::optional<u32>(found->second);
}

}  // namespace LyN::Script
