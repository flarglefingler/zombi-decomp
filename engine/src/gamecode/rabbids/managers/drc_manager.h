#pragma once

#include <array>
#include <vector>

#include "abi/ai_model.h"
#include "reflx/reflection.h"

// rabbids::DRCManager (hash 0x0931241A, size 0x6E8, registration 0x102AFF70, vtable 0x1034A858;
// Mng_DRC.obj in the kit world _kit_interne, the AIManager's +0x5C): the GamePad's ("DRC")
// applications' manager. Here (docs/gameplay/inventory.md 2.3, 9): the applications it lists
// (m_AvailableApplications) and its table of them by type (+0x54, filled by its init from the AI
// manager), its readiness, whether the player has a backpack (+0x6D9) and the Prepper pad (+0x6DA),
// and the switch that runs the present applications' updates every frame. The screens' requests,
// Tab and the switch's start of behaviour 0x43 are the backpack's (inventory.md 11, 4b); the
// GamePad's call buttons, its touch zones and its FIRe elements aren't mirrored.
namespace rabbids {

class APPQuestItems;
class DRCApplication;
struct zd_Player;

class DRCManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::DRCManager";

    // The types of m_AvailableApplications' entries the inventory reaches
    enum Application : i32 { kMiniMap = 11, kInventory = 12, kAim = 18, kQuestItems = 20 };
    static constexpr i32 kTypes = 0x21;

    explicit DRCManager(const reflx::View& values);
    ~DRCManager() override;

    // vt+0x10 (0x102AFD30): not ready, no backpack or Prepper pad, the table emptied, no current
    // application. [I] Its other fields (the touch zones +0x5C8..+0x5D8, +0x610, the screens'
    // requests, the jamming's) aren't mirrored
    void zd_Reset() override;
    // vt+0x0C (0x102AFD00): the attach, the AIManager's +0x5C. [I] As the other managers', the
    // instance's init does it here (docs/deviations.md T24).
    void zd_Init() override;

    // DAT_1038D7B4 +0x5C, null without either
    static DRCManager* instance();

    // vt+0x48 (0x102AB360), from the AI manager's init (0x10284DB0): every listed application's
    // manager (+0x94, 0x102A9DB0), then the table's entries (0x102AA660) for the types in its order
    // (the campaign's 11, 17, 16, 21, 22, 31, 26, 28, 29, 30, 10, 24, 25, 27, 19, 32, then 12, 7,
    // 18, 20, 23): the first listed object of the type whose AI instance is a DRC application, its
    // m_Group and type (+0xC8). [I] An entry whose object the world doesn't have stays absent (the
    // DLL's would hold a null instance); the entries' names (+0x60, 0x102FDC20), the minimap's
    // sounds (0x10039B30, 0x10039B10) and the FIRe elements (dps_application_*) aren't mirrored
    void appsInit();
    // vt+0x4C (0x102ACE00), from the AI manager's update: in the campaign, once ready (0x102AB000):
    // the backpack (0x102AE950), the Prepper pad (0x102AE9B0), the switch (0x102AD010). [I] The
    // screens' requests (0x102AEA00), the close (0x102AD320) and Tab (0x102AE1D0) are 4b's; the call
    // buttons (0x102AE350), the jamming (0x102AE7A0), the tutorials' states (0x102AE110) and the
    // touch flags (+0x6E0) aren't mirrored
    void update(f32 dt);

    // 0x102AAB80: the AI instance of the listed object of that type (m_AvailableApplications'
    // m_Object, the first entry whose m_Type it is); null without one. [I] The object is the one the
    // world runs (ai::EngineInterface::zd_KitObjectGet)
    ai::Model* application(i32 type) const;
    // 0x102AABF0: the table's application of that type, null when absent
    DRCApplication* applicationAt(i32 type) const;
    // 0x102AAF70: the quest items' (+0x284, the table's 20)
    APPQuestItems* questItems() const;
    // +0x6D9 (0x102AE950): the quest items' application holds a backpack (532, 533 or 534);
    // 0x102AC010 reads it (or the game flags' bit 6, [I] 0)
    bool hasBackpack() const { return hasBackpack_; }
    // 0x102AE950
    void backpackUpdate();
    // +0x6DA (0x102AE9B0): the quest items' application holds the Prepper pad (0x208 or 0x209)
    bool hasPrepperPad() const { return hasPrepperPad_; }
    // +0x658: the current application (−1 none), +0x650 the one asked (12)
    i32 current() const { return current_; }
    bool ready() const { return ready_; }  // +0x5B8

private:
    // 0x102AA660: the table's entry of a type from the first listed object of it
    void entryFill(i32 type);
    // 0x102AB000: ready (+0x5B8) once player 0 (the players list holding one) has its actor with an
    // inventory, the HUD its GamePad part and the player its controller: the current application
    // none, the asked one 12. [I] Its touch zones (0x10196AF0), FIRe's dps_call elements, the
    // cursor (0x100044E0) and the tutorials' states (+0x6C4..+0x6D4) aren't mirrored
    bool readyTest();
    // 0x102AE9B0
    void prepperPadUpdate();
    // 0x102AD010: with no current application, the minimap's on and current; the present
    // applications other than the current one switched off (vt+0x70(0); +0x6C0 whether that one was
    // of group 1), the current one on (vt+0x70(1); of group 1 and +0x6C0 clear: 0x102AC4F0, 4b);
    // every present one's manager part (0x101CF790) and update (vt+0x1C). [I] The switch to the
    // macro map (+0x6C1), the next application's 0x102AD320 and the pad's close (+0x62A) are 4b's
    void switchUpdate(f32 dt);

    struct zd_Application {
        u32 object = 0;  // m_Object (+0)
        i32 type = -1;   // m_Type (+8)
        i32 group = 0;   // m_Group (+0xC)
    };
    std::vector<zd_Application> applications_;  // m_AvailableApplications (+0x40: +0x44 / +0x48)
    // +0x54: the table by type, 0x1C each
    struct zd_Entry {
        DRCApplication* app = nullptr;  // +0x00
        bool present = false;           // +0x04
        i32 group = 0;                  // +0x08: m_Group (1: the backpack's group)
        i32 type = -1;                  // +0x14: m_Type
        i32 groupIndex = 0;             // +0x18: a group-1 application's index (12 → 1, 20 → 2, …)
    };
    std::array<zd_Entry, kTypes> entries_{};
    bool ready_ = false;          // +0x5B8
    zd_Player* player_ = nullptr; // +0x5BC: the game player 0
    void* controller_ = nullptr;  // +0x620: its controller (+0x34)
    i32 asked_ = 12;              // +0x650
    i32 current_ = -1;            // +0x658
    bool groupOneOff_ = false;    // +0x6C0
    bool hasBackpack_ = false;    // +0x6D9
    bool hasPrepperPad_ = false;  // +0x6DA
    void* hudDrc_ = nullptr;      // +0x6DC: the HUD's GamePad part
};

}  // namespace rabbids
