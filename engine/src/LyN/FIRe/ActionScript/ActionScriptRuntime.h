#pragma once

#include <cstdarg>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/Gc.h"
#include "FIRe/ActionScript/Value.h"

namespace LyN::FIRe {
class DisplayObject;
class MovieClip;
class Movie;
class TextField;
struct TextLayout;
}  // namespace LyN::FIRe

// A movie's ActionScript runtime (docs/formats/fire.md 8.5): the heap, `_global` and the
// built-in classes, the conversions and calls that run script code, the action queue, the
// classes registered for symbols, and the link to the player it runs in. One per player, as
// FIRe gives each player its own (the global set-up 0xAF9170 runs per player root).
//
// Host: what the runtime asks of the player it runs in. Runtime: the runtime itself (the call
// stack depth, the errors it logs, the random generator, the garbage collection between frames).
namespace LyN::FIRe::ActionScript {

class ActionQueue;
class ArrayObject;
class ExtendedEvents;
class StageObject;
class Intervals;
class Tweens;

// What the runtime asks of the player it runs in (fire::Player)
class Host {
public:
    virtual ~Host() = default;

    // getTimer (GetTime, 0x34): milliseconds since the movie loaded (0xB21639)
    virtual u32 timer() = 0;
    virtual MovieClip& root() = 0;
    virtual const Movie& movie() = 0;

    // fscommand2 (0x2D, 0xB1EC10): the command and its arguments to the host; the result pushed
    virtual Value fscommand2(Runtime& runtime, const std::string& command, Args args) = 0;

    // A text field's layout (textWidth, textHeight, its bounds)
    virtual const TextLayout& layout(const TextField& field) = 0;

    // Localizer.getText(id, args...): the host's text (0xB10030), undefined for none
    virtual Value localize(Runtime& runtime, Args args) { return Value(); }

    // _fireDPSId set to a string (0xAFDFB0 case 0x18 -> 0xC3A150): the object registered under it
    // with the player (FIRe/Manager.h)
    virtual void dpsRegister(const std::string& name, DisplayObject& display) {}

    // 0xAFDFB0 case 0x18 -> 0xC3A440: clear the old registration before any assignment.
    virtual void dpsUnregister(DisplayObject& display) {}

    // The movie's pointer (the position of the last mouse event, display pixels) taken into an
    // object's own space in twips (0xAF90B0: the matrices from the object up to the root, then the
    // stage's in pixels, inverted; docs/formats/fire.md 8.12): false before the first mouse event,
    // when _xmouse and _ymouse read 0 (0xAF79F0 case 0x14 / 0x15)
    virtual bool pointerInto(const DisplayObject& display, i32& xTwips, i32& yTwips) { return false; }
};

class Runtime {
public:
    Runtime(Host& host, u8 swfVersion);
    ~Runtime();
    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    Heap& heap() { return heap_; }
    Host& host() { return host_; }
    u8 swfVersion() const { return swfVersion_; }

    Object* global() const { return global_; }
    void setGlobal(Object* globalObject) { global_ = globalObject; }

    // The built-in classes' prototypes and the constructors the natives need
    struct Classes {
        Object* objectProto = nullptr;
        Object* functionProto = nullptr;
        Object* arrayProto = nullptr;
        Object* stringProto = nullptr;
        Object* numberProto = nullptr;
        Object* booleanProto = nullptr;
        Object* movieClipProto = nullptr;
        Object* textFieldProto = nullptr;
        Object* textFormatProto = nullptr;
        Function* object = nullptr;
        Function* array = nullptr;
        Function* string = nullptr;
        Function* number = nullptr;
        Function* boolean = nullptr;
        Function* textFormat = nullptr;
    };

    Classes& classes() { return classes_; }

    // Making objects
    Object* makeObject();
    ArrayObject* makeArray(Args elements = {});

    // A native function (__proto__ Function.prototype); with a prototype object, the class's
    // `prototype` (DontEnum | DontDelete) and its `constructor`
    NativeFunction* makeNative(NativeFn function, NativeFn constructor = nullptr, Object* prototype = nullptr);

