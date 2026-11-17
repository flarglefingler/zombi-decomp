#pragma once

#include "Gear/Types.h"

// The x87 floating-point unit's arithmetic, in software, for the places where FIRe computes in
// the FPU's 80-bit registers (docs/formats/fire.md 8.11). ZOMBI.exe is a 32-bit x86 program, and
// FIRe's ActionScript numbers are doubles in memory but its arithmetic happens in the x87's
// registers: a register holds a 64-bit mantissa, every add, subtract, multiply and divide is
// rounded to the mantissa width the control word's precision field (PC) gives, and a store to a
// double rounds again. The arm64 host has no 80-bit type, so the registers' values are kept here.
//
// The width is not fixed by the program: FIRe's calls that advance or start a movie set the PC
// field to 64 bits and put it back afterwards (0xABFC30, 0xACD3C0: `_controlfp_s(&old, 0, 0)`,
// `_controlfp_s(&x, 0, _MCW_PC)`, ..., `_controlfp_s(&x, old, _MCW_PC)`), and everything else runs
// with whatever the thread had, which Direct3D 9 set to 24 bits when the game created its device
// without D3DCREATE_FPU_PRESERVE [I] (0x59FDF0 passes 0x54).
namespace LyN::FIRe::ActionScript::x87 {

// The size of the x87's 80-bit memory format (FSTP m80fp): 64-bit mantissa, then the sign and exponent word.
constexpr int kExtendedByteCount = 10;

// The PC field of the x87 control word: the mantissa width every operation rounds to.
enum class Precision : u8 {
    Single,    // 24 bits (control word 0x7F)
    Double,    // 53 bits (the CRT's default, 0x27F)
    Extended,  // 64 bits (0x37F: what FIRe's own calls set)
};

// The width FIRe's operations run in now (per thread). Starts as the thread's ambient one.
Precision precision();
void setPrecision(Precision newPrecision);

// The thread's precision outside FIRe's own calls (see the top). [I]
constexpr Precision kAmbientPrecision = Precision::Single;

// Sets the precision for a scope and puts the old one back, as 0xABFC30 does around an advance.
class PrecisionScope {
public:
    explicit PrecisionScope(Precision scopePrecision) : old_(precision()) { setPrecision(scopePrecision); }
    ~PrecisionScope() { setPrecision(old_); }
    PrecisionScope(const PrecisionScope&) = delete;
    PrecisionScope& operator=(const PrecisionScope&) = delete;

private:
    Precision old_;
};

// A value in an x87 register: sign, 64-bit mantissa with its top bit set (the integer bit) and a
// binary exponent, or zero, infinity or NaN.
class Extended {
public:
    Extended() = default;

    static Extended zero(bool negative = false);
    static Extended infinity(bool negative);
    static Extended nan();

    // FLD m64fp / FILD: exact
    static Extended fromDouble(f64 value);
    static Extended fromInt(i64 value);

    // FSTP m64fp: rounded to a double (nearest even), with overflow and denormals
    f64 toDouble() const;

    // FSTP m80fp: the ten bytes
    void toBytes(u8 out[kExtendedByteCount]) const;
    static Extended fromBytes(const u8 in[kExtendedByteCount]);

    bool isZero() const { return kind_ == Kind::Zero; }
    bool isInfinity() const { return kind_ == Kind::Infinity; }
    bool isNaN() const { return kind_ == Kind::NaN; }
    bool negative() const { return neg_; }

    Extended negated() const;

    // FADD, FSUB, FMUL, FDIV: the exact result rounded to the precision
    static Extended add(const Extended& left, const Extended& right, Precision roundTo);
    static Extended sub(const Extended& left, const Extended& right, Precision roundTo);
    static Extended mul(const Extended& left, const Extended& right, Precision roundTo);
    static Extended div(const Extended& left, const Extended& right, Precision roundTo);

    // FUCOM: -1, 0, 1, or 2 when unordered (kUnordered: either is a NaN)
    static int compare(const Extended& left, const Extended& right);
    static constexpr int kUnordered = 2;

private:
    enum class Kind : u8 { Zero, Finite, Infinity, NaN };

    // value = (-1)^neg x mant x 2^(exp - 63), mant's bit 63 set
    Kind kind_ = Kind::Zero;
    bool neg_ = false;
    i32 exp_ = 0;
    u64 mant_ = 0;

    static Extended finite(bool neg, i32 exponent, unsigned __int128 mantissa128, bool sticky, Precision roundTo);
};

// __ftol2_sse (0xAA23A0): the register stored as a double, then truncated to an int (CVTTSD2SI:
// 0x80000000 when it doesn't fit or is NaN).
i32 ftol(const Extended& value);

}  // namespace LyN::FIRe::ActionScript::x87
