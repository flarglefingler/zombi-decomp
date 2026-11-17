#pragma once

#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Gameplay/Loot/PickableObject.h"
#include "Rabbids/Library/StateMachine.h"

// Traps (header): AI_Trap, AI_MineTrap.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   trap.h                             AI_Trap
//   mine_trap.h                        AI_MineTrap

namespace Rabbids {

class ScannerPickable;

// AI_Trap, registrar 0x101642F0, hash 0x298AB3FB. Its state ids/events are 0x10163DB0's.
class AI_Trap : public PickableObject {
public:
    static constexpr const char* kClassName = "rabbids::AI_Trap";
    explicit AI_Trap(const reflx::View& v) : AI_Trap(v, kClassName) {}
    void init() override;
    void update1(f32 dt) override;
    void activate() { machine_.post(8); } // vt+0x134, 0x10163D90 (argument unused)
    void deactivate() { machine_.post(7); } // vt+0x138, 0x10163DA0
    i32 trapState() const { return machine_.leaf(); }

protected:
    AI_Trap(const reflx::View& v, const char* className);
    virtual void idleEnter() {}
    virtual void armingEnter() {}
    virtual void armingUpdate(f32) {}
    virtual void armedEnter() {}
    virtual void armedUpdate(f32) {}
    virtual void triggeredEnter() {}
    virtual void triggeredUpdate(f32) {}
    bool activeAtInit_ = false; // +0x648
    StateMachine machine_; // +0x64C
    f32 dt_ = 0; // +0x650
};

// AI_MineTrap (0x10167CE0, hash 0x2B9BD7AF): a placed mine or an unarmed pickup, using the
// same AI_Trap machine. docs/gameplay/throwables.md, Mines.
class AI_MineTrap final : public AI_Trap {
public:
    static constexpr const char* kClassName = "rabbids::AI_MineTrap";
    explicit AI_MineTrap(const reflx::View& v);
    ~AI_MineTrap() override;
    void reset() override;
    void init() override;
    static void methodsRegister();
    void scriptActivate(); // 0x10166060
    f32 fuse() const { return fuse_; }
    u32 pafRecords() const;
    bool pickupEnabled() { return pickupCallback().enabled(); }
    bool playerSafe() const { return playerSafe_; }

protected:
    void refresh() override;
    void idleEnter() override;
    void armingEnter() override;
    void armingUpdate(f32) override { machine_.post(9); } // 0x101654D0
    void armedEnter() override;
    void armedUpdate(f32 dt) override;
    void triggeredEnter() override;
    void triggeredUpdate(f32 dt) override;

private:
    static void onPaf(ai::Model*, const DamageInfo&);
    bool moved(OBJ* candidate, bool initial); // 0x10166E10
    bool blocked(OBJ* candidate) const; // 0x10165B70
    void halo(bool on); // 0x10165340
    void haloDestroy(); // 0x10165EC0
    void beep(f32 dt); // 0x10166B20
    void explode(); // 0x10166380
    void sound(i32 item);

    u32 explosion_ = 0; // +0x658
    bool leaveZone_ = false; // +0x660
    f32 safeRadius_ = 0, haloDuration_ = 0, haloPeriod_ = 0; // +0x664..66C
    u32 curve_ = 0; // +0x670
    f32 beepNear_ = 0, beepMedium_ = 0, beepFar_ = 0; // +0x678..680
    f32 medium_ = 0, near_ = 0, far_ = 0; // +0x684..68C
    bool scriptActivation_ = false, paffed_ = false; // +0x690/691
    f32 fuse_ = 0, beepTimer_ = 0, haloTimer_ = 0; // +0x694..69C
    MDF* sound_ = nullptr; // +0x6A0
    MDF* zone_ = nullptr; // +0x6A8
    bool playerSafe_ = false; // +0x6AC
    struct Initial {
        Gear::Vec3 position;
        OBJRef* object;
    };

    std::vector<Initial> initial_; // +0x6B0
    OBJRef* halo_ = nullptr; // +0x6C0
    ScannerPickable* scanner_ = nullptr; // +0x6C4
    MDF* pafTarget_ = nullptr;
};

}  // namespace Rabbids
