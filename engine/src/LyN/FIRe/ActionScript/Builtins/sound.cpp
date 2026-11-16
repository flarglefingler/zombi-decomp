// Sound (the bootstrap's, ASnative 500): the movies have no sounds (fire.md 8.1); only GreenSock's
// VolumePlugin touches a Sound, so the methods do nothing and the volume reads 100.
#include "FIRe/ActionScript/Builtins/builtins.h"
#include "FIRe/ActionScript/function.h"
#include "FIRe/ActionScript/runtime.h"

namespace fire::as {

void installSoundClass(Runtime& rt, Object* global) {
    Object* proto = rt.makeObject();
    NativeFunction* ctor =
        rt.makeNative(nullptr, [](Runtime& rt, const Value& thisVal, Args) -> Value { return thisVal; }, proto);

    global->define("Sound", Value(static_cast<Object*>(ctor)), kDontEnum);
    for (const char* n : {"getVolume", "getPan"})
        rt.defineMethod(proto, n, [](Runtime& rt, const Value&, Args) -> Value { return Value(100); });
    for (const char* n :
         {"setVolume", "setPan", "setTransform", "getTransform", "stop", "attachSound", "start", "loadSound"})
        rt.defineMethod(proto, n, [](Runtime& rt, const Value&, Args) -> Value { return Value(); });
}

}  // namespace fire::as
