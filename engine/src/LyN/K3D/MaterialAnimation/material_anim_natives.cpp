#include "K3D/MaterialAnimation/material_anim_natives.h"

#include <string_view>
#include <array>

#include "Abi/TextureProjector.h"
#include "K3D/MaterialAnimation/material_anim.h"
#include "K3D/MaterialAnimation/material_anim_commands.h"
#include "K3D/Visual/visual_modifier.h"
#include "Objects/GameObject.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "Script/Registry.h"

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

}  // namespace LyN::K3D
