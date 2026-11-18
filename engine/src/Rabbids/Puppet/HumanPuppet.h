#pragma once

#include "Rabbids/Puppet/Puppet.h"

// rabbids::HumanPuppet (hash 0xFF9082F9, size 0x300, registration 0x10072FF0, constructor
// 0x10071860, vtable 0x10322870; base rabbids::Puppet): a survivor's body, the base of the
// first-person puppet (rabbids::HumanPuppetFPS) and the third-person one (rabbids::
// HumanPuppetThird). It reads its templates (m_SlavePuppetTemplate, m_BackpackTemplate,
// m_SyringeTemplate, m_HammerTemplate), copies them at its init (0x10072C50), keeps its other
// puppet (+0x2DC: its slave's, or the one SetupPuppets links, 0x100E47B0) and hands it what it
// gets (the actions, the target, the placement, the weapon). docs/player.md, Objects and frame
// order, The survivor's puppets.
namespace Rabbids {

class HumanPuppetFPS;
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
    void playAction(i32 action, bool keepFollowing, bool flagsOutlast, i32 flags) override;
    void stopAction(i32 action) override;

    // vt+0x130 (0x10072300 -> 0x10273580)
    void actionsCancel() override {
        Puppet::actionsCancel();
        if (other_) other_->actionsCancel();
    }

    // vt+0xD8 (0x10072BF0 -> 0x10275080)
    void place(const SteeringTarget& command) override;

    // vt+0x188 (0x10072C20 -> 0x10275AF0)
    void weaponSet(Weapon_Entity* weapon) override;

    // vt+0x150 (0x100726C0): the views it shows in (Puppet::viewportSet's +0x230), its syringe's
    // copy (vt+0x1BC) the same, and its other puppet the others (vt+0x150(value ^ 0xF, mask))
    void viewportSet(u32 value, u32 mask) override;

    // vt+0xA0 (0x10072850; the third person's 0x1007F260 then clears its aiming blend): what it
    // takes over from `old`, the actor's puppet it replaces (SetupPuppets 0x100E47B0): the recorded
    // sound's items; its kit merge (vt+0x194); the look, its up and the pitch (vt+0x108); the view
    // mode (vt+0x1C8 with no time); `old`'s effects stopped (vt+0x1C4); the syringe's state
    // (+0x2ED); the target (vt+0x110); the gait (vt+0x1A0); the soft collision's excluded bits
    // (+0x10); `old`'s hammer hidden and unlinked (+0x2F8); the DYN's speed, traction and friction;
    // its uncollidables forgotten (0x102725E0); the steering (0x1027E610) and its control bits' low
    // byte; the category (vt+0x120); its action stopped (vt+0x12C) and `old`'s taken over
    // (0x10272E80); `old`'s action cancelled (vt+0x130); +0x2F4 the AI manager's update count
    // (DAT_1038D7B4 +0x34), which keeps the signals its kit last crossed out of signalNow for the
    // rest of that update
    void stateFrom(Puppet& oldPuppet) override;

    // vt+0x110 (0x10072770): the target kept (+0x68, 0x15 words); with an other puppet, a copy of
    // it moved by the other's offset from this one's object (vt+0x18 each) handed to it
    void targetSet(const SteeringTarget& target) override;

    // vt+0x64 (0x10071CC0): the current action's animations crossed signals of `list` this frame
    // (ACT_CurNumSignalsGet > 0); none in the AI manager's update that this puppet took over in
    // (+0x2F4 == DAT_1038D7B4 +0x34: stateFrom's stamp). A puppet that was off kept the signals
    // its kit had when it was switched off (a loot's end's 9001, the camera's way back to the first
    // person), which its first update with the new action hasn't run yet
    bool signalNow(i64 list) const override;

