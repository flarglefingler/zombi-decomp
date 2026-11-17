#pragma once

// The built-in classes and functions FIRe's ActionScript has (docs/formats/fire.md 8.5): the
// Flash 8 set its bootstrap movies define (0xCFE390 and 0xD02060, run by the global set-up
// 0xAF9170 on ASnative tables, 0xAD72F0), as far as the nine movies use them, and FIRe's own
// (ExtendedEvents, Localizer, Timer, ASClass, fire.utils.Tween / FireTween). One file per class.
// [I] The bootstrap makes most classes on first use (its _global.__resolve); here they're made at
// once, which the scripts can't tell apart but by enumerating _global (all DontEnum either way:
// 0xAF9170 flags every _global property it finds).
namespace LyN::FIRe::ActionScript {

class Runtime;
class Object;

void installBuiltins(Runtime& runtime);

// Each class on _global (the prototypes the runtime keeps are set in its Classes)
void installObjectClass(Runtime& runtime, Object* global);
void installFunctionClass(Runtime& runtime, Object* global);
void installArrayClass(Runtime& runtime, Object* global);
void installStringClass(Runtime& runtime, Object* global);
void installNumberClass(Runtime& runtime, Object* global);
void installBooleanClass(Runtime& runtime, Object* global);
void installMath(Runtime& runtime, Object* global);
void installGlobalFunctions(Runtime& runtime, Object* global);
void installAsBroadcaster(Runtime& runtime, Object* global);
void installMovieClipClass(Runtime& runtime, Object* global);
void installTextFieldClass(Runtime& runtime, Object* global);
void installTextFormatClass(Runtime& runtime, Object* global);
void installErrorClasses(Runtime& runtime, Object* global);
void installColorClass(Runtime& runtime, Object* global);
void installSoundClass(Runtime& runtime, Object* global);
void installFireGlobals(Runtime& runtime, Object* global);

}  // namespace LyN::FIRe::ActionScript
