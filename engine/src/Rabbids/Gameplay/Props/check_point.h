#pragma once

#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::CheckPoint (hash 0x043F5EEF, size 0x30, registration 0x10287140, constructor 0x10287110,
// vtable 0x10348400; the 140 LD_Checkpoint*.obj of the mission and revisit worlds, each a zone of the
// level): while a game player stands in one of its object's zones, the level manager's player spawn
// (+0x94, the object the flow places the players at) is this object. It has no fields.
// docs/gameplay/flow/streaming.md 5.
namespace rabbids {

class CheckPoint final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::CheckPoint";

    explicit CheckPoint(const reflx::View&) {}

    // vt+0x1C (0x10286F70, not AIRoot's): unless this object is the player spawn already, each
    // active game player's actor position (0x102DB660, up to 4) is tested against the object's
    // applied zones (ZDE_OverlapBvPos, the ZDE modifiers OBJ_MDFGet 0x13); the first hit makes the
    // object the level manager's player spawn (0x1000B810 on its +0x94)
    void update(f32 dt) override;
};

}  // namespace rabbids
