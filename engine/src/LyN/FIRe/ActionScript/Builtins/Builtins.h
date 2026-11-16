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

void installBuiltins(Runtime& rt);

// Each class on _global (the prototypes the runtime keeps are set in its Classes)
void installObjectClass(Runtime& rt, Object* global);
void installFunctionClass(Runtime& rt, Object* global);
void installArrayClass(Runtime& rt, Object* global);
void installStringClass(Runtime& rt, Object* global);
void installNumberClass(Runtime& rt, Object* global);
void installBooleanClass(Runtime& rt, Object* global);
void installMath(Runtime& rt, Object* global);
void installGlobalFunctions(Runtime& rt, Object* global);
void installAsBroadcaster(Runtime& rt, Object* global);
void installMovieClipClass(Runtime& rt, Object* global);
void installTextFieldClass(Runtime& rt, Object* global);
void installTextFormatClass(Runtime& rt, Object* global);
void installErrorClasses(Runtime& rt, Object* global);
void installColorClass(Runtime& rt, Object* global);
void installSoundClass(Runtime& rt, Object* global);
void installFireGlobals(Runtime& rt, Object* global);

}  // namespace LyN::FIRe::ActionScript