    // vt+0x1B8 (0x10072380), vt+0x1BC (0x10072450), vt+0x1C0 (0x100723E0): the backpack's, the
    // syringe's and the hammer's copies (+0x2E0, +0x2E4, +0x2E8), none without
    OBJ* backpackObject() const { return backpack_; }
    OBJ* syringeObject() const { return syringe_; }
    void syringeHoldSet(bool hold);  // 0x100724C0: keep the prop when its visibility signal ends
    OBJ* hammerObject() const { return hammer_; }

    // The actor it's the puppet of, as a playable one (vt+0xAC -> vt+0x12C), none for another
    PlayableActor* playableActor() const;

    // vt+0x1A4 (0x10072490): the gait, 1 running (+0x2B0)
    int gait() const { return gait_; }

    // --- The slots each survivor puppet fills its own way, which the actor and its behaviours call
    // on the actor's puppet (+0xBC), the first-person one or, swapped in, the third-person one
    // (HumanPuppetFPS's vtable 0x10322AF8, HumanPuppetThird's 0x103233F8) ---
    // vt+0xA4: the steering's maximum speed
    virtual f32 maxSpeed() const = 0;

    // vt+0xBC / +0xC0: the steering's acceleration scale
    virtual void accelScaleSet(f32 scale) = 0;
    virtual f32 accelScale() const = 0;

    // vt+0xC4 (0x1007F240, both persons'): the steering's scale (+0x51C), which its maximum speed
    // is multiplied by (the U-turn's behaviour 0x2F sets 5 and puts 1 back)
    void steeringScaleSet(f32 scale) { steeringMutable().scale = scale; }

    // vt+0xCC: the first person's sets the steering's yaw and pitch rates (0x1007A7F0 -> the
    // steering's vt+0, 0x1027E550); the third person's does nothing (0x10272340)
    virtual void steeringRatesSet(f32 yawRate, f32 pitchRate) {
        (void)yawRate;
        (void)pitchRate;
    }

    // vt+0xD4: the steering
    virtual Steering& steeringMutable() = 0;

    // vt+0xF4: the head's matrix as the frame cached it (the first person's CamProp1, +0x6D8; the
    // third person's Head, +0x668)
    virtual const Gear::Mat4& headFrameCached() const = 0;

    // vt+0x100 / +0x104: the look's up and the pitch (the look is vt+0xFC)
    virtual Gear::Vec3 lookUp() = 0;
    virtual f32 pitch() const = 0;

    // vt+0x108: the look, its up and the pitch set as they are
    virtual void lookSet(Gear::Vec3 look, Gear::Vec3 upVector, f32 pitch) = 0;

    // vt+0x138: adjust an interaction target by its action's approach offset.
    virtual void interactionFrameAdjust(Gear::Mat4& frame, i32 action) const = 0;

    // vt+0x15C: the camera's frame (the first person's CamProp1, the third person's CamBox)
    virtual Gear::Mat4 headFrame() const = 0;

    // vt+0x168 / +0x16C / +0x170 / +0x174: the crouch's requests and the headroom test, the first
    // person's (the third person's do nothing, 0x101FFEF0, and answer false, 0x1000B910)
    virtual void requestCrouch() {}
    virtual void requestStand() {}
    virtual void standTestRequest() {}
    virtual bool canStand() const { return false; }

    // vt+0x184: a shot fired, the first person's recoil (the third person's: nothing)
    virtual void shotFeedbackSet() {}

    // vt+0x1C4: the effects of its FX items stopped (the third person's 0x1007EB30; the first
    // person's nothing, 0x101FFEF0)
    virtual void humanEffectsReset() {}

    // vt+0x1A0: the gait (+0x2B0), 1 running (the steering's +0x20E, the puppet's +0x512)
    virtual void setGait(int gait) = 0;

    // vt+0x1C8 / +0x1CC: the view mode (2 while an interaction's action has signal list 1009)
    virtual void viewModeSet(i32 mode, f32 time) = 0;
    virtual i32 viewMode() const = 0;

    // The tools' spawn (PlayerManager::spawn, standing in for 0x1025C850's placement): the object's
    // matrix (feet; X right, Y the sight, Z up), placed rather than moved (OBJ_PosSetCut)
    virtual void setMatrix(const Gear::Mat4& matrix);

