#pragma once

#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::SoundAreaForManager (hash 0xEC5EABBC, size 0x30, registration 0x102A6020, constructor
// 0x102A5FF0, vtable 0x1034A3D8; the AI of each of the game's 53 sound field objects, SND_SNF_*.obj):
// gives its object's sound field to the rabbids::SoundManager. It has no fields and its update
// does nothing (vt+0x48, +0x4C, +0x50: 0x1019F8A0).
namespace rabbids {

class SoundAreaForManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SoundAreaForManager";

    explicit SoundAreaForManager(const reflx::View&) {}

    // vt+0x14 (0x102A5F50): the object's sound field (OBJ_MDFGet class 0x17) and its handle (the
    // object's vt+0x14, 0x10006150) added to the manager's fields (0x102A45B0; the manager must
    // exist, the DLL doesn't check), then BeforeDestroy_CB hooked on its AI modifier (0x1000B280,
    // mask 0xDFFFF)
    void init() override;

private:
    // BeforeDestroy_CB (0x102A5F00): the object's sound field taken out of the manager's list (0x102A50B0) and the
    // modifier's world callbacks (engine vt+0x58). The engine runs it when the object is deleted, a dropped world's
    // included: without it the manager keeps the fields of worlds that are gone (SA-019, OT-0362)
    static void beforeDestroy(ai::Model* model);
};

}  // namespace rabbids
