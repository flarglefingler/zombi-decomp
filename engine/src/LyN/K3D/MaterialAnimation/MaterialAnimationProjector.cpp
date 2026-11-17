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

// MaterialAnimationProjector (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   material_anim_natives.cpp          (no class of its own)
//   material_anim_projector.cpp        (no class of its own)

namespace LyN::K3D {

namespace {

MatAnimInstance* instanceOf(i64 inst) { return reinterpret_cast<MatAnimInstance*>(inst); }

// A set's message (0x477AF0): run at the next render's start, or at once without a render list
template <typename F>
void post(MatAnimInstance* inst, F&& command) {
    if (MatAnimCommands* commands = inst->commands()) {
        commands->post(inst, [keep = inst->shared_from_this(), command = std::forward<F>(command)] { command(*keep); });
    } else {
        command(*inst);
    }
}

}  // namespace

i64 MATANIM_CreateInstanceAnim(MDF* m, i64 sub) {
    VisualModifier* v = LyN::Objects::modifierOf<VisualModifier>(m, kComponentVisual);
    if (!v) return 0;
    return reinterpret_cast<i64>(v->matAnimCreate(u32(sub)));
}

i64 MATANIM_CreateInstanceAnimSpec(MDF* m, i64 sub, const MaterialRef* material) {
    VisualModifier* v = LyN::Objects::modifierOf<VisualModifier>(m, kComponentVisual);
    if (!v || !material || !material->key) return 0;
    return reinterpret_cast<i64>(v->matAnimCreateSpec(u32(sub), material->key));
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
    MatAnimInstance* i = instanceOf(inst);
    if (MatAnimCommands* commands = i->commands()) {
        commands->postSetFloat(i->shared_from_this(), u32(level), u32(param), value);
    } else {
        i->setFloat(u32(level), u32(param), value);
    }
}

void MATANIM_SetFloat4(i64 inst, i64 level, i64 param, f32 x, f32 y, f32 z, f32 w) {
    if (!inst) return;
    const std::array<f32, 4> value{x, y, z, w};
    MatAnimInstance* i = instanceOf(inst);
    if (MatAnimCommands* commands = i->commands()) {
        commands->postSetFloat4(i->shared_from_this(), u32(level), u32(param), value.data());
    } else {
        i->setFloat4(u32(level), u32(param), value.data());
    }
}

void MATANIM_SetInt(i64 inst, i32 level, i64 param, i32 value) {
    if (!inst) return;

    // command 7: {instance, level, parameter, value} (0x4EAF40)
    MatAnimInstance* i = instanceOf(inst);
    if (MatAnimCommands* commands = i->commands()) {
        commands->postSetInt(i->shared_from_this(), u32(level), u32(param), value);
    } else {
        i->setInt(u32(level), u32(param), value);
    }
}

i64 MATANIM_CustomBitsGet(MDF* m, i64 sub, i64 level) {
    const VisualModifier* v = LyN::Objects::modifierOf<VisualModifier>(m, kComponentVisual);
    if (!v) return 0;
    return v->matAnimCustomBits(u32(sub), level);
}

i64 MATANIM_CustomBitsGetInst(MDF* m, i64 inst, i64 level) {
    // (the native asks the modifier for its render instance, vt+0x58, and doesn't use it)
    if (!m || !inst) return 0;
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
    post(instanceOf(inst), [l = i32(level), d = *desc, r = i32(rank), a = u32(attach) != 0](MatAnimInstance& i) {
        i.addProjDesc(l, d, r, a);
    });
}

void MATANIM_AddHole(i64, i64, i32, const Gear::Vec3*, const Gear::Vec3*, f32, i64, i64, i32) {
    // 0x829D80: an empty function
}

void matAnimScrRegister(LyN::Script::Registry& r) {
    r.add(0x00AB0003, [](LyN::Script::Evaluator& e) {  // 0x7D50C0 -> 0x7D5460: MATANIM_CreateInstanceAnim(sub)
        LyN::Script::Environment* env = e.environment();
        if (!env) return LyN::Script::NativeResult::stop("SCR material animation has no world host");
        const i32 sub = i32(e.popWord());
        const u32 handle = e.takeModifier();
        LyN::Objects::Modifier* selected = env->modifier(handle);

        if (handle && !selected)
            return LyN::Script::NativeResult::stop("SCR material animation modifier is unresolved");
        const i64 value = MATANIM_CreateInstanceAnim(selected ? selected->handle() : nullptr, sub);

        // the instance's pointer: a handle here, checked through a weak reference (T108)
        e.pushWord(value ? env->animHandle(reinterpret_cast<MatAnimInstance*>(value)) : 0);
        return LyN::Script::NativeResult{};
    });

    r.add(0x00AE0003,
          [](LyN::Script::Evaluator& e) {  // 0x7D6D00 -> 0x7D6E30: MATANIM_SetFloat(inst, level, param, value)
              LyN::Script::Environment* env = e.environment();
              if (!env) return LyN::Script::NativeResult::stop("SCR material animation has no world host");
              const f32 value = e.popFloat();
              const i32 param = i32(e.popWord());
              const i32 level = i32(e.popWord());
              const u32 handle = e.popWord();

              if (!handle) return LyN::Script::NativeResult{};  // 0x7D6E30 returns without an instance
              const auto instance = env->anim(handle);
              if (!instance) return LyN::Script::NativeResult::stop("SCR material animation handle is unresolved");
              MATANIM_SetFloat(reinterpret_cast<i64>(instance.get()), level, param, value);

              return LyN::Script::NativeResult{};
          });

    r.add(0x00B00003, [](LyN::Script::Evaluator& e) {  // 0x7D6A10 -> 0x7D6C20: MATANIM_SetFloat4, seven arguments
        LyN::Script::Environment* env = e.environment();
        if (!env) return LyN::Script::NativeResult::stop("SCR material animation has no world host");
        std::array<f32, 4> value{};
        for (int i = 3; i >= 0; --i) value[size_t(i)] = e.popFloat();
        const i32 param = i32(e.popWord());
        const i32 level = i32(e.popWord());
        const u32 handle = e.popWord();

        if (!handle) return LyN::Script::NativeResult{};  // 0x7D6C20 returns without an instance
        const auto instance = env->anim(handle);
        if (!instance) return LyN::Script::NativeResult::stop("SCR material animation handle is unresolved");
        MATANIM_SetFloat4(reinterpret_cast<i64>(instance.get()), level, param, value[0], value[1], value[2], value[3]);

        return LyN::Script::NativeResult{};
    });
}

// The matrices are the game's rows (m[4 r + c]: row r, column c; a row vector times them), in
// single precision with the exe's sums' order.
#pragma clang fp contract(off)
namespace {

using M16 = f32[16];

void copy16(const f32* src, f32* dst) {
    for (int i = 0; i < 16; i++) dst[i] = src[i];
}

// 0x4B0EE0: a × b for two affine matrices (their fourth columns taken as 0, 0, 0, 1), which it is too
void affineMul(const f32* a, const f32* b, f32* out) {
    f32 r[16];
    for (int i = 0; i < 4; i++)
        for (int c = 0; c < 3; c++) {
            f32 s = a[4 * i] * b[c] + a[4 * i + 1] * b[4 + c] + a[4 * i + 2] * b[8 + c];
            if (i == 3) s = s + b[12 + c];
            r[4 * i + c] = s;
        }
    r[3] = r[7] = r[11] = 0.0f;
    r[15] = 1.0f;
    copy16(r, out);
}

// 0x4B0A90: the inverse of an affine matrix: its 3×3's by cofactors (the identity when the
// determinant is 0), the translation −t times it
void affineInverse(const f32* m, f32* out) {
    f32 i00 = m[5] * m[10] - m[9] * m[6];
    f32 i10 = m[6] * m[8] - m[4] * m[10];
    f32 i20 = m[9] * m[4] - m[5] * m[8];
    const f32 det = m[0] * i00 + m[1] * i10 + m[2] * i20;
    f32 i01 = 0, i02 = 0, i11 = 1, i12 = 0, i21 = 0, i22 = 1;

    if (det == 0.0f) {
        i00 = 1, i10 = 0, i20 = 0;
    } else {
        const f32 inv = 1.0f / det;
        i00 = i00 * inv;
        i20 = i20 * inv;
        i01 = (m[2] * m[9] - m[1] * m[10]) * inv;
        i10 = i10 * inv;
        i02 = (m[1] * m[6] - m[2] * m[5]) * inv;
        i12 = (m[2] * m[4] - m[0] * m[6]) * inv;
        i21 = (m[1] * m[8] - m[0] * m[9]) * inv;
        i22 = (m[0] * m[5] - m[1] * m[4]) * inv;
        i11 = (m[0] * m[10] - m[2] * m[8]) * inv;
    }

    const f32 tx = -m[12], ty = -m[13], tz = -m[14];
    out[0] = i00, out[1] = i01, out[2] = i02, out[3] = 0;
    out[4] = i10, out[5] = i11, out[6] = i12, out[7] = 0;
    out[8] = i20, out[9] = i21, out[10] = i22, out[11] = 0;
    out[12] = ty * i10 + tx * i00 + i20 * tz;
    out[13] = ty * i11 + tx * i01 + i21 * tz;
    out[14] = ty * i12 + tx * i02 + i22 * tz;
    out[15] = 1;
}

// 0x478AA0: a × b, every element of both
void mul(const f32* a, const f32* b, f32* out) {
    f32 r[16];
    for (int i = 0; i < 4; i++)
        for (int c = 0; c < 4; c++)
            r[4 * i + c] =
                a[4 * i] * b[c] + a[4 * i + 1] * b[4 + c] + a[4 * i + 2] * b[8 + c] + a[4 * i + 3] * b[12 + c];
    copy16(r, out);
}

// 0xB63A40: the off-centre orthographic projection of the box (l, b, n)..(r, t, f): x and y to
// −1..1, z to 0..1
void ortho(f32 l, f32 r, f32 b, f32 t, f32 n, f32 f, f32* out) {
    for (int i = 0; i < 16; i++) out[i] = 0;
    out[0] = 2.0f / (r - l);
    out[5] = 2.0f / (t - b);
    out[10] = 1.0f / (f - n);
    out[12] = (l + r) / (l - r);
    out[13] = (t + b) / (b - t);
    out[14] = n / (n - f);
    out[15] = 1.0f;
}

// What a slot's matrix follows: for a rank, the binding's bone (+0x58 [rank]) and matrix (+0x00),
// answering true; for a negative rank the render instance's matrix (+0x20) in `matrix`, false
bool followed(const VisualModifier& ri, i32 rank, M16 bone, M16 matrix) {
    if (rank < 0) {
        copy16(ri.matrix().m, matrix);
        return false;
    }

    Gear::Mat4 b, m;
    if (!ri.bindingBone(rank, b, m)) {
        // [I] A render instance without a skin binding: the exe reads through its null +0xB0; here the
        // render instance's matrix stands in (docs/deviations.md T58 (1))
        copy16(ri.matrix().m, matrix);
        return false;
    }

    copy16(b.m, bone);
    copy16(m.m, matrix);
    return true;
}

}  // namespace

i32 MatAnimProjector::addProjDesc(const TextureProjectorDesc& d, i32 rank, bool attach, const VisualModifier* ri) {
    // 0x4FD980
    u32 k = count_;
    if (k < 4) {
        count_ = k + 1;
    } else {
        k = oldest_;
        oldest_ = (oldest_ + 1) & 3;
    }

    Slot& s = slots_[k];

    // The box: 0xB63A40(−w, w, −h, h, near, far) times the bias (0x4791A0's identity with
    // m00 0.5, m11 0.5, m22 2, m30 0.5, m31 0.5, m32 −1), 0x478AA0
    f32 box[16], bias[16];
    ortho(-d.width, d.width, -d.height, d.height, d.nearPlane, d.farPlane, box);
    for (int i = 0; i < 16; i++) bias[i] = (i % 5 == 0) ? 1.0f : 0.0f;
    bias[0] = 0.5f, bias[5] = 0.5f, bias[10] = 2.0f, bias[12] = 0.5f, bias[13] = 0.5f, bias[14] = -1.0f;
    mul(box, bias, s.orthoBias);

    // The projector's matrix (0xB63390 and 0xB63EA0 at the origin, or the explicit one)
    copy16(projectorMatrix(d).m, s.matrix);
    s.distFadeFraction = d.fadeFraction;  // +0x9C
    s.rank = rank;                        // +0x120
    s.fade = d.alpha;                     // +0x124
    if (attach && ri) {
        // Into the followed space: P × inverse(B), B the bone's matrix times the binding's (0x4B0EE0),
        // or the render instance's matrix for a negative rank
        f32 bone[16], matrix[16], b[16], inv[16];
        if (followed(*ri, rank, bone, matrix))
            affineMul(bone, matrix, b);
        else
            copy16(matrix, b);
        affineInverse(b, inv);
        affineMul(s.matrix, inv, s.matrix);
    }

    s.texture = d.texture;  // (the texture's handle by key, [0xDB9258] vt+0x28)
    draw_.lastSlot = i32(k);
    return i32(k);
}

void MatAnimProjector::update(bool force, const VisualModifier* ri) {
    // 0x4FE8D0: nothing to draw without a projection (vt+0x24) unless FORCE_PROJECTION
    draw_.count = count_;
    if (count_ == 0 && !force) return;
    if (!ri) return;  // (the instance's +0x10: its render instance)
    for (u32 k = 0; k < count_; k++) {
        const Slot& s = slots_[k];
        f32 bone[16], matrix[16], w[16];
        f32 boneWorld[16] = {};
        const bool onBone = followed(*ri, s.rank, bone, matrix);

        if (onBone) {
            f32 pb[16];
            affineMul(s.matrix, bone, pb);  // the slot's matrix times the bone's (+0x58 [rank])
            affineMul(pb, matrix, w);       // then the binding's (+0x00)
            affineMul(bone, matrix, boneWorld);
        } else {
            affineMul(s.matrix, matrix, w);  // the render instance's (+0x20)
        }

        MatAnimProjectorDraw::Slot& o = draw_.slots[k];

        // (tools) how far the projector's origin is from the bone's world position this frame: the
        // wound's offset from its bone, fixed by the pose its descriptor was read from
        o.boneOffset = onBone ? std::sqrt((w[12] - boneWorld[12]) * (w[12] - boneWorld[12]) +
                                          (w[13] - boneWorld[13]) * (w[13] - boneWorld[13]) +
                                          (w[14] - boneWorld[14]) * (w[14] - boneWorld[14]))
                              : 0.0f;

        // +0x3A0 + 0x10 k: −W's Z axis (its w, the draw setup's 0, negated too)
        o.direction[0] = -w[8], o.direction[1] = -w[9], o.direction[2] = -w[10], o.direction[3] = -0.0f;

        // +0x2E0 + 0x30 k: the columns 0..2 of inverse(W) × the box and bias
        f32 inv[16], t[16];
        affineInverse(w, inv);
        mul(inv, s.orthoBias, t);
        for (int j = 0; j < 3; j++)
            for (int r = 0; r < 4; r++) o.worldToTexture[j][r] = t[4 * r + j];
        o.texture = s.texture;
        o.distFadeFraction = s.distFadeFraction;
        o.fade = s.fade;
        o.origin = {w[12], w[13], w[14]};
        o.rank = s.rank;
    }
    // (then VS c17..c32, 0x5B0490(0, +0x2E0, 16))
}

}  // namespace LyN::K3D
