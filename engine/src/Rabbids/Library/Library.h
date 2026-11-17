#pragma once

#include "Abi/AiEngineInterface.h"
#include "Abi/AiFunctionTable.h"
#include "Abi/Display.h"
#include "Abi/Input.h"
#include "Abi/FIRe.h"
#include "Abi/Loading.h"
#include "Abi/Msvcr110.h"
#include "Abi/SaveGame.h"
#include "Abi/UserManager.h"
#include "Abi/Navigation.h"
#include "Abi/Physics.h"
#include "Abi/Reflection.h"
#include "Abi/SLibAi.h"
#include "Abi/SnfInterface.h"
#include "Abi/SnkInterface.h"
#include "Abi/SnlInterface.h"
#include "Abi/Texts.h"
#include "Abi/TextureProjector.h"
#include "Abi/BootEnvironment.h"
#include "Gear/Logging/Log.h"
#include "Rabbids/Reflection/Reflection.h"

// The gamecode library's shared plumbing: the engine interface pointers the gamecode keeps (the DLL's
// globals, filled once by rabbids_Library_start in Library.cpp) and the helpers that register a gamecode
// class with the engine's class registrator (createInstance, registerClass) or find an object's AI
// instance of a class (instanceOf). The gamecode reaches the engine only through these pointers
// (docs/conventions.md, the engine / gamecode boundary; docs/deviations.md T335 for the CRT's rand).
// Was: Interfaces.h, ClassRegistration.h

namespace Rabbids {

// The engine's interfaces as the gamecode keeps them: rabbids_Library_start (Rabbids/Library/Library.cpp)
// asks the registry for each by name and fills these, the DLL's globals (named as
// tools/ghidra/ZombiApplyNames.java names them). The gamecode reaches the engine only through
// them.
extern const ai::AIFunctionTable* g_AIFunctionTable;                           // 0x1035C308
extern io::Interface* g_io_Interface;                                          // the pad tests' LyN IO interface
extern ai::EngineInterface* g_ai_EngineInterface;                              // 0x1035C2E4
extern physics::Interface* g_physics_Interface;                                // 0x1039A0B8
extern reflx::ClassRegistratorInterface* g_reflx_ClassRegistratorInterface;    // 0x1035C2F8
extern reflx::IdentifiableServicesInterface* g_reflx_IdentifiableServicesInterface;
extern LyNUserManagerInterface* g_LyNUserManagerInterface;                     // 0x1039A0CC
extern slib::ai* g_slib_ai;                                                    // 0x1039A0DC
extern snk::Interface* g_snk_Interface;                                        // 0x1039A11C
extern snf::Interface* g_snf_Interface;                                        // 0x1039A120
extern snl::Interface* g_snl_Interface;                                        // 0x1039A124
extern TeXTs::DialogSDK* g_TeXTs_DialogSDK_Interface;                          // (named by tools/ghidra)
extern navigation::Interface* g_navigation_Interface;                          // 0x1039A0BC
extern FIRe::FIRe_Interface* g_FIRe_FIRe_Interface;                            // 0x10397C80
extern K3D_TextureProjectorManager* g_Interface;                               // 0x1039A0B4 ("Interface")
extern loading::Interface* g_loading_Interface;                                // 0x1039A0E4
extern lynutils::DisplayInterface* g_lynutils_DisplayInterface;                // 0x10397C8C
extern savegame::SaveInterface* g_savegame_SaveInterface;                      // 0x1039A114
extern bootEnvironment::Interface* g_bootEnvironment_Interface;                // 0x1035C2E0
extern msvcr110::Interface* g_msvcr110_Interface;                              // [I] the CRT's rand() (T335)

// A gamecode class's registration with the engine's class registrator (0x100E88A0 is
// PlayableActor's): unless its name hash is registered already, the class and how to create an
// instance from an object's values (Abi/Reflection.h). T names itself with `kClassName` and is built
// from a reflx::View (the instance's .reflx over the class's .rflxi).
template <class T>
ai::Model* createInstance(const reflx::Resource* instance, const reflx::Resource* defaults) {
    constexpr i32 kInstanceCreateFailedLogCode = 9002;  // the log code of a class whose constructor threw

    try {
        const reflx::Reflected values(*instance, defaults);
        return new T(values.view());
    } catch (const std::exception& e) {
        Gear::logCoded("Rabbids", Gear::Severity::Error, kInstanceCreateFailedLogCode, "%s: %s", T::kClassName,
                       e.what());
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
    constexpr i64 kAiModifierType = 0x45;  // the AI modifier's component class (69, OBJ_MDFGet's type argument)

    for (i64 i = 0;; i++) {
        MDF* modifier = g_AIFunctionTable->OBJ_MDFGet(object, kAiModifierType, i);
        if (!modifier) return nullptr;

        if (T* instance = dynamic_cast<T*>(g_ai_EngineInterface->modelGet(modifier))) return instance;
    }
}

}  // namespace Rabbids
