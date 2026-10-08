#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "reflx/reflection.h"

// rabbids::DRCManager (hash 0x0931241A, size 0x6E8, registration 0x102AFF70; Mng_DRC.obj in the kit
// world _kit_interne, the AIManager's +0x5C): the GamePad's ("DRC") applications' manager. Here what
// the inventory needs (docs/gameplay/inventory.md 2.3): the applications it lists
// (m_AvailableApplications) and the one of a type (0x102AAB80), and whether the player has a
// backpack (+0x6D9, 0x102AE950). Its update, the applications' switching and screens are the
// backpack's (inventory.md 9), not mirrored yet.
namespace rabbids {

class DRCManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::DRCManager";

    // The types of m_AvailableApplications' entries the inventory reaches
    enum Application : i32 { kInventory = 12, kAim = 18, kQuestItems = 20 };

    explicit DRCManager(const reflx::View& values);
    ~DRCManager() override;

    // vt+0x0C: the attach, the AIManager's +0x5C. [I] As the other managers', the instance's init
    // does it here (docs/deviations.md T24).
    void zd_Init() override;

    // DAT_1038D7B4 +0x5C, null without either
    static DRCManager* instance();

    // 0x102AAB80: the AI instance of the listed object of that type (m_AvailableApplications'
    // m_Object, the first entry whose m_Type it is); null without one. [I] The object is the one the
    // world runs (ai::EngineInterface::zd_KitObjectGet)
    ai::Model* application(i32 type) const;
    // +0x6D9 (0x102AE950): the quest items' application holds a backpack (532, 533 or 534);
    // 0x102AC010 reads it (or the game flags' bit 6, [I] 0). [I] The quest items' application isn't
    // mirrored: none (docs/deviations.md T71)
    bool hasBackpack() const { return hasBackpack_; }
    // 0x102AE950
    void backpackUpdate();

private:
    struct zd_Application {
        u32 object = 0;  // m_Object (+0)
        i32 type = -1;   // m_Type (+8)
        i32 group = 0;   // m_Group (+0xC)
    };
    std::vector<zd_Application> applications_;  // m_AvailableApplications (+0x40: +0x44 / +0x48)
    bool hasBackpack_ = false;                  // +0x6D9
};

}  // namespace rabbids
