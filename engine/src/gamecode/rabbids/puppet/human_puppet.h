#pragma once

#include "rabbids/puppet/puppet.h"

// rabbids::HumanPuppet (hash 0xFF9082F9, size 0x300, registration 0x10072FF0, constructor
// 0x10071860, vtable 0x10322870; base rabbids::Puppet): a survivor's body, the base of the
// first-person puppet (rabbids::HumanPuppetFPS) and the third-person one (rabbids::
// HumanPuppetThird). It reads its templates (m_SlavePuppetTemplate, m_BackpackTemplate,
// m_SyringeTemplate, m_HammerTemplate), copies them at its init (0x10072C50), keeps its other
// puppet (+0x2DC: its slave's, or the one SetupPuppets links, 0x100E47B0) and hands it what it
// gets (the actions, the target, the placement, the weapon). docs/player.md, Objects and frame
// order, The survivor's puppets.
namespace rabbids {

class PlayableActor;

class HumanPuppet : public Puppet {
public:
    // The reflected templates (the registration 0x10072FF0: +0x2B8, +0x2C0, +0x2C8, +0x2D0, object
    // references), from the instance's rabbids::HumanPuppet part
    void humanFieldsRead(const reflx::View& humanBase);
    // 0x10072C50's own part, after the base's init (0x10263C20): the object's control flag 0x40000
    // (active whatever the sectors); for a copy (OBJ_IsDuplicated): the slave puppet's template
    // copied at the object's position (OBJ_DuplicatePosSet, +0x2D8), applied and rendered right
    // after it (its apply and render ranks + 1), its puppet (0x10049530) the other one (+0x2DC),
    // of kind 2, given its other's stand-in (vt+0xDC(1)); then, in the campaign (the game flags'
    // bit 6 clear, [I] always), the backpack's (+0x2E0), the syringe's (+0x2E4) and the hammer's
    // (+0x2E8) copies (OBJ_Duplicate), the syringe and the hammer not rendered (their object's
    // vt+0x74(0)); +0x2EC / +0x2ED cleared, +0x2F0 −1. (The versus modes copy each only once.)
    void humanInit();

    // vt+0x84 (0x10071BF0): the object applied and rendered (or not), the syringe's copy rendered
    // only while shown (+0x2EC) and the puppet renders, when its render differs (its object's
    // vt+0x70 / +0x74), the other puppet's vt+0x84, and the outfit's head and accessory (the
    // Shape_Manager's 0x10278EB0)
    void controlSet(bool apply, bool render) override;
    // vt+0x94 (0x10072400): the puppet of a kind (0 this one; 1 first person, 2 third person):
    // this one when it's its kind (+0x288), else its other puppet's answer, none without one
    Puppet* puppetOfKind(int kind) override;
    // vt+0x98 (0x10072440): the other puppet (+0x2DC)
    HumanPuppet* other() const { return other_; }
    // vt+0x9C (0x100725C0): the other puppet: its object's reference kept (+0x2D8), its object
    // applied right after this one's (OBJ_ApplyRankSet), its puppet (0x10049530) the other one
    // (+0x2DC), told it's one (its vt+0xDC(1)); none: the reference let go, both cleared and
    // vt+0xDC(0)
    void otherSet(HumanPuppet* other);

    // The calls it hands on to its other puppet (each the base's first):
    // vt+0x128 (0x10072320 -> 0x10273710), vt+0x12C (0x10072350 -> 0x10273800)
    void playAction(i32 action, bool b1, bool b2, i32 flags) override;
    void stopAction(i32 action) override;
    // vt+0xD8 (0x10072BF0 -> 0x10275080)
    void place(const SteeringTarget& cmd) override;
    // vt+0x188 (0x10072C20 -> 0x10275AF0)
    void weaponSet(Weapon_Entity* weapon) override;
    // vt+0x110 (0x10072770): the target kept (+0x68, 0x15 words); with an other puppet, a copy of
    // it moved by the other's offset from this one's object (vt+0x18 each) handed to it
    void targetSet(const SteeringTarget& t) override;

    // vt+0x64 (0x10071CC0): the current action's animations crossed signals of `list` this frame
    // (ACT_CurNumSignalsGet > 0). [I] Its first test, the puppet's +0x2F4 against the AI manager's
    // +0x34, is taken as passing (neither is traced)
    bool signalNow(i64 list) const override;

    // vt+0x1B8 (0x10072380), vt+0x1BC (0x10072450), vt+0x1C0 (0x100723E0): the backpack's, the
    // syringe's and the hammer's copies (+0x2E0, +0x2E4, +0x2E8), none without
    zd_OBJ* backpackObject() const { return backpack_; }
    zd_OBJ* syringeObject() const { return syringe_; }
    zd_OBJ* hammerObject() const { return hammer_; }
    // vt+0x1A4 (0x10072490): the gait, 1 running (+0x2B0)
    int gait() const { return gait_; }

protected:
    // 0x10071D10 (vt+0x54 of the survivors' puppets; the first-person one's 0x10074860 runs it
    // first): the base's signals (0x10271420), then its own lists. Mirrored: 0x177D (6013, the
    // weapon's re-fire) and 4001 (the camera's death flag). [I] Not mirrored: 0x1772 and 0x3F5 (the
    // actor's +0xE4F and +0xE58), 0x3F4 (the weapon lowered, 0x100E5A40(−1)), and 0x177B / 0x1774
    // (the syringe shown and its action, 0x10072040)
    void humanSignals();
    // The actor it's the puppet of, as a playable one (vt+0xAC -> vt+0x12C), none for another
    PlayableActor* playableActor() const;

    int gait_ = 0;  // +0x2B0
    u32 slaveTemplate_ = 0;     // +0x2B8 m_SlavePuppetTemplate
    u32 backpackTemplate_ = 0;  // +0x2C0 m_BackpackTemplate (GPE_BackPack.obj)
    u32 syringeTemplate_ = 0;   // +0x2C8 m_SyringeTemplate
    u32 hammerTemplate_ = 0;    // +0x2D0 m_HammerTemplate
    zd_OBJ* slave_ = nullptr;       // +0x2D8: the other puppet's object
    HumanPuppet* other_ = nullptr;  // +0x2DC
    zd_OBJ* backpack_ = nullptr;    // +0x2E0
    zd_OBJ* syringe_ = nullptr;     // +0x2E4
    zd_OBJ* hammer_ = nullptr;      // +0x2E8
    bool syringeShown_ = false;     // +0x2EC (0x10072040)
    bool f2ED_ = false;             // +0x2ED
    i32 syringeLink_ = -1;          // +0x2F0: the syringe's table link

private:
    void autoRefireSignals();  // 0x10071D10's 0x177D part
    void cameraSignals();      // 0x10071D10's 4001 part
};

}  // namespace rabbids
