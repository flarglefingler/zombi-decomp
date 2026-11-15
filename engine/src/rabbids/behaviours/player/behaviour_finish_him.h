#pragma once

#include "abi/ai_model.h"
#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x53 (vtable 0x1031AC84, 0x18 bytes, made by 0x100D87F0: the actor's table slot or this
// class; prio 5, channels 0x13, blocked 0x32; zd_: the class's name isn't known): the player's
// finishing blow on a zombie that's down, which the zombie's m_finishHimCallback (template type 6)
// starts through StartInteraction (0x100E0190). Its generic action 0x1000003 (the melee kit's 32
// FinishHim) plays while the body is pulled, every frame, so that its SnapBox1 bone (at the
// action's current time) meets the zombie's head (projected onto the zombie's ground), the move
// stopped by the DYN's spheres' sweeps; the head smashed past a third of the action when the
// zombie doesn't play its own. Its end ends the template's use, which kills the zombie.
// docs/gameplay/melee.md 6.
namespace rabbids {

class InteractiveTemplate;

class zd_BehaviourFinishHim final : public zd_Behaviour {
public:
    i32 id() const override { return 0x53; }  // 0x1000E360

    // 0x100E2770: the template (+0xC), its object's reference (+8, OBJ_ObjRefGet), the view mode
    // off (+0x14); none without a template
    void templateSet(InteractiveTemplate* t);

    // 0x100F7A40: with the template's object there (SCR_ObjRefResolve): interactions allowed by the
    // template's m_CanUseInteractiveTemp (+0xF60), the view mode 2 (vt+0x1C8, 0.2 s), the template
    // used (vt+0xC8), its generic action played (0x1025BF90), the soft collision's excluded bits 6,
    // the actor following the puppet (+0x1A4 = 2)
    void enter(bool resumed) override;

    // 0x100FF360
    i32 update(f32 dt, bool abort) override;

    // 0x100F96D0: the actor's follow off, the template's use over (vt+0xCC, with the abort; the
    // zombie's end delegate kills it), interactions allowed, the view mode back, the soft
    // collision's excluded bits 6 cleared
    void exit(bool aborted) override;

private:
    zd_OBJRef* objectRef_ = nullptr;           // +8
    InteractiveTemplate* template_ = nullptr;  // +0xC
    i32 generic_ = -1;                         // +0x10
    bool viewMode_ = false;                    // +0x14
};

}  // namespace rabbids
