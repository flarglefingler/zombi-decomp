#pragma once

#include "Abi/SnfInterface.h"

// The engine's snf::Interface (Abi/SnfInterface.h; the exe's object at vtable 0xC90010): the binds
// of the level's sound fields, which the gamecode's doors open and close. The fields run in the
// sound world (Sound/SoundWorld.h), built from the scene; a run-time object's sound field modifier (class
// 23, kept in its list by wor::Objects) stands for the field of the scene's object of the same key.
// [I] The field's state isn't the modifier's own: the level's sound objects are still the scene's
// (docs/deviations.md T26).
namespace LyN::Sound {

class SoundWorld;

class SnfInterface final : public snf::Interface {
public:
    // The sound world the fields run in; null (no sound, or the headless mode without --fields) gives no
    // field: no bind is found, none is current.
    void setWorld(SoundWorld* world) { world_ = world; }

    i32 areaCurrentGet(MDF* field, u32 layer) override;
    i32 bindAreasGet(MDF* field, u32 layer, i32 (&areas)[4]) override;
    i32 bindCurrentGet(MDF* field, u32 layer) override;
    f32 progressionGet(MDF* field, u32 layer) override;
    void bindOpenSet(MDF* field, u32 layer, i32 bind, f32 level) override;
    i32 bindFind(MDF* field, u32 layer, const Gear::Vec3* point, f32 height) override;
    i32 areaFind(MDF* field, u32 layer, const Gear::Vec3* point) override;

private:
    SoundWorld* world_ = nullptr;
};

}  // namespace LyN::Sound
