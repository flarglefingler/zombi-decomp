#pragma once

#include "abi/ai_model.h"
#include "reflx/reflection.h"

// rabbids::RessourceSpawner (hash 0x6E9229B8, size 0x58, registration 0x10239030; base
// rabbids::AIBasic): an object the resources manager (rabbids::RessourcesManager) fills with items
// through a CCTV hub (m_HUB). The loot containers derive from it (gpe/loot/
// ai_interactive_object_callback.h); what they use is mirrored: the reset and the hub's test.
// [I] Its spawn of a pickup (0x10238CE0) and the resources manager aren't mirrored (docs/deviations.md
// T93).
namespace rabbids {

class RessourceSpawner : public ai::Model {
public:
    explicit RessourceSpawner(const reflx::View& values);

    // vt+0x10's part (0x10238FB0): the object's apply rank 0x10 (OBJ_ApplyRankSet), +0x54 cleared,
    // the spawned item's references let go (+0x44..+0x50: none here)
    void zd_Reset() override;

    // 0x10238F60: m_HUB's object, when it's loaded, has a rabbids::HUB_CCTV (0x10238B50: its AI
    // instances, OBJ_MDFGet 0x45, the class registrator's test with 0xA121FC52). [I] HUB_CCTV isn't a
    // mirrored class: its AI modifiers are tested by the class their .ai names (as the mission
    // manager's markers, docs/deviations.md T11)
    bool hub() const;

protected:
    u32 hubKey_ = 0;            // +0x30 m_HUB (an object reference)
    bool weaponAllowed_ = false;  // +0x38 m_WeaponAllowed
    bool invisible_ = false;      // +0x39 m_Invisible
    i32 flag54_ = 0;              // +0x54: 0 at the base's reset (the container sets 1: [I] its reader isn't traced)
};

}  // namespace rabbids
