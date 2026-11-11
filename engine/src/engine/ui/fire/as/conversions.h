#pragma once

#include <string>

#include "core/types.h"

// The conversions between numbers and strings that need no objects (ECMA-262 2nd edition's, with
// Flash 8's differences; docs/formats/fire.md 8.5), and ActionScript's UTF-16 strings over the
// engine's UTF-8 ones. [I] FIRe's own conversion routines aren't traced: these are Flash Player
// 8's rules, which FIRe (Adobe's player core, "FIRE 9,1,116,0") is taken to share.
namespace fire::as {

// ToString of a number: integers in the int32 range as such, others with 15 significant digits,
// rounded half up on the 16th, exponential below 1e-5 and from 1e15 ("1e+21", "1.5e-7").
std::string numberToString(f64 n);

// ToNumber of a string (SWF 6+): "0x..." hexadecimal and "0..." octal integers (an int32, NaN
// past it), else a decimal number with optional sign, fraction and exponent, leading white space
// allowed, nothing after it (NaN otherwise; "" is NaN).
f64 stringToNumber(const std::string& s);

// parseFloat: the longest decimal prefix after white space (NaN if none).
f64 parseFloatPrefix(const std::string& s);

// parseInt(s, radix): radix 0 when not given (auto-detects "0x" and octal "0").
f64 parseIntString(const std::string& s, i32 radix, bool radixGiven);

// ECMA ToInt32 / ToUint32 (wrapping modulo 2^32, NaN and infinities 0).
i32 toInt32(f64 n);
u32 toUint32(f64 n);

// UTF-8 <-> UTF-16 (invalid UTF-8 bytes become U+FFFD)
std::u16string toUtf16(const std::string& s);
std::string toUtf8(const std::u16string& s);
std::string toUtf8(char16_t c);
// True when every byte is ASCII (then UTF-16 indices are byte indices)
bool isAscii(const std::string& s);

}  // namespace fire::as
