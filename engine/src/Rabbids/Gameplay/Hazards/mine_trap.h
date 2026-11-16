#pragma once

#include "Rabbids/Gameplay/Hazards/trap.h"
#include "Rabbids/Weapons/DamageInfo.h"

namespace Rabbids {
class ScannerPickable;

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
} // namespace Rabbids
