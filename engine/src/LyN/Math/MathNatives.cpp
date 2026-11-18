#include "Math/MathNatives.h"

#include <array>
#include <cmath>
#include <optional>
#include <utility>

#include "AiNative/UniverseConfig.h"
#include "Math/Float.h"
#include "Math/Vectors.h"
#include "Script/Evaluator.h"
#include "Script/Registry.h"
#include "World/Objects.h"

// MathNatives: the MTH script natives (random draws, sin/abs/sign, the null tests, blends, vector norm, normalise,
// dot, projections, rotation, the curve getters and COLOR's three channel getters), registered by one function,
// scrRegister, beside the SCR keywords (0x657520). Each is a lambda over the SCR evaluator's stack: it pops its
// arguments (the last argument first), calls the MTH function and pushes the result. The words are the native
// ids the script compiler writes (the high half is the library and slot); the addresses in the comments are the
// exe's stack wrapper and, after the arrow, the routine it calls.
// scrRegister stays one function: cutting it would rename its lambda wrappers.
// Was: natives.

namespace LyN::Math {
namespace {

using LyN::Script::Evaluator;
using LyN::Script::NativeResult;
using Vector = std::array<f32, 3>;

// The native words of the MTH natives (the key each is registered under)
constexpr u32 kScrIntRandSeed = 0x20420000;            // MTH_IntRandSeed (0x651750)
constexpr u32 kScrFloatRandSeed = 0x20320000;          // MTH_FloatRandSeed (0x6507C0)
constexpr u32 kScrFloatSin = 0x20080000;               // MTH_FloatSin (0x650BD0)
constexpr u32 kScrFloatAbs = 0x200A0000;               // MTH_FloatAbs (0x64F3E0)
constexpr u32 kScrFloatSign = 0x200B0000;              // MTH_FloatSign (0x650B30)
constexpr u32 kScrFloatNullEpsilon = 0x202B0000;       // MTH_FloatNullEpsilon (0x6503D0)
constexpr u32 kScrVecNullEpsilon = 0x1FEC0000;         // MTH_VecNullEpsilon (0x653870)
constexpr u32 kScrVecBlend = 0x1FDF0000;               // the clamped linear vector blend (0x652E10)
constexpr u32 kScrVecBlendRotate = 0x1FE00000;         // MTH_VecBlendRotate (0x652DE0)
constexpr u32 kScrVecAngle = 0x1FE40000;               // the signed angle about an axis (0x652C00)
constexpr u32 kScrVecProjSegmentOnPlan = 0x1FEA0000;   // MTH_VecProjSegmentOnPlan (0x653A80)
constexpr u32 kScrVecProjSegmentOnSegment = 0x1FEB0000;  // MTH_VecProjSegmentOnSegment (0x653B40)
constexpr u32 kScrVecRotate = 0x1FE60000;              // rotate a vector about an axis (0x653CA0)
constexpr u32 kScrFloatRand = 0x200E0000;              // MTH_FloatRand (0x650800)
constexpr u32 kScrFloatBlend = 0x200D0000;             // MTH_FloatBlend (0x64F540)
constexpr u32 kScrFloatLimit = 0x201B0000;             // MTH_FloatLimit (0x64FDE0)
constexpr u32 kScrVecNorm = 0x1FD80000;                // MTH_VecNorm (0x653680)
constexpr u32 kScrVecNormalize = 0x1FD90000;           // MTH_VecNormalize (0x653710)
constexpr u32 kScrVecDotProduct = 0x1FD60000;          // MTH_VecDotProduct (0x6530C0)
constexpr u32 kScrFloatCurve = 0x20240000;             // MTH_FloatCurve (0x64FB60)
constexpr u32 kScrColorCurve = 0x202F0000;             // MTH_ColorCurve (0x64F030)
constexpr u32 kScrFloatCurveMarkerSet = 0x202E0000;    // MTH_FloatCurveMarkerSet (0x64F710)
constexpr u32 kScrFloatCurveMinX = 0x20270000;         // the curve's +0 (0x64F920)
constexpr u32 kScrFloatCurveMinY = 0x20280000;         // the curve's +8 (0x64F9A0)
constexpr u32 kScrFloatCurveMaxX = 0x20290000;         // the curve's +4 (0x64F820)
constexpr u32 kScrFloatCurveMaxY = 0x202A0000;         // the curve's +0xC (0x64F8A0)
constexpr u32 kScrColorGetRed = 0x1C210000;            // COLOR_GetRed (0x64B110)
constexpr u32 kScrColorGetGreen = 0x1C220000;          // the green getter of the COLOR natives (0x64B050)
constexpr u32 kScrColorGetBlue = 0x1C230000;           // the blue getter of the COLOR natives (0x64AF90)

// A packed colour's channel bytes: the shift of each channel and the byte mask
constexpr u32 kColorRedShift = 0;
constexpr u32 kColorGreenShift = 8;
constexpr u32 kColorBlueShift = 16;
constexpr u32 kColorChannelMask = 0xFF;

// The tolerances of the natives' null tests
constexpr f32 kNullVectorEpsilon = 0.0001f;  // |component| <= this (0xC94B14)
constexpr f32 kRotateNullTolerance = 1.0e-7f;  // MTH_VecRotate: a source this small in every component rotates to zero

// The marker's flag in the shared curve (flags |= 4, 0x64F790)
constexpr u32 kCurveMarkerFlag = 4;

// A .crv reference's curve: the world's cache (the engine's, which the gamecode's reflection
// curves share), null for 0; nullopt when the reference doesn't load
std::optional<LyN::K3D::Curve*> resolveCurve(LyN::Script::Environment& environment, u32 key) {
    if (!key) return nullptr;

    LyN::K3D::Curve* loaded = environment.world().curves().getMutable(key);

    return loaded ? std::optional<LyN::K3D::Curve*>(loaded) : std::nullopt;
}

// 0x653A80 / 0x653B40 -> 0xB6C7B0 / 0xB6C8D0: the part of a segment off the axis or along it
Vector projectOnAxis(const Vector& source, const Vector& axis, bool offAxis) {
    const f32 length = std::sqrt((axis[0] * axis[0] + axis[1] * axis[1]) + axis[2] * axis[2]);
    Vector unit{};
    if (length != 0.0f) {
        const f32 inverse = 1.0f / length;
        for (size_t i = 0; i < 3; ++i) unit[i] = axis[i] * inverse;
    }

    const f32 projection = (source[0] * unit[0] + source[1] * unit[1]) + source[2] * unit[2];
    Vector result{};
    for (size_t i = 0; i < 3; ++i) result[i] = offAxis ? source[i] - unit[i] * projection : unit[i] * projection;

    return result;
}

}  // namespace

void scrRegister(LyN::Script::Registry& registry) {
    registry.add(kScrIntRandSeed, [](Evaluator& evaluator) {  // 0x651750 -> seeded generator vt+0x2C (0xB92B70)
        const i32 max = i32(evaluator.popWord());
        const i32 min = i32(evaluator.popWord());
        evaluator.pushWord(u32(randomSeed().range(min, max)));

        return NativeResult{};
    });

    registry.add(kScrFloatRandSeed, [](Evaluator& evaluator) {  // 0x6507C0 -> seeded generator vt+0x30 (0xB92B30)
        const f32 max = evaluator.popFloat();
        const f32 min = evaluator.popFloat();
        evaluator.pushFloat(randomSeed().floatRange(min, max));

        return NativeResult{};
    });

    registry.add(kScrFloatSin, [](Evaluator& evaluator) {  // 0x650BD0: MTH_FloatSin
        evaluator.pushFloat(std::sin(evaluator.popFloat()));

        return NativeResult{};
    });

    registry.add(kScrFloatAbs, [](Evaluator& evaluator) {  // 0x64F3E0: MTH_FloatAbs
        evaluator.pushFloat(std::fabs(evaluator.popFloat()));

        return NativeResult{};
    });

    registry.add(kScrFloatSign, [](Evaluator& evaluator) {  // 0x650B30: MTH_FloatSign
        evaluator.pushFloat(evaluator.popFloat() < 0.0f ? -1.0f : 1.0f);

        return NativeResult{};
    });

    registry.add(kScrFloatNullEpsilon, [](Evaluator& evaluator) {  // 0x6503D0 -> 0xC94B14: |float| <= 0.0001
        evaluator.pushWord(u32(MTH_FloatNullEpsilon(evaluator.popFloat())));

        return NativeResult{};
    });

    registry.add(kScrVecNullEpsilon, [](Evaluator& evaluator) {  // 0x653870 -> 0x498CB0: every component within epsilon
        const Vector value = evaluator.popVector();
        evaluator.pushWord(std::fabs(value[0]) <= kNullVectorEpsilon && std::fabs(value[1]) <= kNullVectorEpsilon &&
                           std::fabs(value[2]) <= kNullVectorEpsilon);

        return NativeResult{};
    });

    registry.add(kScrVecBlend, [](Evaluator& evaluator) {  // 0x652E10 -> 0x4A0830: clamped linear vector blend
        const f32 ratio = evaluator.popFloat();
        const Vector to = evaluator.popVector();
        const Vector from = evaluator.popVector();

        // The nested ternary stays: the same chain as `if` / `else if` compiles to other instructions
        const f32 t = ratio < 0.0f ? 0.0f : 1.0f - ratio < 0.0f ? 1.0f : ratio;

        Vector result{};

        for (size_t i = 0; i < 3; ++i) result[i] = (to[i] - from[i]) * t + from[i];
        evaluator.pushVector(result);

        return NativeResult{};
    });

    registry.add(kScrVecBlendRotate, [](Evaluator& evaluator) {  // 0x652DE0 -> 0xB6C220: clamped angular vector blend
        const f32 ratio = evaluator.popFloat();
        const Vector to = evaluator.popVector();
        const Vector from = evaluator.popVector();
        const Gear::Vec3 result = vecBlendRotate({from[0], from[1], from[2]}, {to[0], to[1], to[2]}, ratio, true);

        evaluator.pushVector({result.x, result.y, result.z});

        return NativeResult{};
    });

    registry.add(kScrVecAngle, [](Evaluator& evaluator) {  // 0x652C00 -> 0xB6BCD0: signed angle about an axis
        const Vector axis = evaluator.popVector();
        const Vector to = evaluator.popVector();
        const Vector from = evaluator.popVector();

        evaluator.pushFloat(
            vecSignedAngle({from[0], from[1], from[2]}, {to[0], to[1], to[2]}, {axis[0], axis[1], axis[2]}));

        return NativeResult{};
    });

    registry.add(kScrVecProjSegmentOnPlan, [](Evaluator& evaluator) {  // 0x653A80 -> 0xB6C7B0: MTH_VecProjSegmentOnPlan
        const Vector axis = evaluator.popVector();
        const Vector source = evaluator.popVector();
        evaluator.pushVector(projectOnAxis(source, axis, true));

        return NativeResult{};
    });

    // 0x653B40 -> 0xB6C8D0: MTH_VecProjSegmentOnSegment
    registry.add(kScrVecProjSegmentOnSegment, [](Evaluator& evaluator) {
        const Vector axis = evaluator.popVector();
        const Vector source = evaluator.popVector();
        evaluator.pushVector(projectOnAxis(source, axis, false));

        return NativeResult{};
    });

    registry.add(kScrVecRotate, [](Evaluator& evaluator) {  // 0x653CA0 -> 0xB6C9A0: rotate a vector about an axis
        const Vector axis = evaluator.popVector();
        const f32 angle = evaluator.popFloat();
        const Vector source = evaluator.popVector();
        Vector result{};

        if (std::fabs(source[0]) > kRotateNullTolerance || std::fabs(source[1]) > kRotateNullTolerance ||
            std::fabs(source[2]) > kRotateNullTolerance) {
            const f32 length = std::sqrt((axis[0] * axis[0] + axis[1] * axis[1]) + axis[2] * axis[2]);
            Vector unit{};
            if (length != 0.0f) {
                const f32 inverse = 1.0f / length;
                for (size_t i = 0; i < 3; ++i) unit[i] = axis[i] * inverse;
            }

            const f32 dot = (source[0] * unit[0] + source[1] * unit[1]) + source[2] * unit[2];
            const Vector cross = {source[1] * unit[2] - source[2] * unit[1], source[2] * unit[0] - source[0] * unit[2],
                                  source[0] * unit[1] - source[1] * unit[0]};
            const f32 cosine = std::cos(angle);
            const f32 sine = std::sin(angle);

            for (size_t i = 0; i < 3; ++i)
                result[i] = unit[i] * dot + (source[i] - unit[i] * dot) * cosine + cross[i] * sine;
        }

        evaluator.pushVector(result);

        return NativeResult{};
    });

    registry.add(kScrFloatRand, [](Evaluator& evaluator) {  // 0x650800: MTH_FloatRand, the 2048-entry engine table
        const f32 max = evaluator.popFloat();
        const f32 min = evaluator.popFloat();
        evaluator.pushFloat(MTH_FloatRand(min, max));

        return NativeResult{};
    });

    registry.add(kScrFloatBlend, [](Evaluator& evaluator) {  // 0x64F540: MTH_FloatBlend(a, b, t)
        const f32 t = evaluator.popFloat();
        const f32 b = evaluator.popFloat();
        const f32 a = evaluator.popFloat();

        evaluator.pushFloat(MTH_FloatBlend(a, b, t));

        return NativeResult{};
    });

    registry.add(kScrFloatLimit, [](Evaluator& evaluator) {  // 0x64FDE0: MTH_FloatLimit(value, min, max)
        const f32 last = evaluator.popFloat();
        const f32 middle = evaluator.popFloat();
        const f32 first = evaluator.popFloat();

        // The exe's comparison order, including min > max and NaNs
        const f32 lower = first < middle ? middle : first;
        evaluator.pushFloat(last < first ? last : lower);

        return NativeResult{};
    });

    registry.add(kScrVecNorm, [](Evaluator& evaluator) {  // 0x653680 -> 0x478EA0: MTH_VecNorm
        const Vector values = evaluator.popVector();
        Gear::Vec3 vector{values[0], values[1], values[2]};
        evaluator.pushFloat(MTH_VecNorm(&vector));

        return NativeResult{};
    });

    registry.add(kScrVecNormalize, [](Evaluator& evaluator) {  // 0x653710 -> 0x498B70: MTH_VecNormalize
        const Vector values = evaluator.popVector();
        Gear::Vec3 vector{values[0], values[1], values[2]};
        const f32 length = MTH_VecNorm(&vector);

        if (length != 0.0f) {
            const f32 scale = 1.0f / length;
            evaluator.pushVector({vector.x * scale, scale * vector.y, vector.z * scale});
        } else {
            evaluator.pushVector({0.0f, 0.0f, 0.0f});
        }

        return NativeResult{};
    });

    registry.add(kScrVecDotProduct, [](Evaluator& evaluator) {  // 0x6530C0: MTH_VecDotProduct
        const Vector b = evaluator.popVector();
        const Vector a = evaluator.popVector();
        evaluator.pushFloat((a[0] * b[0] + a[1] * b[1]) + a[2] * b[2]);

        return NativeResult{};
    });

    registry.add(kScrFloatCurve, [](Evaluator& evaluator) {  // 0x64FB60: MTH_FloatCurve(curve, x) -> 0xB61450
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return NativeResult::stop("SCR curve has no world host");

        const f32 x = evaluator.popFloat();

        // 0 for a null curve; the world resolved a non-null .crv reference to its pointer
        const auto loaded = resolveCurve(*environment, evaluator.popWord());
        if (!loaded) return NativeResult::stop("SCR curve reference is unresolved");

        evaluator.pushFloat(*loaded ? (*loaded)->evaluate(x) : 0.0f);

        return NativeResult{};
    });

    registry.add(kScrColorCurve, [](Evaluator& evaluator) {  // 0x64F030 -> 0x64F080 -> 0xB61C40: MTH_ColorCurve
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return NativeResult::stop("SCR curve has no world host");

        const f32 x = evaluator.popFloat();
        const auto loaded = resolveCurve(*environment, evaluator.popWord());  // 0x64F080: 0 for null
        if (!loaded) return NativeResult::stop("SCR color curve is unresolved");

        evaluator.pushWord(*loaded ? (*loaded)->evaluateColor(x) : 0);

        return NativeResult{};
    });

    registry.add(kScrFloatCurveMarkerSet, [](Evaluator& evaluator) {  // 0x64F710 -> 0x64F790: MTH_FloatCurveMarkerSet
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return NativeResult::stop("SCR curve has no world host");

        const f32 marker = evaluator.popFloat();
        const auto loaded = resolveCurve(*environment, evaluator.popWord());
        if (!loaded) return NativeResult::stop("SCR marker curve is unresolved");

        if (*loaded) {
            // the marker at +0x1C and flag 4 in the shared curve
            (*loaded)->marker = marker;
            (*loaded)->flags |= kCurveMarkerFlag;
        }

        return NativeResult{};
    });

    // 0x64F920 / 0x64F9A0 / 0x64F820 / 0x64F8A0: the curve's +0 / +8 / +4 / +0xC, 0 for null
    for (const u32 word : {kScrFloatCurveMinX, kScrFloatCurveMinY, kScrFloatCurveMaxX, kScrFloatCurveMaxY}) {
        registry.add(word, [word](Evaluator& evaluator) {
            LyN::Script::Environment* environment = evaluator.environment();
            if (!environment) return NativeResult::stop("SCR curve has no world host");

            const auto loaded = resolveCurve(*environment, evaluator.popWord());
            if (!loaded) return NativeResult::stop("SCR curve reference is unresolved");

            const LyN::K3D::Curve* curveData = *loaded;
            f32 value = 0.0f;
            if (!curveData) {
                value = 0.0f;
            } else if (word == kScrFloatCurveMinX) {
                value = curveData->minX;
            } else if (word == kScrFloatCurveMinY) {
                value = curveData->minY;
            } else if (word == kScrFloatCurveMaxX) {
                value = curveData->maxX;
            } else {
                value = curveData->maxY;
            }

            evaluator.pushFloat(value);

            return NativeResult{};
        });
    }

    // COLOR_GetRed / Green / Blue (0x64B110 / 0x64B050 / 0x64AF90): a packed colour's byte
    for (const auto [word, shift] :
         {std::pair{kScrColorGetRed, kColorRedShift}, std::pair{kScrColorGetGreen, kColorGreenShift},
          std::pair{kScrColorGetBlue, kColorBlueShift}}) {
        registry.add(word, [shift](Evaluator& evaluator) {
            evaluator.pushWord((evaluator.popWord() >> shift) & kColorChannelMask);

            return NativeResult{};
        });
    }
}

}  // namespace LyN::Math
