#include "K3D/MaterialAnimation/MaterialAnimationProjector.h"

#include <string_view>
#include <array>

#include "Abi/TextureProjector.h"
#include "K3D/MaterialAnimation/MaterialAnimation.h"
#include "K3D/Visual/visual_modifier.h"
#include "Objects/GameObject.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "Script/Registry.h"
#include "K3D/Textures.h"

// MaterialAnimationProjector (source): the MATANIM_* natives, and the run-time part of a Projector layer.
//   The MATANIM_* natives    find the instance the gamecode holds by its handle and read it at once (the gets) or
//                            post the change to the render list (the sets); matAnimScrRegister gives the scripts
//                            the stack wrappers of three of them.
//   MatAnimProjector         the projections of a Projector layer: addProjDesc puts one into a slot (the box, the
//                            bias and the matrix it follows), update turns the slots into the draw's constants.
//   The matrix helpers       (the affine product and inverse, the product, the orthographic box) are the exe's
//                            own routines, in single precision with its order of sums.
// Was: material_anim_natives.h / material_anim_natives.cpp (the MATANIM_* natives) +
// material_anim_projector.h / material_anim_projector.cpp (MatAnimProjectorDraw, MatAnimProjector).
// Specified in docs/formats/material.md (Material animation instances, Projector) and docs/gameplay/gore.md 7.

