#pragma once

#include "Gear/Core/Types.h"

// The dispatcher's number operations (0xB201F0's Add 0xB23500, Subtract 0xB24A00, Multiply
// 0xB247B0, Divide 0xB23D30, Modulo 0xB244F0, Increment 0xB241D0, Decrement 0xB23C60, Add2's
// numeric case 0xB231E0): the operands are doubles, the operation happens in the x87 registers at
// the precision of the call (as/x87.h) and the result is stored as a double and pushed through the
// number maker (0xB07100 / 0xB07070), which turns a negative zero into 0.
// docs/formats/fire.md 8.11.
namespace LyN::FIRe::ActionScript::arith {

// The number maker: a result is an int when it is a non-negative whole number below 2^28 (which has
// no sign of zero) and a double otherwise
f64 made(f64 result);

f64 add(f64 a, f64 b);
f64 subtract(f64 a, f64 b);
f64 multiply(f64 a, f64 b);

// 0xB32B90: a zero divisor gives an infinity of the dividend's sign (a zero dividend NaN) whatever
// the zero's sign
f64 divide(f64 a, f64 b);

// 0xB32C90: NaN for a zero divisor, else fmod
f64 modulo(f64 a, f64 b);

}  // namespace LyN::FIRe::ActionScript::arith
