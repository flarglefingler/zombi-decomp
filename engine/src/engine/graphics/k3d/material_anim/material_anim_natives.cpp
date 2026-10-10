#include "k3d/material_anim/material_anim_natives.h"

#include <string_view>
#include <array>

#include "abi/texture_projector.h"
#include "k3d/material_anim/material_anim.h"
#include "k3d/material_anim/material_anim_commands.h"
#include "k3d/visual/visual_modifier.h"
#include "obj/game_object.h"

namespace k3d {

namespace {

MatAnimInstance* instanceOf(i64 inst) { return reinterpret_cast<MatAnimInstance*>(inst); }

// A set's message (0x477AF0): run at the next render's start, or at once without a render list
template <typename F>
void post(MatAnimInstance* inst, F&& command) {
    if (zd_MatAnimCommands* commands = inst->commands()) {
        commands->post(inst, [keep = inst->shared_from_this(), command = std::forward<F>(command)] { command(*keep); });
    } else {
        command(*inst);
    }
}

}  // namespace

i64 MATANIM_CreateInstanceAnim(zd_MDF* m, i64 sub) {
    VisualModifier* v = obj::modifierOf<VisualModifier>(m, kComponentVisual);
    if (!v) return 0;
    return reinterpret_cast<i64>(v->matAnimCreate(u32(sub)));
}

i64 MATANIM_CreateInstanceAnimSpec(zd_MDF* m, i64 sub, const zd_MaterialRef* material) {
    VisualModifier* v = obj::modifierOf<VisualModifier>(m, kComponentVisual);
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
    post(instanceOf(inst), [l = u32(level), p = u32(param), value](MatAnimInstance& i) { i.setFloat(l, p, value); });
}

void MATANIM_SetFloat4(i64 inst, i64 level, i64 param, f32 x, f32 y, f32 z, f32 w) {
    if (!inst) return;
    const std::array<f32, 4> value{x, y, z, w};
    post(instanceOf(inst), [l = u32(level), p = u32(param), value](MatAnimInstance& i) {
        i.setFloat4(l, p, value.data());
    });
}

void MATANIM_SetInt(i64 inst, i32 level, i64 param, i32 value) {
    if (!inst) return;
    // command 7: {instance, level, parameter, value} (0x4EAF40)
    post(instanceOf(inst), [l = u32(level), p = u32(param), value](MatAnimInstance& i) { i.setInt(l, p, value); });
}

i64 MATANIM_CustomBitsGet(zd_MDF* m, i64 sub, i64 level) {
    const VisualModifier* v = obj::modifierOf<VisualModifier>(m, kComponentVisual);
    if (!v) return 0;
    return v->matAnimCustomBits(u32(sub), level);
}

i64 MATANIM_CustomBitsGetInst(zd_MDF* m, i64 inst, i64 level) {
    // (the native asks the modifier for its render instance, vt+0x58, and doesn't use it)
    if (!m || !inst) return 0;
    return instanceOf(inst)->customBitsGet(level);
}

i64 MATANIM_TestType(i64 inst, i64 level, const char* typeName) {
    if (!inst || !typeName || level < 0 || level >= instanceOf(inst)->count()) return 0;
    // [I, T106] The native receives the PC RTTI name; the shipped .mta stores
    // its short class name. WeatherManager asks only for K3D_material_Refraction.
    const std::string_view name(typeName);
    const std::string_view prefix("K3D_material_");
    const std::string_view shortName = name.starts_with(prefix) ? name.substr(prefix.size()) : name;
    return instanceOf(inst)->layer(u16(level)).source().isClass(shortName.data()) ? 1 : 0;
}

void MATANIM_AddProjDesc(i64 inst, i64 level, const zd_TextureProjectorDesc* desc, i64 rank, u64 attach) {
    // 0x7D4910: nothing without an instance; command 12 {instance, level, the description's copy, rank,
    // attach} (0x4EAF80)
    if (!inst || !desc) return;
    post(instanceOf(inst), [l = i32(level), d = *desc, r = i32(rank), a = u32(attach) != 0](MatAnimInstance& i) {
        i.addProjDesc(l, d, r, a);
    });
}

void MATANIM_AddHole(i64, i64, i32, const core::Vec3*, const core::Vec3*, f32, i64, i64, i32) {
    // 0x829D80: an empty function
}

}  // namespace k3d
