#pragma once

#include <vector>

#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::RessourceSpawner (hash 0x6E9229B8, size 0x58, registration 0x10239030, vtable 0x10343250;
// base rabbids::AIBasic): a point the resources manager (rabbids::RessourcesManager, docs/gameplay/
// loot.md 8) puts its items at, in the area of its CCTV hub (m_HUB). The AI_RessourceSpawner
// objects are ones: each registers with the manager at its init and, given an item, copies the
// type's pickup onto itself (one at most). The loot containers derive from it
// (Gameplay/Loot/ai_interactive_object_callback.h) but don't register (their init is their own): a
// container with a hub is only emptied at its reset.
namespace rabbids {

class HUB_CCTV;

class RessourceSpawner : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::RessourceSpawner";

    explicit RessourceSpawner(const reflx::View& values);

    // vt+0x10's part (0x10238FB0): the object's apply rank 0x10 (OBJ_ApplyRankSet), +0x54 cleared,
    // the spawned copy let go (+0x50), the count (+0x4C) 0, the types given emptied (+0x44)
    void reset() override;

    // vt+0x14 (0x10238F10): registered with the resources manager (the AI manager's +0x9C,
    // 0x102C4C20)
    void init() override;

    // vt+0x54 (0x10238CE0): `count` of `type` given: refused when full (vt+0x64); with the game
    // player's actor's inventory, the type's template pickup (0x1024A530) copied (OBJ_Duplicate,
    // +0x50) at the spawner's matrix, its offset applied (0x10169DB0), its count `count` and the
    // manager's mark (+0x640), rendered unless m_Invisible, applied, 5 mm up, with m_Invisible
    // its custom bit 2; the count (+0x4C) + 1. True unless full or without a template (true
    // without the player's inventory, nothing done)
    virtual bool add(i32 type, i32 count);

    // vt+0x58 / vt+0x5C (0x10238F00): the copies made (+0x4C)
    virtual i32 itemTotal() const { return count_; }

    // vt+0x64 (0x10238FA0): one copy made (+0x4C == 1)
    virtual bool full() const { return count_ == 1; }

    // vt+0x68: nothing (a container's empties its items)
    virtual void emptied() {}

    // 0x10238F60: m_HUB's object, when it's loaded, has a rabbids::HUB_CCTV (0x10238B50: its AI
    // instances, OBJ_MDFGet 0x45), that instance; null else
    HUB_CCTV* hubInstance() const;
    bool hub() const { return hubInstance() != nullptr; }
    bool weaponAllowed() const { return m_WeaponAllowed; }  // +0x38 m_WeaponAllowed

    // +0x54: 1 for a loot container (its reset), which the manager's spawner lists report
    // (0x102C49E0's third argument: the dealing's misses never end it)
    i32 flag54() const { return flag54_; }

    // +0x3C: the types the manager gave (0x102C3410 appends each)
    void typeGiven(i32 type) { types_.push_back(type); }

protected:
    u32 m_HUB = 0;            // +0x30 m_HUB (an object reference)
    bool m_WeaponAllowed = false;  // +0x38 m_WeaponAllowed
    bool m_Invisible = false;      // +0x39 m_Invisible
    std::vector<i32> types_;      // +0x3C (begin +0x40, count +0x44)
    i32 count_ = 0;               // +0x4C
    OBJ* spawned_ = nullptr;   // +0x50: the last copy
    i32 flag54_ = 0;              // +0x54
};

}  // namespace rabbids