    // The viewer's teleport: the DYN stopped
    void stopDyn();

    // vt+0x94 (0x10072400) as the first-person puppet it gives (this one or its other), none
    // for another kind's: for kind 1, the first person's. (Kind 0 is the actor's puppet in either
    // person, the third person's while it's swapped in: puppetOfKind(0).)
    const HumanPuppetFPS* puppetOfType(int kind) const;

    // The steering's control bits (+0x1AC; bit 2 the ladder's: no DYN, the object moved by the
    // velocity), through the steering (vt+0xD4)
    void steeringControlSet(u32 set, u32 clear) {
        Steering& steering = steeringMutable();
        steering.controlBits = (steering.controlBits | set) & ~clear;
    }

    // vt+0xDC (0x10072530, whose first act on the puppet's DYN, MDF_ControlApplySet(+0x1F8, !on) from
    // 0x10274B80, is undone by its last, which puts back the apply the DYN had: no net change): the steering
    // unbound (3D, without the DYN) or bound again. 0x100EC380 calls it every frame with the Fly cheat's
    // state; the slave puppet's (0x100725C0) is the split screen's
    void unboundSet(bool isUnbound) { steeringMutable().unboundSet(isUnbound); }
    bool unbound() { return steeringMutable().unbound(); }

    // vt+0xD4 -> the steering's +0x23D: this frame, no ground snap nor gravity
    void steeringNoGravityFrame() { steeringMutable().noGravityFrame = true; }

protected:
    // Shared maths of 0x10076000 / 0x1007EBA0; the subclasses supply their loot action.
    void interactionFrameAdjust(Gear::Mat4& frame, i32 action, i32 lootAction) const;

    // 0x10071D10 (vt+0x54 of the survivors' puppets; the first-person one's 0x10074860 runs it
    // first): the base's signals (0x10271420), then its own lists, among them 0x1772 (the actor's
    // +0xE4F) and 0x3F5 (+0xE58).
    void humanSignals();

    // +0x2F4's value before any takeover: −1, which no update count of the AI manager reaches
    static constexpr u32 kNeverTakenOver = 0xFFFFFFFFu;

    int gait_ = 0;                      // +0x2B0
    u32 m_SlavePuppetTemplate = 0;      // +0x2B8 m_SlavePuppetTemplate
    u32 m_BackpackTemplate = 0;         // +0x2C0 m_BackpackTemplate (GPE_BackPack.obj)
    u32 m_SyringeTemplate = 0;          // +0x2C8 m_SyringeTemplate
    u32 m_HammerTemplate = 0;           // +0x2D0 m_HammerTemplate
    OBJ* slave_ = nullptr;              // +0x2D8: the other puppet's object
    HumanPuppet* other_ = nullptr;      // +0x2DC
    OBJ* backpack_ = nullptr;           // +0x2E0
    OBJ* syringe_ = nullptr;            // +0x2E4
    OBJ* hammer_ = nullptr;             // +0x2E8
    bool syringeShown_ = false;         // +0x2EC (0x10072040)
    bool keepSyringeShown_ = false;     // +0x2ED
    i32 syringeLink_ = -1;              // +0x2F0: the syringe's table link
    u32 takenOver_ = kNeverTakenOver;   // +0x2F4: the AI manager's update count at stateFrom (−1 at first)
    i32 hammerLink_ = -1;               // +0x2F8: the hammer's table link (the third person's)

    // 0x102722D0(+0x2F8): the hammer's link undone when the table has it (TBL_LinkExists,
    // TBL_LinkDestroy), −1
    void hammerUnlink();

private:
    void autoRefireSignals();  // 0x10071D10's 0x177D part
    void syringeSignals();
    void syringeSet(bool show, i32 action);  // 0x10072040
    void cameraSignals();      // 0x10071D10's 4001 part
};

}  // namespace Rabbids
