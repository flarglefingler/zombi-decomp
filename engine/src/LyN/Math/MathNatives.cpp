#include "Math/MathNatives.h"

#include <cmath>

#include "AiNative/curves.h"
#include "Math/float.h"
#include "Math/float_math.h"
#include "Math/RandomSeed.h"
#include "Math/vec_angle.h"
#include "Math/vec_math.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "Script/Registry.h"
#include "World/Objects.h"

namespace LyN::Math {
namespace {

using LyN::Script::Evaluator;
using LyN::Script::NativeResult;
using Vector = std::array<f32, 3>;

// A .crv reference's curve: the world's cache (the engine's, which the gamecode's reflection
// curves share), null for 0; nullopt when the reference doesn't load
std::optional<LyN::K3D::Curve*> curve(LyN::Script::Environment& env, u32 key) {
    if (!key) return nullptr;
    LyN::K3D::Curve* loaded = env.world().curves().getMutable(key);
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

void scrRegister(LyN::Script::Registry& r) {
    r.add(0x20420000, [](Evaluator& e) {  // 0x651750 -> seeded generator vt+0x2C (0xB92B70)
        const i32 max = i32(e.popWord());
        const i32 min = i32(e.popWord());
        e.pushWord(u32(randomSeed().range(min, max)));
        return NativeResult{};
    });

    r.add(0x20320000, [](Evaluator& e) {  // 0x6507C0 -> seeded generator vt+0x30 (0xB92B30)
        const f32 max = e.popFloat();
        const f32 min = e.popFloat();
        e.pushFloat(randomSeed().floatRange(min, max));
        return NativeResult{};
    });

    r.add(0x20080000, [](Evaluator& e) {  // 0x650BD0: MTH_FloatSin
        e.pushFloat(std::sin(e.popFloat()));
        return NativeResult{};
    });

    r.add(0x200A0000, [](Evaluator& e) {  // 0x64F3E0: MTH_FloatAbs
        e.pushFloat(std::fabs(e.popFloat()));
        return NativeResult{};
    });

    r.add(0x200B0000, [](Evaluator& e) {  // 0x650B30: MTH_FloatSign
        e.pushFloat(e.popFloat() < 0.0f ? -1.0f : 1.0f);
        return NativeResult{};
    });

    r.add(0x202B0000, [](Evaluator& e) {  // 0x6503D0 -> 0xC94B14: |float| <= 0.0001
        e.pushWord(u32(MTH_FloatNullEpsilon(e.popFloat())));
        return NativeResult{};
    });

    r.add(0x1FEC0000, [](Evaluator& e) {  // 0x653870 -> 0x498CB0: every component within epsilon
        const Vector value = e.popVector();
        e.pushWord(std::fabs(value[0]) <= 0.0001f && std::fabs(value[1]) <= 0.0001f && std::fabs(value[2]) <= 0.0001f);
        return NativeResult{};
    });

    r.add(0x1FDF0000, [](Evaluator& e) {  // 0x652E10 -> 0x4A0830: clamped linear vector blend
        const f32 ratio = e.popFloat();
        const Vector to = e.popVector(), from = e.popVector();
        const f32 t = ratio < 0.0f ? 0.0f : 1.0f - ratio < 0.0f ? 1.0f : ratio;
        Vector result{};

        for (size_t i = 0; i < 3; ++i) result[i] = (to[i] - from[i]) * t + from[i];
        e.pushVector(result);
        return NativeResult{};
    });

    r.add(0x1FE00000, [](Evaluator& e) {  // 0x652DE0 -> 0xB6C220: clamped angular vector blend
        const f32 ratio = e.popFloat();
        const Vector to = e.popVector(), from = e.popVector();
        const Gear::Vec3 result = vecBlendRotate({from[0], from[1], from[2]}, {to[0], to[1], to[2]}, ratio, true);

        e.pushVector({result.x, result.y, result.z});
        return NativeResult{};
    });

    r.add(0x1FE40000, [](Evaluator& e) {  // 0x652C00 -> 0xB6BCD0: signed angle about an axis
        const Vector axis = e.popVector(), to = e.popVector(), from = e.popVector();
        e.pushFloat(vecSignedAngle({from[0], from[1], from[2]}, {to[0], to[1], to[2]}, {axis[0], axis[1], axis[2]}));
        return NativeResult{};
    });

    r.add(0x1FEA0000, [](Evaluator& e) {  // 0x653A80 -> 0xB6C7B0: MTH_VecProjSegmentOnPlan
        const Vector axis = e.popVector(), source = e.popVector();
        e.pushVector(projectOnAxis(source, axis, true));
        return NativeResult{};
    });

    r.add(0x1FEB0000, [](Evaluator& e) {  // 0x653B40 -> 0xB6C8D0: MTH_VecProjSegmentOnSegment
        const Vector axis = e.popVector(), source = e.popVector();
        e.pushVector(projectOnAxis(source, axis, false));
        return NativeResult{};
    });

    r.add(0x1FE60000, [](Evaluator& e) {  // 0x653CA0 -> 0xB6C9A0: rotate a vector about an axis
        const Vector axis = e.popVector();
        const f32 angle = e.popFloat();
        const Vector source = e.popVector();
        Vector result{};

        if (std::fabs(source[0]) > 1.0e-7f || std::fabs(source[1]) > 1.0e-7f || std::fabs(source[2]) > 1.0e-7f) {
            const f32 length = std::sqrt((axis[0] * axis[0] + axis[1] * axis[1]) + axis[2] * axis[2]);
            Vector unit{};
            if (length != 0.0f) {
                const f32 inverse = 1.0f / length;
                for (size_t i = 0; i < 3; ++i) unit[i] = axis[i] * inverse;
            }

            const f32 dot = (source[0] * unit[0] + source[1] * unit[1]) + source[2] * unit[2];
            const Vector cross = {source[1] * unit[2] - source[2] * unit[1], source[2] * unit[0] - source[0] * unit[2],
                                  source[0] * unit[1] - source[1] * unit[0]};
            const f32 cosine = std::cos(angle), sine = std::sin(angle);

            for (size_t i = 0; i < 3; ++i)
                result[i] = unit[i] * dot + (source[i] - unit[i] * dot) * cosine + cross[i] * sine;
        }

        e.pushVector(result);
        return NativeResult{};
    });

    r.add(0x200E0000, [](Evaluator& e) {  // 0x650800: MTH_FloatRand, the 2048-entry engine table
        const f32 max = e.popFloat();
        const f32 min = e.popFloat();
        e.pushFloat(MTH_FloatRand(min, max));
        return NativeResult{};
    });

    r.add(0x200D0000, [](Evaluator& e) {  // 0x64F540: MTH_FloatBlend(a, b, t)
        const f32 t = e.popFloat();
        const f32 b = e.popFloat();
        const f32 a = e.popFloat();

        e.pushFloat(MTH_FloatBlend(a, b, t));
        return NativeResult{};
    });

    r.add(0x201B0000, [](Evaluator& e) {  // 0x64FDE0: MTH_FloatLimit(value, min, max)
        const f32 last = e.popFloat();
        const f32 middle = e.popFloat();
        const f32 first = e.popFloat();

        // The exe's comparison order, including min > max and NaNs
        const f32 lower = first < middle ? middle : first;
        e.pushFloat(last < first ? last : lower);
        return NativeResult{};
    });

    r.add(0x1FD80000, [](Evaluator& e) {  // 0x653680 -> 0x478EA0: MTH_VecNorm
        const Vector values = e.popVector();
        Gear::Vec3 v{values[0], values[1], values[2]};
        e.pushFloat(MTH_VecNorm(&v));
        return NativeResult{};
    });

    r.add(0x1FD90000, [](Evaluator& e) {  // 0x653710 -> 0x498B70: MTH_VecNormalize
        const Vector values = e.popVector();
        Gear::Vec3 v{values[0], values[1], values[2]};
        const f32 length = MTH_VecNorm(&v);

        if (length != 0.0f) {
            const f32 scale = 1.0f / length;
            e.pushVector({v.x * scale, scale * v.y, v.z * scale});
        } else {
            e.pushVector({0.0f, 0.0f, 0.0f});
        }

        return NativeResult{};
    });

    r.add(0x1FD60000, [](Evaluator& e) {  // 0x6530C0: MTH_VecDotProduct
        const Vector b = e.popVector(), a = e.popVector();
        e.pushFloat((a[0] * b[0] + a[1] * b[1]) + a[2] * b[2]);
        return NativeResult{};
    });

    r.add(0x20240000, [](Evaluator& e) {  // 0x64FB60: MTH_FloatCurve(curve, x) -> 0xB61450
        LyN::Script::Environment* env = e.environment();
        if (!env) return NativeResult::stop("SCR curve has no world host");
        const f32 x = e.popFloat();

        // 0 for a null curve; the world resolved a non-null .crv reference to its pointer
        const auto loaded = curve(*env, e.popWord());
        if (!loaded) return NativeResult::stop("SCR curve reference is unresolved");
        e.pushFloat(*loaded ? (*loaded)->evaluate(x) : 0.0f);

        return NativeResult{};
    });

    r.add(0x202F0000, [](Evaluator& e) {  // 0x64F030 -> 0x64F080 -> 0xB61C40: MTH_ColorCurve
        LyN::Script::Environment* env = e.environment();
        if (!env) return NativeResult::stop("SCR curve has no world host");
        const f32 x = e.popFloat();
        const auto loaded = curve(*env, e.popWord());  // 0x64F080: 0 for null
        if (!loaded) return NativeResult::stop("SCR color curve is unresolved");
        e.pushWord(*loaded ? (*loaded)->evaluateColor(x) : 0);

        return NativeResult{};
    });

    r.add(0x202E0000, [](Evaluator& e) {  // 0x64F710 -> 0x64F790: MTH_FloatCurveMarkerSet
        LyN::Script::Environment* env = e.environment();
        if (!env) return NativeResult::stop("SCR curve has no world host");
        const f32 marker = e.popFloat();
        const auto loaded = curve(*env, e.popWord());
        if (!loaded) return NativeResult::stop("SCR marker curve is unresolved");
        if (*loaded) {
            // the marker at +0x1C and flag 4 in the shared curve
            (*loaded)->marker = marker;
            (*loaded)->flags |= 4;
        }

        return NativeResult{};
    });

    // 0x64F920 / 0x64F9A0 / 0x64F820 / 0x64F8A0: the curve's +0 / +8 / +4 / +0xC, 0 for null
    for (const u32 word : {0x20270000u, 0x20280000u, 0x20290000u, 0x202A0000u}) {
        r.add(word, [word](Evaluator& e) {
            LyN::Script::Environment* env = e.environment();
            if (!env) return NativeResult::stop("SCR curve has no world host");
            const auto loaded = curve(*env, e.popWord());
            if (!loaded) return NativeResult::stop("SCR curve reference is unresolved");
            const LyN::K3D::Curve* c = *loaded;
            e.pushFloat(!c                    ? 0.0f
                        : word == 0x20270000u ? c->minX
                        : word == 0x20280000u ? c->minY
                        : word == 0x20290000u ? c->maxX
                                              : c->maxY);

            return NativeResult{};
        });
    }

    // COLOR_GetRed / Green / Blue (0x64B110 / 0x64B050 / 0x64AF90): a packed colour's byte
    for (const auto [word, shift] :
         {std::pair{0x1C210000u, 0u}, std::pair{0x1C220000u, 8u}, std::pair{0x1C230000u, 16u}}) {
        r.add(word, [shift](Evaluator& e) {
            e.pushWord((e.popWord() >> shift) & 0xFFu);
            return NativeResult{};
        });
    }
}

}  // namespace LyN::Math