    // A native method set on an object (DontEnum, as ASSetNative leaves them after the
    // bootstrap's ASSetPropFlags)
    void defineMethod(Object* object, const std::string& name, NativeFn function, u8 attributes = kDontEnum);

    // A native getter / setter pair (ASSetNativeAccessor's)
    void defineAccessor(Object* object, const std::string& name, NativeFn getter, NativeFn setter,
                        u8 attributes = kDontEnum);

    // Conversions (ECMA-262 with Flash 8's differences, SWF 7+)
    f64 toNumber(const Value& value);
    std::string toString(const Value& value);
    bool toBoolean(const Value& value) const;
    i32 toInt32(const Value& value);

    // ToPrimitive (number hint): valueOf for objects other than clips
    Value toPrimitive(const Value& value);

    // Primitives boxed (String, Number, Boolean); null for undefined / null
    Object* toObject(const Value& value);
    std::string typeOf(const Value& value);

    // Calls: any value (a non-function gives undefined)
    Value call(const Value& function, const Value& thisVal, Args args);
    Value construct(const Value& function, Args args);

    // The action queue (DoAction, constructors, event methods)
    ActionQueue& queue() { return *queue_; }

    // Object.registerClass: a symbol's constructor
    void registerClass(const std::string& symbol, Value constructor);
    Function* registeredClass(const std::string& symbol);

    // The script object of a display object (made with the MovieClip or TextField prototype)
    StageObject* objectFor(DisplayObject& display);

    ExtendedEvents& extendedEvents() { return *extendedEvents_; }
    Intervals& intervals() { return *intervals_; }
    Tweens& tweens() { return *tweens_; }

    // The four global registers (StoreRegister outside DefineFunction2)
    Value globalRegisters[4];

    // The last constant pool defined: a block's code starts with it (Flash keeps it between
    // blocks; every block of the movies defines its own)
    std::shared_ptr<const ConstantPool> constantPool;

    // The running script function (arguments.caller)
    ScriptFunction* currentCallee = nullptr;

    // The running code's `this` (a function that preloads or suppresses its own takes it)
    const Value* currentThis = nullptr;

    // RandomNumber and Math.random: FIRe's generator (0xB32DF0), seeded from the host's getTimer at
    // first use (the offline runs' clock is the engine's, so they repeat)
    u32 random();

    // An error the movie's code hit (an unknown action, a call depth past the limit): logged once
    // per message, counted
    void error(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
    size_t errorCount() const { return errors_; }
    const std::vector<std::string>& errorMessages() const { return errorList_; }

    // ZD_FIRE_TRACE: every action as it runs (1), the calls and events (2); trace() output always
    // goes to the trace sink when one is set (FIRe itself drops it: action 0x26 is Pop, 0xB201F0)
    int traceLevel() const { return traceLevel_; }
    void setTraceSink(std::function<void(const std::string&)> sink) { traceSink_ = std::move(sink); }

    // Trace as Flash does it (the value's ToString to the sink) rather than FIRe's Pop: for running
    // other SWF files' tests (zd_fire --run-swf)
    bool flashTrace = false;
    void traceOutput(const std::string& text);

    // How many script calls are running (Activation.cpp counts them and stops at its kMaxCallDepth)
    u32 callDepth = 0;

    // Frees what isn't reachable from the globals, the queue and `roots` (the display list's
    // objects): between frames only
    size_t collect(const std::function<void(Tracer&)>& roots);

private:
    Host& host_;
    u8 swfVersion_;
    Heap heap_;
    Object* global_ = nullptr;
    Classes classes_;
    std::unique_ptr<ActionQueue> queue_;
    std::unique_ptr<ExtendedEvents> extendedEvents_;
    std::unique_ptr<Intervals> intervals_;
    std::unique_ptr<Tweens> tweens_;
    std::unordered_map<std::string, Value> registered_;
    std::unordered_set<std::string> errorsSeen_;
    std::vector<std::string> errorList_;
    size_t errors_ = 0;
    int traceLevel_ = 0;
    std::function<void(const std::string&)> traceSink_;
    u32 randomState_ = 0;  // 0xB32DF0: seeded from the clock at first use
};

}  // namespace LyN::FIRe::ActionScript
