#pragma once

#include <vector>

#include "rabbids/puppet/puppet.h"

// rabbids::Weapon_Puppet (hash 0x2EFD4EEB, size 0x398, registration 0x1005F9B0, constructor
// 0x1005C650, vtable 0x103205D8; base rabbids::Puppet): a weapon's body, the object a weapon
// entity's m_aiPuppetObject names (the cricket bat's WPN_BaseballBat_Puppet_First.obj, the boots'
// WPN_BootsHM_Puppet.obj). It plays its own kit's actions (the bat's WEAPON_MELEE_01_BaseBallBat.ack:
// 0 Wait, 1 Shoot; the boots': 0 Wait, 1 Attack), which time a shot (rabbids/weapons/weapon_entity.h), and
// the player's puppet hangs it on a bone with a table link (Puppet::SetWeapon). The weapon's states
// play its actions (0 Wait, 1 Shoot, 3 Reload...), which pose its own skeleton, and its skinned
// visual draws with that skeleton (the fire-arms' slide, magazine, bolt). Mirrored: its init,
// its kind, its update's action request, and the double-barrelled shotgun's four shells for its
// special reload (weapon_puppet_cartridges.cpp); not its component parts (charger, cosmetic), the
// slave puppet or the alternate visual. Muzzle flashes, cartridge effects and idle effects
// are mirrored too. docs/gameplay/melee.md 2.3, firearms.md 6.7, 10.4, throwables.md.
namespace rabbids {

class Weapon_Puppet final : public Puppet {
public:
    static constexpr const char* kClassName = "rabbids::Weapon_Puppet";

    explicit Weapon_Puppet(const reflx::View& values);

    // vt+0x10 (0x10276570, the Puppet's)
    void zd_Reset() override { puppetReset(); }

    // vt+0x14 (0x1005F1C0): the Puppet's init (0x10275DC0), the first visual (+0x354, class 3),
    // action 0 set on the node at once (ACT_NodeActionSet with the flags +0x104), the skeleton
    // (+0x1FC); a copy's whose actor (+0xBC) is a weapon (class 0x43C9E1AA) of type 0xF: its shells
    // made (cartridges(2)). A copy's second visual (the crossbow's WPN_Crossbow_Puppet_First_MP,
    // the multiplayer skin) replaces the first (their render flags swapped, MDF_ControlRenderSet)
    // with +0x33C and the game flags' bit 6: [I] the flags are 0 (docs/deviations.md T18), so it
    // stays off, as its header (0x21, no render bit) loads it. [I] A copy's slave puppet
    // (m_SlavePuppetTemplate: none for the bat and the boots) and the AI modifier's callbacks on
    // events 1, 2, 0xE, 0xF (0x10010E20, 0x1005C470) aren't mirrored.
    void zd_Init() override;

    // vt+0x1C (0x10251910): vt+0x48 (nothing), vt+0x4C (0x10271390: the kit merge when asked, the
    // ground timer vt+0x160, the movement step vt+0x6C, the animation step vt+0x78 = the request
    // vt+0x134), vt+0x50 (nothing). [I] The movement step (0x102751C0: the object moved toward the
    // target) isn't run: the table link of the puppet that holds it places the object.
    void zd_Update(f32 dt) override;

    // vt+0xFC: [I] not traced; the object's sight
    core::Vec3 look() override { return sight(); }

    // vt+0x84 (0x1005CDA0): the weapon, its other puppet, idle effects and cartridges.
    void controlSet(bool apply, bool render) override;

    // vt+0x94 (0x1005E880): the puppet of a kind: itself for 0 or its own kind (+0x288), else its
    // other puppet's answer, none without one
    // +0x354: the first visual (class 3), 0 without one
    zd_MDF* visual() const { return visual_; }

    Puppet* puppetOfKind(int kind) override {
        if (kind == 0 || kind == kind_) return this;
        return other_ ? other_->puppetOfKind(kind) : nullptr;
    }

    // vt+0x98 (0x1005E8E0): the other puppet (+0x35C), the weapon's for its holder's other kind
    Weapon_Puppet* other() const { return other_; }

    // vt+0x9C (0x1005EB80): the other puppet: its object kept (+0x358), applied right after this
    // one's (OBJ_ApplyRankSet), its rabbids::Weapon_Puppet (0x1004EB30) the other (+0x35C); none:
    // both cleared
    void otherSet(Weapon_Puppet* other);

    // vt+0x150 (0x1005ECC0): Puppet::viewportSet's, and the other puppet the others (value ^ 0xF)
    void viewportSet(u32 value, u32 mask) override;

    // vt+0xA0 (0x1005EE50): the recorded sound's items (Puppet's), then `old`'s action taken over
    // (0x10272E80)
    void stateFrom(Puppet& old) override {
        Puppet::stateFrom(old);
        actionTakeOver(old);
    }

    // +0x330 m_Weapon_AttachType: −1, or the attach that replaces the weapon's (0x10053460)
    i32 attachType() const { return attachType_; }

    // +0x32C m_HaveLastShootAnimation: a clip's last round plays 6 LastShoot (the weapon's shooting
    // enter, 0x10055620; the Browning's puppet: 1)
    bool haveLastShootAnimation() const { return haveLastShootAnimation_; }

