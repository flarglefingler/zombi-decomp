#include "rabbids/behaviours/player/behaviour_scanner.h"

#include <cmath>

#include "rabbids/camera/cam_playable_actor_camera.h"
#include "rabbids/class_registration.h"
#include "rabbids/drc/app_aim.h"
#include "rabbids/entity/entity_command.h"
#include "rabbids/flow/cheat_gate.h"
#include "rabbids/interfaces.h"
#include "rabbids/matrix.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/puppet/human_puppet.h"

namespace rabbids {

namespace {

// The puppet's actions (the first-person kit's: 350 Scanner_TakeOut, 351 Scanner_Loop, 354 / 355
// Scanner_TurnLeft / Right, 356 / 357 their _2)
constexpr i32 kTakeOut = 0x15E, kLoop = 0x15F, kScary = 0x161, kTurnLeft = 0x162, kTurnRight = 0x163,
              kTurnLeft2 = 0x164, kTurnRight2 = 0x165;

constexpr core::Vec3 kUp{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8

APPAim* scanner() {
    DRCManager* drc = DRCManager::instance();
    return drc ? dynamic_cast<APPAim*>(drc->applicationAt(DRCManager::kAim)) : nullptr;  // 0x1002FC80(0x12)
}

}  // namespace

std::unique_ptr<zd_Behaviour> zd_BehaviourScannerMake() { return std::make_unique<zd_BehaviourScanner>(); }

void zd_BehaviourScanner::modelUnlink() {
    // (+0xC, its puppet's object +0x10 resolved and that object's puppet, 0x10140E70)
    if (link_ == -1) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* o = linked_ ? ai.SCR_ObjRefResolve(linked_) : nullptr;
    Puppet* p = o ? instanceOf<Puppet>(o) : nullptr;

    if (!p) return;

    // 0x102722D0: the link undone when it exists (TBL_LinkExists, TBL_LinkDestroy), −1
    if (zd_MDF* table = p->table(); table && ai.TBL_LinkExists(table, link_) != 0) ai.TBL_LinkDestroy(table, link_);
    link_ = -1;
    if (APPAim* s = scanner())
        if (zd_OBJ* model = s->scannerObject()) model->zd_ControlRenderSet(false);
}

bool zd_BehaviourScanner::keyHeld(const PlayableActor& a) {
    // 0x100E2350
    const PlayerManager* in = a.manager();

    // The Fly cheat's combination (LB and RB, action 1) answers "not held" first (0x100DD180, 0x101242A0)
    if (zd_CheatFlyHeld(in)) return false;
    const HumanPuppet* p = a.puppet();
    if (!p || !p->onGround()) return false;  // (vt+0xCC)

    return in && in->held(action::Scanner);
}

void zd_BehaviourScanner::enter(bool resumed) {
    // 0x100F8050
    if (resumed) {
        state_ = 3;
        timer_ = 0.0f;
        return;
    }

    link_ = -1;
    linked_ = nullptr;
    PlayableActor& a = *actor_;
    a.lowerWeapon(1.0f);         // 0x100E5A40(1)
    a.scannerRaisedSet(true);    // +0xCAE
    if (HumanPuppet* p = a.puppet())
        if (Puppet* k = p->puppetOfKind(1)) k->categorySet(5);  // (+0xBC vt+0x94(1), vt+0x120(5))
    a.setGait(2);                // 0x100E0780(2)
    aim_ = owner_->object->zd_SightGet();  // (the object's vt+0x2C)
    a.interactionsAllow(false);  // +0xF60
    a.weaponFlagsSet(2);         // +0xDE8 |= 2, the prompt (0x100E6330)
    state_ = 0;
    timer_ = 0.0f;
}

i32 zd_BehaviourScanner::update(f32 dt, bool abort) {
    // 0x10102830
#pragma clang fp contract(off)
    PlayableActor& a = *actor_;
    HumanPuppet* puppet = a.puppet();  // +0xBC
    const CAM_PlayableActorCamera* cam = a.camera();
    DRCManager* drc = DRCManager::instance();
    i32 result = kRunning;

    // The camera's blend (+0xBC4's +0x38) over: the scanner may be let down
    const bool camSettled = !cam || cam->blend() == 0.0f;
    switch (state_) {
        case 0:
            // The weapon down (0x100E6D30): released with the camera settled, done; else the
            // scanner opened (0x102ACAF0) and the pad raised (350, 0x1025BF60(350, 0, 1)), state 1
            if (!a.loweredOrNone()) break;
            if ((!a.scannerRaised() || !keyHeld(a)) && camSettled) {
                result = kDone;
                break;
            }

            if (drc) drc->scannerOpen();
            if (puppet) puppet->playAction(kTakeOut, false, true, 0);
            state_ = 1;
            break;
        case 1: {
            // Once, with the third-person puppet (+0xBC's vt+0x94(2)): the scanner's model
            // (m_scannerObject, GPE_DRC.obj) linked to its table on the bone 0x9820BF06 at no offset
            // (0x10272150: TBL_LinkCreate, TBL_LinkOffsetSet with the identity, DAT_1035C090), the
            // puppet's object kept (+0x10, OBJ_ObjRefGet) and the model rendered (vt+0x74(1))
            if (link_ == -1)
                if (Puppet* third = puppet ? puppet->puppetOfKind(2) : nullptr)
                    if (APPAim* s = scanner()) {
                        zd_OBJ* model = s->scannerObject();
                        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
                        if (zd_MDF* table = third->table()) {
                            link_ = i32(ai.TBL_LinkCreate(table, i64(0x9820BF06u), model));
                            const core::Mat4 identity;
                            ai.TBL_LinkOffsetSet(table, link_, &identity);
                        }

                        linked_ = third->object ? ai.OBJ_ObjRefGet(third->object) : nullptr;
                        if (model) model->zd_ControlRenderSet(true);
                    }

            // The scanner's sight (0x101D7F00: its view's +0x1FC) kept (+0x14)
            if (APPAim* s = scanner(); s && s->object) aim_ = s->object->zd_SightGet();
            Puppet* first = puppet ? puppet->puppetOfKind(0) : nullptr;  // (+0xBC vt+0x94(0))
            const core::Vec3 sight =
                first && first->object ? first->object->zd_SightGet() : owner_->object->zd_SightGet();

            if ((!a.scannerRaised() || !keyHeld(a)) && camSettled) {
                // Released: state 2
                timer_ = 0.0f;
                state_ = 2;
            } else {
                // The pad's turns toward the scanner's sight: the loop's blend within 1.3 rad (its
                // weights, vt+0x13C), else 354 / 355; after the take-out, the loop; a turn over (or past 0.95 of it and still
                // more than 1 rad off): the loop, or 356 / 357
                const i32 cur = puppet ? puppet->actions().action() : -1;  // (+0xE8)
                const f32 angle = signedAngle({sight.x, sight.y, 0.0f}, {aim_.x, aim_.y, 0.0f}, kUp);  // 0x10300540
                switch (cur) {
                    case kLoop:
                        if (1.3f < angle) {
                            puppet->playAction(kTurnLeft, false, true, 0);
                        } else if (angle < -1.3f) {
                            puppet->playAction(kTurnRight, false, true, 0);
                        } else if (Puppet* f = puppet->puppetOfKind(0)) {
                            // 0x10102830: within 1.3 rad the loop's tree variables (vt+0x13C on the
                            // first person, action 351) lean to the side the scanner's sight is on:
                            // 0 and 1 for a turn to the left (angle / 1.3, 1 - that), 1 and 2 for the
                            // right (1 - |angle| / 1.3, |angle| / 1.3), then 3..7 fixed. A kit action
                            // without that tree takes none of them (Puppet::actionVariableSet)
                            const f32 lean = std::fabs(angle) * 0.7692308f;  // DAT 1 / 1.3
                            f32 right = 0.0f;
                            if (0.0f <= angle) {
                                f->actionVariableSet(kLoop, 0, lean);
                                f->actionVariableSet(kLoop, 1, 1.0f - lean);
                            } else {
                                right = lean;
                                f->actionVariableSet(kLoop, 0, 0.0f);
                                f->actionVariableSet(kLoop, 1, 1.0f - right);
                            }

                            f->actionVariableSet(kLoop, 2, right);
                            f->actionVariableSet(kLoop, 3, 0.0f);
                            f->actionVariableSet(kLoop, 4, 1.0f);
                            f->actionVariableSet(kLoop, 5, 0.0f);
                            f->actionVariableSet(kLoop, 6, 1.0f);
                            f->actionVariableSet(kLoop, 7, 0.0f);
                        }

                        break;
                    case kScary:
                        break;
                    case kTurnLeft:
                    case kTurnRight:
                    case kTurnLeft2:
                    case kTurnRight2:
                        if (puppet->actions().zd_NotPlaying(cur)) {  // 0x1025BE80
                            puppet->playAction(kLoop, false, false, 0);
                        } else if (Puppet* f = puppet->puppetOfKind(0); f && 0.95f < f->actions().nodeRatio(cur)) {
                            const f32 again = signedAngle({sight.x, sight.y, 0.0f}, {aim_.x, aim_.y, 0.0f}, kUp);
                            if (1.0f < again)
                                puppet->playAction(kTurnLeft2, false, true, 0);
                            else if (again < -1.0f)
                                puppet->playAction(kTurnRight2, false, true, 0);
                        }

                        break;
                    default:
                        if (puppet && !puppet->actions().pending(kTakeOut) && puppet->actions().zd_NotPlaying(kTakeOut))
                            puppet->playAction(kLoop, false, false, 0);  // 0x1025BEC0, 0x1025BE80
                        break;
                }
            }

            // The command: the body's sight kept, the look along the scanner's (0x1000CBA0, 0x1025A4C0
            // twice, 0x1025B880)
            zd_EntityCommand c;
            c.sight.direction(sight);
            c.look.direction(aim_);
            a.commandSubmit(c);

            break;
        }
        case 2: {
            // Released: within 0.3 s the key again (with the scanner raised): back to the take-out at
            // what the take-in left (0x10273260, 0x10273610), state 1; past it the camera's first
            // person (0x101935F0(0)), state 3
            timer_ = dt + timer_;
            if (timer_ <= 0.3f) {
                if (a.scannerRaised() && keyHeld(a)) {
                    Puppet* f = puppet ? puppet->puppetOfKind(0) : nullptr;
                    const f32 r = f ? f->actions().nodeRatio(-1) : 0.0f;
                    if (puppet) puppet->playAction(kTakeOut, false, true, 0);
                    if (f) f->actions().ratioSet(1.0f - r);
                    state_ = 1;
                    timer_ = 0.0f;
                }
            } else {
                if (CAM_PlayableActorCamera* c = a.camera()) c->firstPersonRequest(false);
                state_ = 3;
            }

            break;
        }
        case 3: {
            // Lowered: the scanner's model unlinked from the puppet it was linked to (+0x10 resolved,
            // its AI 0x10140E70; 0x102722D0) and hidden (vt+0x74(0)); the body turned to the scanner's
            // horizontal sight (0x1025C8C0 with it, look and cut) and the command along it (exact); done
            modelUnlink();
            core::Vec3 h{aim_.x, aim_.y, 0.0f};
            if (1e-07f < std::fabs(h.x) || 1e-07f < std::fabs(h.y)) {
                const f32 inv = 1.0f / std::sqrt(h.x * h.x + h.y * h.y);
                h = {h.x * inv, h.y * inv, inv * 0.0f};
                a.placeAt(owner_->object->zd_PosGet(), h, core::Vec3{0.0f, 0.0f, 1.0f}, false, false, true, true);
                zd_EntityCommand c;
                c.sight.direction(h);
                c.sight.exact = true;
                c.look.direction(aim_);
                a.commandSubmit(c);
            }

            result = kDone;
            break;
        }
        default:
            break;
    }

    // Aborted, or the pad jammed (the DRC manager's +0x660): 3
    if (abort || (drc && drc->jammed())) result = kAborted;
    return result;
}

void zd_BehaviourScanner::exit(bool) {
    // 0x100F9FB0
    PlayableActor& a = *actor_;
    if (DRCManager* drc = DRCManager::instance()) drc->scannerClose();  // 0x102ACDC0
    a.scannerRaisedSet(false);  // +0xCAE
    a.weaponFlagsClear(2);      // +0xDE8's 2 (0x100E6330)
    a.interactionsAllow(true);  // +0xF60
    if (HumanPuppet* p = a.puppet()) {
        // The puppets of kinds 1 and 2 back to category 0 from 5 (0x102720B0, vt+0x120)
        for (int kind : {1, 2})
            if (Puppet* k = p->puppetOfKind(kind); k && k->category(5)) k->categorySet(0);
        if (p->gait() == 2) a.setGait(0);  // (vt+0x90 -> vt+0x1A4; 0x100E0780(0))
    }

    // The scanner's model unlinked (0x102722D0) and its render off (m_scannerObject vt+0x74(0))
    modelUnlink();
    a.raiseWeapon(true);  // 0x100E5870(1)
    if (CAM_PlayableActorCamera* c = a.camera()) c->firstPersonRequest(false);  // 0x101935F0(0)
}

}  // namespace rabbids
