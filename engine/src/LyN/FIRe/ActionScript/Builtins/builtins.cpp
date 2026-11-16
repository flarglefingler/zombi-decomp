#include "FIRe/ActionScript/Builtins/Builtins.h"

#include "FIRe/ActionScript/ExtendedEvents.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

namespace LyN::FIRe::ActionScript {

void installBuiltins(Runtime& rt) {
    Runtime::Classes& c = rt.classes();

    // Object and Function first: every other object's prototypes
    c.objectProto = rt.heap().make<Object>();
    c.functionProto = rt.heap().make<Object>(Value(c.objectProto));

    // _global (0xAF9170's first object, 0xB06E50, made before Object is) has no prototype, as
    // Flash's: it traces "[type Object]" [I: Flash's; where FIRe's object takes Object.prototype
    // (the context's +0x508, 0xAE0A10) not traced]
    Object* global = rt.heap().make<Object>();
    rt.setGlobal(global);

    installObjectClass(rt, global);
    installFunctionClass(rt, global);
    installArrayClass(rt, global);
    installBooleanClass(rt, global);
    installStringClass(rt, global);
    installNumberClass(rt, global);
    installMovieClipClass(rt, global);
    installAsBroadcaster(rt, global);
    installGlobalFunctions(rt, global);
    installMath(rt, global);
    installTextFieldClass(rt, global);
    installTextFormatClass(rt, global);
    installErrorClasses(rt, global);
    installColorClass(rt, global);
    installSoundClass(rt, global);
    rt.extendedEvents().install(rt, global);
    installFireGlobals(rt, global);

    // 0xAF9170, after the bootstrap: every property of _global DontEnum
    for (auto& [name, p] : global->properties().entries()) p.attributes |= kDontEnum;
}

}  // namespace LyN::FIRe::ActionScript
