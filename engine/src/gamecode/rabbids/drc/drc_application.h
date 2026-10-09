#pragma once

#include "abi/ai_model.h"
#include "core/types.h"

// rabbids::DRCApplication (hash 0xFB2A1704, size 0xD8, registration 0x101CF8C0 over 0xE244E7DD,
// constructor 0x101CE120, vtable 0x10339450): the base of the GamePad's ("DRC") applications, the
// objects the DRC manager lists (m_AvailableApplications) and drives: their objects aren't applied
// (control flags 0xC51), so the manager's switch runs their update (vt+0x1C) for the present ones
// every frame (0x102AD010) and turns them on and off (vt+0x70). docs/gameplay/inventory.md 9.2.
// Reflected: m_status (+0x60), m_nameID (+0x64). What's mirrored: the manager's links, the on
// state, the readiness and the manager's part of the update; the GamePad's screen, its touch zones
// and its phases (vt+0x8C, +0x90, +0x94) aren't (the screens' package, inventory.md 11, 4d).
namespace rabbids {

class DRCManager;
struct zd_Player;

class DRCApplication : public ai::Model {
public:
    // vt+0x10 (0x101CF890): not ready, no game player or controller
    void zd_Reset() override;
    // vt+0x14 (0x101CF6D0): off
    void zd_Init() override { on_ = false; }
    // vt+0x1C (0x101CF6E0): ready once vt+0x80 says so (+0xD0's 2); while ready and on, the
    // screen's phase (vt+0x8C, +0x90 or +0x94 by +0xD0's 8, 0x10, 0x20: [I] not mirrored) and the
    // time on (+0x8C) counted. The DRC manager's switch runs it (the objects aren't applied)
    void zd_Update(f32 dt) override;
    // vt+0x70 (0x101CF350): on or off. [I] Of the base: the on state (+0xA4, not for the inventory,
    // type 12, which keeps its own), m_status, the time (+0xA8, −1 off) and the phase (+0xD0's 8);
    // not the AI director's notice (0x102E10C0, 0x102E1280(0x24…)), the GamePad's cursor and touch
    // (0x100044E0, 0x10196A90) or vt+0x9C
    virtual void activeSet(bool on);
    // vt+0x80 (0x101CF0B0): the game player 0 (0x102DBCF0, the players list's +0x10C8) and its
    // controller (+0x34) found (+0x98, +0xA0), the phase 8; false without them. [I] The views'
    // flags, the touch's set-up (0x102DF440, +0x9C = 0x1000E540()) and +0x68 (the manager's +0x410)
    // aren't mirrored
    virtual bool ready();

    // 0x101CF790 (the manager's switch, before vt+0x1C): +0xCC the AI manager's update count; on,
    // the time on (+0xA8) counted. [I] The game player's GamePad display switch (0x1019A8E0,
    // 0x10196A90) isn't mirrored
    void managerUpdate(f32 dt);

    // 0x102AB360 / 0x102AA660: the manager that lists it (+0x94) and its type there (+0xC8)
    void managerSet(DRCManager* manager, i32 type) {
        manager_ = manager;
        type_ = type;
    }
    DRCManager* manager() const { return manager_; }  // +0x94
    i32 type() const { return type_; }                // +0xC8
    bool on() const { return on_; }                   // +0xA4
    zd_Player* player() const { return player_; }     // +0x98

protected:
    DRCManager* manager_ = nullptr;  // +0x94
    zd_Player* player_ = nullptr;    // +0x98
    void* controller_ = nullptr;     // +0xA0: the game player's controller (+0x34)
    bool on_ = false;                // +0xA4
    f32 onTime_ = -1;                // +0xA8
    i32 type_ = 0x21;                // +0xC8 (the constructor's 0x21)
    i32 status_ = 0;                 // m_status (+0x60)
    f32 time_ = 0;                   // +0x8C
    u32 updates_ = 0;                // +0xCC
    u32 flags_ = 0;                  // +0xD0: 2 ready, 8 / 0x10 / 0x20 the screen's phase
};

}  // namespace rabbids