    // 0x1005EDB0 (a continuous gun's plays, the weapon's 0x10053020 / 0x100531C0): bank item `item`
    // of the kit of rank `kitRank` played into `list` straight through the sound helper's kit play
    // (0x1003A1C0, flags 0, bank 0) following this object, with the switch value set; unlike the
    // puppet's 0x10274DE0, no test of what the list still plays, no instance parameter 10, no
    // recorded item or follow mode. The instance (the weapon keeps it, +0x65C)
    i32 playSoundDirect(i32 item, zd_SoundInstanceList& list, i32 switchVariable, i32 switchValue, i32 kitRank) {
        return sounds_.playKit(list, kitRank, item, object, 0, switchVariable, switchValue, 0);
    }

    // 0x1005EDE0: the same following the object `at` (the weapon's 0x100531C0 in a door's bind)
    i32 playSoundDirectAt(i32 item, zd_SoundInstanceList& list, zd_OBJ* at, i32 switchVariable, i32 switchValue,
                          i32 kitRank) {
        return sounds_.playKit(list, kitRank, item, at, 0, switchVariable, switchValue, 0);
    }

    // 0x1005EFA0 / 0x1005D7C0 / 0x1005D8F0: the gun's flash and its loose casing particle.
    void muzzleFlash(u32 muzzleBone, i32 weaponType);
    void casingEject(u32 ejectBone, i32 weaponType);
    void casingStop();
    f32 casingDelay() const { return cartridgeDelay_; }  // +0x308

    // --- The double-barrelled shotgun's shells (weapon_puppet_cartridges.cpp; firearms.md 6.7) ---
    // Four copies of W02_Cartridge_DBS.obj (5AD069FC), each on a bone of its skeleton (W02_DBS.skn)
    // by a table link: the shells the special reload puts in, B_W02_DBS_CartridgeLeft (+0x36C) and
    // _CartridgeRight (+0x378), and the fired ones it takes out, _CartridgeLeFfx (+0x370) and
    // _CartridgeRightfx (+0x37C); +0x374 / +0x380 the left / right one to show when a reload begins.
    // 0x1005DA00: 0 one barrel's reload begins (the left and the right fired shells hidden, the
    // left fired one shown, the right one as +0x380; +0x374 set, +0x380 cleared), 1 both barrels'
    // (the fired ones hidden, the left and the right as +0x374 / +0x380, both cleared), 2 the shells
    // made where they're missing, 3 destroyed
    void cartridges(i32 mode);
    void idleEffectsCreate();     // 0x1005D080: m_VFX_Idle's offset objects
    void idleEffectsShow(bool on);  // 0x1005EF30

    // 0x1005D9A0: the four shells are there
    bool cartridgesMade() const;

    // 0x1005D370: the right shell (+0x378) rendered with `right`, the left one (+0x36C) with `left`
    void cartridgesShow(bool right, bool left);

    // 0x1005D3E0: +0x380 set, and +0x374 unless `rightOnly`
    void cartridgesShownSet(bool rightOnly) {
        rightShown_ = true;
        if (!rightOnly) leftShown_ = true;
    }

    // 0x1005D4C0: with VFX_Ejection_Right_Shotgun (+0x340), a copy at the right fired shell's bone,
    // and with `both` and VFX_Ejection_Left_Shotgun (+0x348) one at the left's: the empty shells
    // thrown out (none in the shotgun's data)
    void cartridgesEject(bool both);

    // 0x1005E5E0: each shell rendered or not (its object's vt+0x74)
    void cartridgesRender(bool render);

    // Tools: the shells' objects (+0x36C, +0x370, +0x378, +0x37C; null none) and +0x374, +0x380
    zd_OBJ* zd_Cartridge(int i) const;
    bool zd_LeftShown() const { return leftShown_; }
    bool zd_RightShown() const { return rightShown_; }

private:
    struct zd_IdleEffect {
        u32 objectTemplate = 0;
        core::Vec3 offset{};
        zd_OBJRef* instance = nullptr;
    };

    std::vector<zd_IdleEffect> idleEffects_;  // +0x320, Weapon_ObjectLink array (0x28 each)
    zd_OBJ* otherObject_ = nullptr;  // +0x358
    Weapon_Puppet* other_ = nullptr;  // +0x35C
    i32 attachType_ = -1;          // +0x330
    bool haveLastShootAnimation_ = false;  // +0x32C
    u32 muzzleFlashTemplate_ = 0;   // +0x314 m_VFX_MuzzleFlash
    u32 cartridgeVfxTemplate_ = 0;  // +0x30C m_Cartridge_VFX_Template
    f32 cartridgeDelay_ = 0;        // +0x308 m_Cartridge_DelayBeforeEjecting
    zd_OBJRef* ejectedCasing_ = nullptr;  // +0x368, last casing particle effect
    zd_MDF* visual_ = nullptr;     // +0x354: the first visual (class 3)
    u32 ejectRight_ = 0;           // +0x340 VFX_Ejection_Right_Shotgun (an object's key)
    u32 ejectLeft_ = 0;            // +0x348 VFX_Ejection_Left_Shotgun

    // The shells (references, null none): +0x36C left, +0x370 left fired, +0x378 right, +0x37C
    // right fired; their table links' serials (+0x384, +0x388, +0x38C, +0x390, −1 none)
    zd_OBJRef* cartridge_[4] = {};
    i64 cartridgeLink_[4] = {-1, -1, -1, -1};
    bool leftShown_ = true;        // +0x374
    bool rightShown_ = true;       // +0x380
};

}  // namespace rabbids
