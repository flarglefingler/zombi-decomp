#include "snd/snf/snf_interface.h"

#include "obj/modifier.h"
#include "snd/snf/field.h"
#include "snd/world.h"

namespace snd {

namespace {
// The field's object, from its sound field modifier (class 23); 0 for anything else
u32 fieldObject(zd_MDF* field) {
    const obj::Modifier* m = obj::Modifier::from(field);
    return m && m->type() == kComponentSoundField ? m->objectKey() : 0;
}
}  // namespace

i32 SnfInterface::zd_AreaCurrentGet(zd_MDF* field, u32 layer) {
    const u32 key = fieldObject(field);
    return world_ && key ? world_->areaCurrent(key, layer) : -1;
}

i32 SnfInterface::zd_BindAreasGet(zd_MDF* field, u32 layer, i32 (&areas)[4]) {
    const u32 key = fieldObject(field);
    for (i32& a : areas) a = -1;
    return world_ && key ? world_->bindAreas(key, layer, areas) : 0;
}

i32 SnfInterface::zd_BindCurrentGet(zd_MDF* field, u32 layer) {
    const u32 key = fieldObject(field);
    return world_ && key ? world_->bindCurrent(key, layer) : -1;
}

f32 SnfInterface::zd_ProgressionGet(zd_MDF* field, u32 layer) {
    const u32 key = fieldObject(field);
    return world_ && key ? world_->progression(key, layer) : 0.0f;
}

void SnfInterface::zd_BindOpenSet(zd_MDF* field, u32 layer, i32 bind, f32 level) {
    const u32 key = fieldObject(field);
    if (world_ && key) world_->bindOpenSet(key, layer, bind, level);
}

i32 SnfInterface::zd_BindFind(zd_MDF* field, u32 layer, const core::Vec3* point, f32 height) {
    const u32 key = fieldObject(field);
    return world_ && key && point ? world_->bindFind(key, layer, *point, height) : -1;
}

i32 SnfInterface::zd_AreaFind(zd_MDF* field, u32 layer, const core::Vec3* point) {
    const u32 key = fieldObject(field);
    return world_ && key && point ? world_->areaFind(key, layer, *point) : -1;
}

}  // namespace snd
