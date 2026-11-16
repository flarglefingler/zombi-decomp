#pragma once

#include "FIRe/ActionScript/Value.h"

// The operators' algorithms (ECMA-262 2nd edition's, with Flash 8's differences; Ruffle's value.rs,
// MIT, read for them): Add2, Equals2, StrictEquals, Less2 / Greater, InstanceOf.
namespace LyN::FIRe::ActionScript {

class Runtime;

// a + b: concatenation when either primitive is a string, else numeric addition
Value add2(Runtime& rt, const Value& a, const Value& b);

// a == b (SWF 6+)
bool abstractEquals(Runtime& rt, const Value& a, const Value& b);

// a === b (NaN equals NaN in Flash)
bool strictEquals(const Value& a, const Value& b);

// a < b: true, false, or undefined when a number is NaN
Value abstractLess(Runtime& rt, const Value& a, const Value& b);

// object instanceof ctor: ctor.prototype on the object's __proto__ chain (or an interface)
bool instanceOf(Runtime& rt, const Value& object, const Value& ctor);

// An object's own stored `prototype`, made an object (instanceof's, ImplementsOp's)
Object* ownPrototype(Runtime& rt, Object* o);

}  // namespace LyN::FIRe::ActionScript
