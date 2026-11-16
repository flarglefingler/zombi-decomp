#pragma once

#include "Gear/Logging/Log.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Reflection/Reflection.h"

// A gamecode class's registration with the engine's class registrator (0x100E88A0 is
// PlayableActor's): unless its name hash is registered already, the class and how to create an
// instance from an object's values (Abi/Reflection.h). T names itself with `kClassName` and is built
// from a reflx::View (the instance's .reflx over the class's .rflxi).
namespace Rabbids {

template <class T>
ai::Model* createInstance(const reflx::Resource* instance, const reflx::Resource* defaults) {
    try {
        const reflx::Reflected values(*instance, defaults);
        return new T(values.view());
    } catch (const std::exception& e) {
        Gear::logCoded("Rabbids", Gear::Severity::Error, 9002, "%s: %s", T::kClassName, e.what());
        return nullptr;
    }
}

template <class T>
void registerClass() {
    const u32 hash = reflx::hashName(T::kClassName);
    if (!g_reflx_ClassRegistratorInterface->classIsRegistered(hash))
        g_reflx_ClassRegistratorInterface->classRegister(hash, T::kClassName, &createInstance<T>);
}

// The first of an object's AI instances that is a T (0x1001AE70 for the actor, 0x102D7300 for
// the camera: OBJ_MDFGet(object, 0x45, i) and ai::EngineInterface vt+0x2C for each, until the
// class registrator says the instance's class is the one asked for). [I] The class test is C++'s
// here, not the registrator's.
template <class T>
T* instanceOf(OBJ* object) {
    for (i64 i = 0;; i++) {
        MDF* m = g_AIFunctionTable->OBJ_MDFGet(object, 0x45, i);
        if (!m) return nullptr;
        if (T* t = dynamic_cast<T*>(g_ai_EngineInterface->modelGet(m))) return t;
    }
}

}  // namespace Rabbids