namespace LyN::K3D {

namespace {

// The stack wrappers the visual component's interface 3 registers (0x7D7630)
constexpr u32 kScrCreateInstanceAnim = 0x00AB0003;  // 0x7D50C0 -> 0x7D5460: MATANIM_CreateInstanceAnim(sub)
constexpr u32 kScrSetFloat = 0x00AE0003;            // 0x7D6D00 -> 0x7D6E30: MATANIM_SetFloat
constexpr u32 kScrSetFloat4 = 0x00B00003;           // 0x7D6A10 -> 0x7D6C20: MATANIM_SetFloat4

constexpr int kMatrixFloats = MatAnimProjector::kMatrixFloats;  // the floats of a 4 x 4 matrix
constexpr int kDimension = 4;                                   // the rows and columns of a matrix (a row's floats)
constexpr int kAffineColumns = 3;                               // an affine matrix's columns that are computed
constexpr int kTranslationRow = 3;                              // the matrix row that holds the translation
constexpr int kDiagonalStride = 5;                              // from one diagonal element to the next
constexpr int kFloat4Size = 4;                                  // the components of a four-float parameter
constexpr u32 kSlotCount = MatAnimProjectorDraw::kSlotCount;    // the projections a layer keeps
constexpr u32 kSlotMask = kSlotCount - 1;                       // the oldest slot moves on modulo 4 (0x4FD980)

MatAnimInstance* instanceOf(i64 inst) { return reinterpret_cast<MatAnimInstance*>(inst); }

// A set's message (0x477AF0): run at the next render's start, or at once without a render list
template <typename F>
void post(MatAnimInstance* instance, F&& command) {
    if (MatAnimCommands* commands = instance->commands()) {
        commands->post(instance,
                       [keep = instance->shared_from_this(), command = std::forward<F>(command)] { command(*keep); });
    } else {
        command(*instance);
    }
}

}  // namespace

i64 MATANIM_CreateInstanceAnim(MDF* visual, i64 sub) {
    VisualModifier* modifier = LyN::Objects::modifierOf<VisualModifier>(visual, kComponentVisual);
    if (!modifier) return 0;

    return reinterpret_cast<i64>(modifier->matAnimCreate(u32(sub)));
}

i64 MATANIM_CreateInstanceAnimSpec(MDF* visual, i64 sub, const MaterialRef* material) {
    VisualModifier* modifier = LyN::Objects::modifierOf<VisualModifier>(visual, kComponentVisual);
    if (!modifier || !material || !material->key) return 0;

    return reinterpret_cast<i64>(modifier->matAnimCreateSpec(u32(sub), material->key));
}

f32 MATANIM_GetFloat(i64 inst, i64 level, i64 param) {
    if (!inst) return -1.0f;

    return instanceOf(inst)->getFloat(u32(level), u32(param));
}

i64 MATANIM_GetInt(i64 inst, i64 level, i64 param) {
    if (!inst) return -1;

    return instanceOf(inst)->getInt(u32(level), u32(param));  // (CDQ: the 32-bit answer, sign-extended)
}

void MATANIM_SetFloat(i64 inst, i64 level, i64 param, f32 value) {
    if (!inst) return;

    // command 4: {instance, level, parameter, value} (0x4EAF10)
    MatAnimInstance* instance = instanceOf(inst);
    if (MatAnimCommands* commands = instance->commands()) {
        commands->postSetFloat(instance->shared_from_this(), u32(level), u32(param), value);
    } else {
        instance->setFloat(u32(level), u32(param), value);
    }
}

void MATANIM_SetFloat4(i64 inst, i64 level, i64 param, f32 x, f32 y, f32 z, f32 w) {
    if (!inst) return;

    const std::array<f32, kFloat4Size> value{x, y, z, w};
    MatAnimInstance* instance = instanceOf(inst);
    if (MatAnimCommands* commands = instance->commands()) {
        commands->postSetFloat4(instance->shared_from_this(), u32(level), u32(param), value.data());
    } else {
        instance->setFloat4(u32(level), u32(param), value.data());
    }
}

void MATANIM_SetInt(i64 inst, i32 level, i64 param, i32 value) {
    if (!inst) return;

    // command 7: {instance, level, parameter, value} (0x4EAF40)
    MatAnimInstance* instance = instanceOf(inst);
    if (MatAnimCommands* commands = instance->commands()) {
        commands->postSetInt(instance->shared_from_this(), u32(level), u32(param), value);
    } else {
        instance->setInt(u32(level), u32(param), value);
    }
}

i64 MATANIM_CustomBitsGet(MDF* visual, i64 sub, i64 level) {
    const VisualModifier* modifier = LyN::Objects::modifierOf<VisualModifier>(visual, kComponentVisual);
    if (!modifier) return 0;

    return modifier->matAnimCustomBits(u32(sub), level);
}

i64 MATANIM_CustomBitsGetInst(MDF* visual, i64 inst, i64 level) {
    // (the native asks the modifier for its render instance, vt+0x58, and doesn't use it)
    if (!visual || !inst) return 0;

    return instanceOf(inst)->customBitsGet(level);
}

i64 MATANIM_TestType(i64 inst, i64 level, const char* typeName) {
    if (!inst || !typeName || level < 0 || level >= instanceOf(inst)->count()) return 0;

    // 0x7D70B0 -> 0x7D71D0: the level's material (vt+0x5C), its class's full name (vt+0x10:
    // "K3D_material_" and the class, 0x4F4BA0's for Refraction) compared exactly (strcmp). The
    // shipped .mta stores the short class name, so the prefix is matched here and the rest compared.
    const std::string_view name(typeName);
    const std::string_view prefix("K3D_material_");
    if (!name.starts_with(prefix)) return 0;

    return instanceOf(inst)->layer(u16(level)).source().isClass(name.substr(prefix.size()).data()) ? 1 : 0;
}

void MATANIM_AddProjDesc(i64 inst, i64 level, const TextureProjectorDesc* desc, i64 rank, u64 attach) {
    // 0x7D4910: nothing without an instance; command 12 {instance, level, the description's copy, rank,
    // attach} (0x4EAF80)
    if (!inst || !desc) return;

    post(instanceOf(inst),
         [layerLevel = i32(level), descCopy = *desc, projectionRank = i32(rank), attachToBone = u32(attach) != 0](
             MatAnimInstance& instance) { instance.addProjDesc(layerLevel, descCopy, projectionRank, attachToBone); });
}

void MATANIM_AddHole(i64, i64, i32, const Gear::Vec3*, const Gear::Vec3*, f32, i64, i64, i32) {
    // 0x829D80: an empty function
}

void matAnimScrRegister(LyN::Script::Registry& registry) {
    // 0x7D50C0 -> 0x7D5460: MATANIM_CreateInstanceAnim(sub)
    registry.add(kScrCreateInstanceAnim, [](LyN::Script::Evaluator& evaluator) {
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return LyN::Script::NativeResult::stop("SCR material animation has no world host");

        const i32 sub = i32(evaluator.popWord());
        const u32 handle = evaluator.takeModifier();
        LyN::Objects::Modifier* selected = environment->modifier(handle);

        if (handle && !selected)
            return LyN::Script::NativeResult::stop("SCR material animation modifier is unresolved");

        const i64 value = MATANIM_CreateInstanceAnim(selected ? selected->handle() : nullptr, sub);

        // the instance's pointer: a handle here, checked through a weak reference (T108)
        evaluator.pushWord(value ? environment->animHandle(reinterpret_cast<MatAnimInstance*>(value)) : 0);
        return LyN::Script::NativeResult{};
    });

    // 0x7D6D00 -> 0x7D6E30: MATANIM_SetFloat(inst, level, param, value)
    registry.add(kScrSetFloat, [](LyN::Script::Evaluator& evaluator) {
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return LyN::Script::NativeResult::stop("SCR material animation has no world host");

        const f32 value = evaluator.popFloat();
        const i32 param = i32(evaluator.popWord());
        const i32 level = i32(evaluator.popWord());
        const u32 handle = evaluator.popWord();

        if (!handle) return LyN::Script::NativeResult{};  // 0x7D6E30 returns without an instance

        const auto instance = environment->anim(handle);
        if (!instance) return LyN::Script::NativeResult::stop("SCR material animation handle is unresolved");

        MATANIM_SetFloat(reinterpret_cast<i64>(instance.get()), level, param, value);

        return LyN::Script::NativeResult{};
    });

    // 0x7D6A10 -> 0x7D6C20: MATANIM_SetFloat4, seven arguments
    registry.add(kScrSetFloat4, [](LyN::Script::Evaluator& evaluator) {
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return LyN::Script::NativeResult::stop("SCR material animation has no world host");

        std::array<f32, kFloat4Size> value{};
        for (int i = kFloat4Size - 1; i >= 0; --i) value[size_t(i)] = evaluator.popFloat();

        const i32 param = i32(evaluator.popWord());
        const i32 level = i32(evaluator.popWord());
        const u32 handle = evaluator.popWord();

        if (!handle) return LyN::Script::NativeResult{};  // 0x7D6C20 returns without an instance

        const auto instance = environment->anim(handle);
        if (!instance) return LyN::Script::NativeResult::stop("SCR material animation handle is unresolved");

        MATANIM_SetFloat4(reinterpret_cast<i64>(instance.get()), level, param, value[0], value[1], value[2], value[3]);

        return LyN::Script::NativeResult{};
    });
}

// The matrices are the game's rows (m[4 r + c]: row r, column c; a row vector times them), in
// single precision with the exe's sums' order.
#pragma clang fp contract(off)
namespace {

using Matrix16 = f32[kMatrixFloats];

void copyMatrix(const f32* source, f32* destination) {
    for (int i = 0; i < kMatrixFloats; i++) destination[i] = source[i];
}

// 0x4B0EE0: a × b for two affine matrices (their fourth columns taken as 0, 0, 0, 1), which it is too
void affineMul(const f32* left, const f32* right, f32* out) {
    f32 result[kMatrixFloats];

    for (int row = 0; row < kDimension; row++)
        for (int column = 0; column < kAffineColumns; column++) {
            f32 sum = left[kDimension * row] * right[column] + left[kDimension * row + 1] * right[4 + column] +
                      left[kDimension * row + 2] * right[8 + column];
            if (row == kTranslationRow) sum = sum + right[12 + column];
            result[kDimension * row + column] = sum;
        }

    // the fourth column: 0, 0, 0, 1
    result[11] = 0.0f;
    result[7] = 0.0f;
    result[3] = 0.0f;
    result[15] = 1.0f;
    copyMatrix(result, out);
}

// 0x4B0A90: the inverse of an affine matrix: its 3×3's by cofactors (the identity when the
// determinant is 0), the translation −t times it
void affineInverse(const f32* matrix, f32* out) {
    f32 inv00 = matrix[5] * matrix[10] - matrix[9] * matrix[6];
    f32 inv10 = matrix[6] * matrix[8] - matrix[4] * matrix[10];
    f32 inv20 = matrix[9] * matrix[4] - matrix[5] * matrix[8];
    const f32 determinant = matrix[0] * inv00 + matrix[1] * inv10 + matrix[2] * inv20;

    f32 inv01 = 0;
    f32 inv02 = 0;
    f32 inv11 = 1;
    f32 inv12 = 0;
    f32 inv21 = 0;
    f32 inv22 = 1;

    if (determinant == 0.0f) {
        inv00 = 1;
        inv10 = 0;
        inv20 = 0;
    } else {
        const f32 invDeterminant = 1.0f / determinant;
        inv00 = inv00 * invDeterminant;
        inv20 = inv20 * invDeterminant;
        inv01 = (matrix[2] * matrix[9] - matrix[1] * matrix[10]) * invDeterminant;
        inv10 = inv10 * invDeterminant;
        inv02 = (matrix[1] * matrix[6] - matrix[2] * matrix[5]) * invDeterminant;
        inv12 = (matrix[2] * matrix[4] - matrix[0] * matrix[6]) * invDeterminant;
        inv21 = (matrix[1] * matrix[8] - matrix[0] * matrix[9]) * invDeterminant;
        inv22 = (matrix[0] * matrix[5] - matrix[1] * matrix[4]) * invDeterminant;
        inv11 = (matrix[0] * matrix[10] - matrix[2] * matrix[8]) * invDeterminant;
    }

    const f32 tx = -matrix[12];
    const f32 ty = -matrix[13];
    const f32 tz = -matrix[14];

    out[0] = inv00;
    out[1] = inv01;
    out[2] = inv02;
    out[3] = 0;

    out[4] = inv10;
    out[5] = inv11;
    out[6] = inv12;
    out[7] = 0;

    out[8] = inv20;
    out[9] = inv21;
    out[10] = inv22;
    out[11] = 0;

    out[12] = ty * inv10 + tx * inv00 + inv20 * tz;
    out[13] = ty * inv11 + tx * inv01 + inv21 * tz;
    out[14] = ty * inv12 + tx * inv02 + inv22 * tz;
    out[15] = 1;
}

// 0x478AA0: a × b, every element of both
void mul(const f32* left, const f32* right, f32* out) {
    f32 result[kMatrixFloats];

    for (int row = 0; row < kDimension; row++)
        for (int column = 0; column < kDimension; column++)
            result[kDimension * row + column] =
                left[kDimension * row] * right[column] + left[kDimension * row + 1] * right[4 + column] +
                left[kDimension * row + 2] * right[8 + column] + left[kDimension * row + 3] * right[12 + column];

    copyMatrix(result, out);
}

// 0xB63A40: the off-centre orthographic projection of the box (l, b, n)..(r, t, f): x and y to
// −1..1, z to 0..1
void ortho(f32 left, f32 right, f32 bottom, f32 top, f32 nearPlane, f32 farPlane, f32* out) {
    for (int i = 0; i < kMatrixFloats; i++) out[i] = 0;

    out[0] = 2.0f / (right - left);
    out[5] = 2.0f / (top - bottom);
    out[10] = 1.0f / (farPlane - nearPlane);
    out[12] = (left + right) / (left - right);
    out[13] = (top + bottom) / (bottom - top);
    out[14] = nearPlane / (nearPlane - farPlane);
    out[15] = 1.0f;
}

// What a slot's matrix follows: for a rank, the binding's bone (+0x58 [rank]) and matrix (+0x00),
// answering true; for a negative rank the render instance's matrix (+0x20) in `matrix`, false
bool followed(const VisualModifier& renderInstance, i32 rank, Matrix16 bone, Matrix16 matrix) {
    if (rank < 0) {
        copyMatrix(renderInstance.matrix().m, matrix);
        return false;
    }

    Gear::Mat4 boneMatrix;
    Gear::Mat4 bindingMatrix;
    if (!renderInstance.bindingBone(rank, boneMatrix, bindingMatrix)) {
        // [I] A render instance without a skin binding: the exe reads through its null +0xB0; here the
        // render instance's matrix stands in (docs/deviations.md T58 (1))
        copyMatrix(renderInstance.matrix().m, matrix);
        return false;
    }

    copyMatrix(boneMatrix.m, bone);
    copyMatrix(bindingMatrix.m, matrix);
    return true;
}

}  // namespace

i32 MatAnimProjector::addProjDesc(const TextureProjectorDesc& desc, i32 rank, bool attach,
                                  const VisualModifier* renderInstance) {
    // 0x4FD980
    u32 slotIndex = count_;
    if (slotIndex < kSlotCount) {
        count_ = slotIndex + 1;
    } else {
        slotIndex = oldest_;
        oldest_ = (oldest_ + 1) & kSlotMask;
    }

    Slot& slot = slots_[slotIndex];

    // The box: 0xB63A40(−w, w, −h, h, near, far) times the bias (0x4791A0's identity with
    // m00 0.5, m11 0.5, m22 2, m30 0.5, m31 0.5, m32 −1), 0x478AA0
    f32 box[kMatrixFloats];
    f32 bias[kMatrixFloats];
    ortho(-desc.width, desc.width, -desc.height, desc.height, desc.nearPlane, desc.farPlane, box);
    for (int i = 0; i < kMatrixFloats; i++) bias[i] = (i % kDiagonalStride == 0) ? 1.0f : 0.0f;

    bias[0] = 0.5f;    // m00
    bias[5] = 0.5f;    // m11
    bias[10] = 2.0f;   // m22
    bias[12] = 0.5f;   // m30
    bias[13] = 0.5f;   // m31
    bias[14] = -1.0f;  // m32
    mul(box, bias, slot.orthoBias);

    // The projector's matrix (0xB63390 and 0xB63EA0 at the origin, or the explicit one)
    copyMatrix(projectorMatrix(desc).m, slot.matrix);
    slot.distFadeFraction = desc.fadeFraction;  // +0x9C
    slot.rank = rank;                           // +0x120
    slot.fade = desc.alpha;                     // +0x124
    if (attach && renderInstance) {
        // Into the followed space: P × inverse(B), B the bone's matrix times the binding's (0x4B0EE0),
        // or the render instance's matrix for a negative rank
        f32 bone[kMatrixFloats];
        f32 matrix[kMatrixFloats];
        f32 followedSpace[kMatrixFloats];
        f32 inverse[kMatrixFloats];

        if (followed(*renderInstance, rank, bone, matrix))
            affineMul(bone, matrix, followedSpace);
        else
            copyMatrix(matrix, followedSpace);
        affineInverse(followedSpace, inverse);
        affineMul(slot.matrix, inverse, slot.matrix);
    }

    slot.texture = desc.texture;  // (the texture's handle by key, [0xDB9258] vt+0x28)
    draw_.lastSlot = i32(slotIndex);
    return i32(slotIndex);
}

void MatAnimProjector::update(bool force, const VisualModifier* renderInstance) {
    // 0x4FE8D0: nothing to draw without a projection (vt+0x24) unless FORCE_PROJECTION
    draw_.count = count_;
    if (count_ == 0 && !force) return;
    if (!renderInstance) return;  // (the instance's +0x10: its render instance)

    for (u32 slotIndex = 0; slotIndex < count_; slotIndex++) {
        const Slot& slot = slots_[slotIndex];
        f32 bone[kMatrixFloats];
        f32 matrix[kMatrixFloats];
        f32 world[kMatrixFloats];
        f32 boneWorld[kMatrixFloats] = {};
        const bool onBone = followed(*renderInstance, slot.rank, bone, matrix);

        if (onBone) {
            f32 slotOnBone[kMatrixFloats];
            affineMul(slot.matrix, bone, slotOnBone);  // the slot's matrix times the bone's (+0x58 [rank])
            affineMul(slotOnBone, matrix, world);      // then the binding's (+0x00)
            affineMul(bone, matrix, boneWorld);
        } else {
            affineMul(slot.matrix, matrix, world);  // the render instance's (+0x20)
        }

        MatAnimProjectorDraw::Slot& drawSlot = draw_.slots[slotIndex];

        // (tools) how far the projector's origin is from the bone's world position this frame: the
        // wound's offset from its bone, fixed by the pose its descriptor was read from
        drawSlot.boneOffset = onBone ? std::sqrt((world[12] - boneWorld[12]) * (world[12] - boneWorld[12]) +
                                                 (world[13] - boneWorld[13]) * (world[13] - boneWorld[13]) +
                                                 (world[14] - boneWorld[14]) * (world[14] - boneWorld[14]))
                                     : 0.0f;

        // +0x3A0 + 0x10 k: −W's Z axis (its w, the draw setup's 0, negated too)
        drawSlot.direction[0] = -world[8];
        drawSlot.direction[1] = -world[9];
        drawSlot.direction[2] = -world[10];
        drawSlot.direction[3] = -0.0f;

        // +0x2E0 + 0x30 k: the columns 0..2 of inverse(W) × the box and bias
        f32 inverse[kMatrixFloats];
        f32 textureMatrix[kMatrixFloats];
        affineInverse(world, inverse);
        mul(inverse, slot.orthoBias, textureMatrix);
        for (int column = 0; column < kAffineColumns; column++)
            for (int row = 0; row < kDimension; row++)
                drawSlot.worldToTexture[column][row] = textureMatrix[kDimension * row + column];

        drawSlot.texture = slot.texture;
        drawSlot.distFadeFraction = slot.distFadeFraction;
        drawSlot.fade = slot.fade;
        drawSlot.origin = {world[12], world[13], world[14]};
        drawSlot.rank = slot.rank;
    }
    // (then VS c17..c32, 0x5B0490(0, +0x2E0, 16))
}

}  // namespace LyN::K3D
