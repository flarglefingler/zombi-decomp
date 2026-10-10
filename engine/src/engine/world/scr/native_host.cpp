#include "scr/native_host.h"

#include "abi/reflx.h"
#include "ai/class_registrator.h"
#include "ai/modifier.h"
#include "obj/game_object.h"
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
    // 0x6688B0 receives the selected SCR object context. Only an object loaded into the world
    // can expose its class-69 modifiers. The PC returns -1 if the method cannot be found.
    obj::GameObject* target = world_.loadedObject(object);
    return target ? callOnObject(*target, world_.classes(), name, stock) : -1;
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
