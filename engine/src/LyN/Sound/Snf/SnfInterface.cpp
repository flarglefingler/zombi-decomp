#include "Sound/Snf/SnfInterface.h"

#include "Objects/modifier.h"
#include "Sound/Snf/Field.h"
#include "Sound/SoundWorld.h"

namespace LyN::Sound {

namespace {
// The field's object, from its sound field modifier (class 23); 0 for anything else
u32 fieldObject(MDF* field) {
    const LyN::Objects::Modifier* m = LyN::Objects::Modifier::from(field);
    return m && m->type() == kComponentSoundField ? m->objectKey() : 0;
}
}  // namespace

i32 SnfInterface::areaCurrentGet(MDF* field, u32 layer) {
    const u32 key = fieldObject(field);
    return world_ && key ? world_->areaCurrent(key, layer) : -1;
}

i32 SnfInterface::bindAreasGet(MDF* field, u32 layer, i32 (&areas)[4]) {
    const u32 key = fieldObject(field);
    for (i32& a : areas) a = -1;
    return world_ && key ? world_->bindAreas(key, layer, areas) : 0;
}

i32 SnfInterface::bindCurrentGet(MDF* field, u32 layer) {
    const u32 key = fieldObject(field);
    return world_ && key ? world_->bindCurrent(key, layer) : -1;
}

f32 SnfInterface::progressionGet(MDF* field, u32 layer) {
    const u32 key = fieldObject(field);
    return world_ && key ? world_->progression(key, layer) : 0.0f;
}

void SnfInterface::bindOpenSet(MDF* field, u32 layer, i32 bind, f32 level) {
    const u32 key = fieldObject(field);
    if (world_ && key) world_->bindOpenSet(key, layer, bind, level);
}

i32 SnfInterface::bindFind(MDF* field, u32 layer, const Gear::Vec3* point, f32 height) {
    const u32 key = fieldObject(field);
    return world_ && key && point ? world_->bindFind(key, layer, *point, height) : -1;
}

i32 SnfInterface::areaFind(MDF* field, u32 layer, const Gear::Vec3* point) {
    const u32 key = fieldObject(field);
    return world_ && key && point ? world_->areaFind(key, layer, *point) : -1;
}

}  // namespace LyN::Sound
