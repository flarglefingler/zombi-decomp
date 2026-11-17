#pragma once

#include "Gear/Types.h"
#include "FIRe/ActionScript/X87.h"

// The two routines of the number conversions that the checks reach directly (number_string.cpp).
namespace LyN::FIRe::ActionScript {

// 0xAFBE50: v x 10^n, by squaring 10, every step at the x87 precision now in force
x87::Extended scale10(i32 exponent, f64 value);

// 0xAF3340: the decimal number at the start of a string, white space first, `strict`: all of it
bool parseDecimal(const char* text, bool strict, f64& out);

}  // namespace LyN::FIRe::ActionScript
