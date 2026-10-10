#include "scr/native_host.h"

#include "abi/reflx.h"
#include "ai/class_registrator.h"
#include "ai/modifier.h"
#include "k3d/material_anim/material_anim.h"
#include "k3d/material_anim/material_anim_natives.h"
#include "obj/game_object.h"
#include "obj/modifier.h"
#include "obj/natives.h"
#include "wor/objects.h"

namespace scr {
namespace {

// ZOMBI.exe 0x680C20, also the DLL's 0x1000B040. Use the engine's own copy of the hash so the
// SCR dispatcher does not link to the gamecode reflection implementation.
u32 methodHash(std::string_view name) {
    u32 hash = 0;
    for (const char c : name) {
        const u64 value = (u64(hash) * 61) ^ u64(i64(static_cast<signed char>(c)) - 32);
        hash = u32(value >> 32) ^ u32(value);
    }
    return hash;
}

}  // namespace

i32 WorldNativeHost::callAINative(u32 object, std::string_view name, std::span<u8> stock) {
    // 0x6688B0 receives the selected SCR object context. The PC has already loaded the level's
    // objects; this host takes a placed object in on demand (T22) before searching class 69.
    obj::GameObject* target = world_.levelObject(object, false);
    return target ? callOnObject(*target, world_.classes(), name, stock) : -1;
}

u32 WorldNativeHost::handle(obj::Modifier* modifier) {
    if (!modifier) return 0;
    if (const auto found = reverseHandles_.find(modifier); found != reverseHandles_.end())
        return found->second;
    // The PC stores an even pointer. The bytecode is 32-bit, so a 64-bit host keeps an
    // even stable ID and maps it back at the native boundary (T108).
    const u32 id = nextHandle_;
    nextHandle_ += 2;
    handles_.emplace(id, Handle{modifier->owner() ? modifier->owner()->zd_serial : 0,
                                modifier->type(), modifier->id(), modifier});
    reverseHandles_.emplace(modifier, id);
    return id;
}

obj::Modifier* WorldNativeHost::modifier(u32 id) const {
    if (!id) return nullptr;
    const auto found = handles_.find(id);
    if (found == handles_.end()) return nullptr;
    if (!found->second.ownerSerial) {
        obj::Modifier* active = world_.worldModifierById(found->second.worldType, found->second.worldId);
        return active == found->second.pointer ? active : nullptr;
    }
    obj::GameObject* owner = world_.loadedObjectBySerial(found->second.ownerSerial);
    if (!owner) return nullptr;
    for (const auto& item : owner->modifiers())
        if (item.get() == found->second.pointer) return item.get();
    return nullptr;
}

std::optional<u32> WorldNativeHost::objectModifierGet(u32 object, u32 type, i32 index) {
    obj::GameObject* target = world_.levelObject(object, false);
    // 0x754610 -> OBJ_MDFGet returns null if the object or requested modifier is absent.
    zd_MDF* found = target ? obj::OBJ_MDFGet(target, type, index) : nullptr;
    return handle(obj::Modifier::from(found));
}

std::optional<u32> WorldNativeHost::worldModifierGetById(u32 type, i32 id) {
    // 0x755890 -> 0x6CC350: last matching world's own modifier.
    return handle(world_.worldModifierById(type & 0xFFFFu, id));
}

std::optional<u32> WorldNativeHost::objectControlGet(u32 object) {
    obj::GameObject* target = world_.levelObject(object, false);
    return target ? std::optional<u32>(target->control) : std::nullopt;
}

bool WorldNativeHost::objectControlApplySet(u32 object, bool on) {
    obj::GameObject* target = world_.levelObject(object, false);
    if (!target) return false;
    obj::OBJ_ControlApplySet(target, on);
    return true;
}

bool WorldNativeHost::objectControlRenderSet(u32 object, bool on) {
    obj::GameObject* target = world_.levelObject(object, false);
    if (!target) return false;
    obj::OBJ_ControlRenderSet(target, on);
    return true;
}

std::optional<u32> WorldNativeHost::objectCustomBitsGet(u32 object) {
    obj::GameObject* target = world_.levelObject(object, false);
    return target ? std::optional<u32>(u32(obj::OBJ_CustomBitsGet(target))) : std::nullopt;
}

bool WorldNativeHost::objectCustomBitsSet(u32 object, u32 set, u32 clear) {
    obj::GameObject* target = world_.levelObject(object, false);
    if (!target) return false;
    obj::OBJ_CustomBitsSet(target, set, clear);
    return true;
}

std::optional<u32> WorldNativeHost::worldPauseIsActive(i32 level) {
    // 0x6B3160: only levels 0 and 1 read the world's pause bits.
    return (level == 0 || level == 1) && world_.paused(level) ? 1u : 0u;
}

bool WorldNativeHost::modifierApplySet(u32 id, bool on) {
    if (id && !modifier(id)) return false;
    obj::MDF_ControlApplySet(modifier(id) ? modifier(id)->handle() : nullptr, on);
    return true;
}

bool WorldNativeHost::modifierRenderSet(u32 id, bool on) {
    if (id && !modifier(id)) return false;
    obj::MDF_ControlRenderSet(modifier(id) ? modifier(id)->handle() : nullptr, on);
    return true;
}

bool WorldNativeHost::modifierFloatSet(u32 id, i32 param, i32 index, f32 value) {
    if (id && !modifier(id)) return false;
    obj::MDF_Setf(modifier(id) ? modifier(id)->handle() : nullptr, param, index, value);
    return true;
}

std::optional<u32> WorldNativeHost::materialAnimCreate(u32 id, i32 sub) {
    obj::Modifier* selected = modifier(id);
    if (id && !selected) return std::nullopt;
    const i64 value = k3d::MATANIM_CreateInstanceAnim(selected ? selected->handle() : nullptr, sub);
    if (!value) return 0;
    auto* instance = reinterpret_cast<k3d::MatAnimInstance*>(value);
    if (const auto old = reverseAnimHandles_.find(instance); old != reverseAnimHandles_.end()) {
        const auto live = animHandles_.at(old->second).lock();
        if (live && live.get() == instance) return old->second;
    }
    const u32 handleId = nextHandle_;
    nextHandle_ += 2;
    animHandles_[handleId] = instance->shared_from_this();
    reverseAnimHandles_[instance] = handleId;
    return handleId;
}

bool WorldNativeHost::materialAnimFloatSet(u32 id, i32 level, i32 param, f32 value) {
    if (!id) return true;  // 0x7D6E30 returns without an instance.
    const auto found = animHandles_.find(id);
    if (found == animHandles_.end()) return false;
    const auto instance = found->second.lock();
    if (!instance) return false;
    k3d::MATANIM_SetFloat(reinterpret_cast<i64>(instance.get()), level, param, value);
    return true;
}

bool WorldNativeHost::materialAnimFloat4Set(u32 id, i32 level, i32 param,
                                             std::array<f32, 4> value) {
    if (!id) return true;  // 0x7D6C20 returns without an instance.
    const auto found = animHandles_.find(id);
    if (found == animHandles_.end()) return false;
    const auto instance = found->second.lock();
    if (!instance) return false;
    k3d::MATANIM_SetFloat4(reinterpret_cast<i64>(instance.get()), level, param,
                           value[0], value[1], value[2], value[3]);
    return true;
}

i32 WorldNativeHost::callOnObject(obj::GameObject& object, const ai::ClassRegistrator& classes,
                                  std::string_view name, std::span<u8> stock) {
    if (stock.size() != 0x8c) return -1;
    const u32 operation = methodHash(name);
    for (const auto& item : object.modifiers()) {
        if (item->type() != ai::kComponent) continue;
        const auto* modifier = dynamic_cast<const ai::Modifier*>(item.get());
        if (!modifier || !modifier->model()) continue;
        const u32 classHash = methodHash(modifier->component().className);
        const reflx::zd_Method* method = classes.method(classHash, operation);
        if (!method || !method->function) continue;
        const reflx::zd_MethodParams params{stock.data(), 0x8c, 0xA423B612u, false};
        return method->function(modifier->model(), &params);
    }
    return -1;
}

}  // namespace scr
