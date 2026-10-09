#include "rabbids/gpe/door_blocker.h"

#include <algorithm>

#include "rabbids/class_registration.h"
#include "rabbids/dialog/dialog_manager.h"
#include "rabbids/flow/flow_log.h"
#include "rabbids/gpe/door.h"
#include "rabbids/interfaces.h"
#include "rabbids/matrix.h"
#include "rabbids/tuning.h"

namespace rabbids {

DoorBlocker::DoorBlocker(const reflx::View& values) {
    // 0x1016BDC0 with the reflected fields (0x1016E730)
    Tuning t(values, "rabbids::DoorBlocker");
    enable_ = t.i("m_IsEnable");
    on_ = t.b("m_IsOn");
    lockType_ = t.i("m_LockType");
    inventoryItem_ = t.i("m_InventoryItem");
    useOneTime_ = t.b("m_UseOneTime");
    commodeSide_ = t.i("m_CommodeSide");
    commodeDistance_ = t.f("m_CommodeDistance");
    synchroOffset_ = t.f("m_CommodeSynchroOffset");
    digicodeUnlockNumber_ = t.i("m_Digicode_UnlockNumber");
    // m_Visual (rabbids::DoorBlocker::BlockerStruct), stored as a one-element array
    reflx::View visual = values.structField("m_Visual");
    if (!visual.valid() && values.arraySize("m_Visual") > 0) visual = values.element("m_Visual", 0);
    blockerKey_ = visual.keyField("m_Blocker").value_or(0);
    visualPosition_ = visual.vec3Field("m_Position").value_or(core::Vec3{});
    destroyedKey_ = visual.keyField("m_DestroyedBlocker").value_or(0);
    callback_ = std::make_unique<InteractiveCallback>(values.structField("m_LockUnlockCallback"));
    textLock_ = StringStruct(values, "m_Text_Lock");
    textUnlock_ = StringStruct(values, "m_Text_Unlock");
    prepperHackTrigTest_ = ai::Trigger(values.structField("m_PrepperHack_trigTest"));
    prepperHackDialogInit_ = t.i("m_PrepperHack_dialogInit");
    prepperHackDialogEnd_ = t.i("m_PrepperHack_dialogEnd");
}

void DoorBlocker::init(zd_MDF* owner) {
    // 0x1016E250
    prepperHackTrigTest_.bind(owner);
    InteractiveCallback& cb = *callback_;
    // The callback on the door's object: its AI modifier none (+0x128), its object and initial
    // frame the door's (0x1015E270), its reset (vt+0x10); the begin and activation delegates
    // (+0x290 0x1016D660, +0x2A0 0x1016D960). [I] The activation (0x1016D960: the user kept, the
    // types' uses) isn't hooked: the commode's push never calls it (behaviour 0x4C ends the use
    // itself), and the other types' callbacks aren't updated (stage 4).
    cb.objectSet(door_, nullptr);
    cb.zd_Reset();
    cb.beginCheckSet([this](zd_Player* p) { return beginCheck(p); });
    initialOn_ = on_;  // +0x3E6
    tries_ = 0;        // +0x444
    cb.textSet(on_ ? textUnlock_ : textLock_);  // 0x10098A10
    succeeded_ = false;  // +0x3D5
    used_ = false;       // +0x3E0 (u16, with +0x3E1)
    f3E3_ = false;       // +0x3E3 (u16 0x100: +0x3E4 set)
    placePending_ = true;
    usedOnce_ = false;  // +0x3E5
    onPosition_ = offPosition_ = core::Vec3{};
    restoredMoved_ = false;
    animToPlay_ = cb.genericAction();  // vt+0xB0
    // ([I] types 4 and 6: the barricade's planks hidden, its m_Position's offsets and its camera
    // (+0x150, +0x174), the bar's; not mirrored, stage 4)
    hackWait_ = -1.0f;               // +0x438
    hackArmed_ = hackDone_ = false;  // +0x43C (u16)
}

bool DoorBlocker::active() const {
    // 0x1016CFE0
    if (lockType_ == 0) return false;
    if (lockType_ == 5) return enable_ != 0 && !restoredMoved_;
    return enable_ != 0;
}

bool DoorBlocker::saveUnlocked() const {
    // 0x1016DE20: the saved bit is derived from the blocker type and its current state.
    if (lockType_ != 5) return lockType_ == 0 || enable_ == 0 || !on_;
    if ((enable_ == 0 || restoredMoved_) && !restoredMoved_) return false;
    return initialOn_ != on_;
}

void DoorBlocker::saveUnlockedRestore(bool unlocked) {
    // 0x1016D600: zero is a no-op; one releases a blocker, with the commode's moved state.
    if (!unlocked) return;
    if (lockType_ != 4) {
        if (lockType_ == 5) {
            enable_ = 1;
            onSet(!initialOn_);
            restoredMoved_ = !initialOn_;
            return;
        }
        enable_ = 0;
    }
    onSet(false);
}

zd_OBJ* DoorBlocker::blocker() const {
    // (the reference resolved once, as the engine resolves it at load in the original)
    if (!blockerResolved_) {
        blocker_ = blockerKey_ ? g_ai_EngineInterface->zd_LevelObjectGet(blockerKey_) : nullptr;
        blockerResolved_ = true;
    }
    return blocker_;
}

zd_OBJ* DoorBlocker::destroyedBlocker() const {
    if (!destroyedResolved_) {
        destroyed_ = destroyedKey_ ? g_ai_EngineInterface->zd_LevelObjectGet(destroyedKey_) : nullptr;
        destroyedResolved_ = true;
    }
    return destroyed_;
}

Door* DoorBlocker::door() const { return door_ ? instanceOf<Door>(door_) : nullptr; }

void DoorBlocker::visualOff() {
    // 0x1016D5A0
    if (zd_OBJ* b = blocker()) {
        g_AIFunctionTable->OBJ_ControlApplySet(b, 0);
        g_AIFunctionTable->OBJ_ControlRenderSet(b, 0);
    }
}

void DoorBlocker::onSet(bool on) {
    // 0x1016DE80 ([I] the trigger lists trig_exec_lock (+0x3B4) and trig_exec_unlock (+0x3C4),
    // run through 0x102FE8D0, aren't: the trigger system isn't there)
    if (on_ != on) {
        if (!on_) {
            callback_->textSet(textUnlock_);  // switched on: m_Text_Unlock, trig_exec_lock
        } else {
            usedOnce_ = true;               // +0x3E5
            callback_->textSet(textLock_);  // switched off: m_Text_Lock, trig_exec_unlock
        }
    }
    on_ = on;
    placePending_ = true;  // +0x3E4
}

bool DoorBlocker::beginCheck(zd_Player*) {
    // 0x1016D660: +0x444 = 2; a commode (and every type but 3, 4 and 9) may always be used
    tries_ = 2;
    return true;
}

void DoorBlocker::barricadeShow() {
    // 0x1016CE60
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* b = blocker();
    if (!b) return;
    ai.OBJ_ControlApplySet(b, 1);
    ai.OBJ_ControlRenderSet(b, 1);
    for (i64 i = 0; i < 4; i++)
        if (zd_MDF* m = ai.OBJ_MDFGet(b, 3, i)) ai.MDF_ControlRenderSet(m, i == 1 ? 1 : 0);
}

void DoorBlocker::useEnd(bool succeeded) {
    // 0x1016E110
    if (!succeeded) return;
    onSet(!on_);  // 0x1016DE80
    switch (lockType_) {
    case 3: case 7: case 8: case 9: case 10: {
        Door* d = door_ ? instanceOf<Door>(door_) : nullptr;  // 0x100A6800 on +0x3D8
        if (!d) return;
        d->padlocksSet(on_);  // 0x1016E020
        if (!on_) {
            d->lockOpen(user_);  // 0x10156000(+0x3DC, 0, 1, 0)
            user_ = nullptr;
        }
        if (lockType_ == 7 || lockType_ == 9) d->locksOff();  // 0x10155F40
        return;
    }
    case 4:
        if (Door* d = door_ ? instanceOf<Door>(door_) : nullptr) d->barricadesSet(on_);  // 0x1016DF50
        return;
    default:
        return;
    }
}

void DoorBlocker::update(f32 dt) {
    // 0x1016C0C0 (vt+0x48), a commode's parts and, at its end, a hack's wait
    if (lockType_ == 10) hackUpdate(dt);
    if (lockType_ != 5) return;
    tries_ = tries_ < 2 ? 0 : tries_ - 1;
    callback_->update(dt);  // cb vt+0x48 (0x1015D790)
    if (placePending_ && enable_ == 1) {
        placePending_ = false;
        commodePlace();
    }
    // (+0x3E0, a DRC app's: not set here. The DRC manager's apps 0xE and 0x10 (0x102AABF0) aren't
    // there: none is running.)
    if (callback_->inUse() || !used_) return;  // 0x10161CB0: +0xA0
    useEnd(succeeded_);  // 0x1016E110
    // (0x102ACBE0(0x10, 1): the DRC app closed, none; the callback's +0xAC cleared ([I] not kept))
    succeeded_ = false;
    used_ = false;
    f3E3_ = false;
    callback_->genericActionSet(animToPlay_);  // vt+0xF8(+0x400)
}

void DoorBlocker::commodePlace() {
    // 0x1016C0C0 with +0x3E4 and m_IsEnable 1: the visual applied and rendered by m_IsOn, then for
    // a commode its places in the door's initial frame and the commode put at the one m_IsOn says
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* b = blocker();
    if (!b || !door_) return;
    ai.OBJ_ControlApplySet(b, on_ ? 1 : 0);
    ai.OBJ_ControlRenderSet(b, on_ ? 1 : 0);
    Door* d = door();  // 0x100A6800 (+0x434)
    if (!d) return;
    // The door's interaction point (its callback's vt+0x70, 0x100F65B0) in the door's axes
    const core::Vec3 doorPos = d->object->zd_PosGet();
    const core::Vec3 pt = d->callback().point();
    const core::Vec3 rel{pt.x - doorPos.x, pt.y - doorPos.y, pt.z - doorPos.z};
    core::Vec3 local;
    ai.OBJ_VecGlobalToLocal(d->object, &rel, &local);
    // The door's initial frame (0x102FF6F0 from D+0x5AC, D+0x5B8): the places on its floor
    core::Vec3 r[3];
    frameRows(d->initSight(), d->axis(), r);
    const core::Vec3 o = d->initPosition();  // D+0x5D0
    auto at = [&](f32 fx, f32 fy) {
        const f32 zero = 0.0f;
        return core::Vec3{o.x + ((r[0].x * fx + r[1].x * fy) + r[2].x * zero),
                          o.y + ((r[0].y * fx + r[1].y * fy) + r[2].y * zero),
                          o.z + ((r[0].z * fx + r[1].z * fy) + r[2].z * zero)};
    };
    const f32 fx = local.x + visualPosition_.x, fy = local.y + visualPosition_.y;
    onPosition_ = at(fx, fy);  // +0x418: in front of the door, m_Visual.m_Position out
    const core::Vec3 s = d->initSight(), axis = d->axis();
    const core::Vec3 facing{-s.x, -s.y, -s.z};  // facing the door
    zd_OBJ* broken = restoredMoved_ ? destroyedBlocker() : nullptr;
    if (!broken) {
        ai.OBJ_ControlApplySet(b, 1);
        ai.OBJ_ControlRenderSet(b, 1);
        // +0x424: m_CommodeDistance along the door's X (side 0) or back (side 1)
        offPosition_ = at(commodeSide_ == 0 ? commodeDistance_ + fx : fx - commodeDistance_, fy);
        b->zd_PosSet(on_ ? &onPosition_ : &offPosition_);  // vt+0x1C
        b->zd_SightBankingSet(&facing, &axis);              // vt+0x30
    } else {
        // Restored moved: the broken commode a quarter of a metre along the door's X from the place
        ai.OBJ_ControlApplySet(b, 0);
        ai.OBJ_ControlRenderSet(b, 0);
        ai.OBJ_ControlApplySet(broken, 1);
        ai.OBJ_ControlRenderSet(broken, 1);
        const core::Vec3 x = d->initX();
        const core::Vec3 p{x.x * 0.25f + onPosition_.x, onPosition_.y + x.y * 0.25f, onPosition_.z + x.z * 0.25f};
        broken->zd_PosSet(&p);
        broken->zd_SightBankingSet(&facing, &axis);
    }
}

void DoorBlocker::lateUpdate() {
    // 0x1016E060: a commode's base is its visual's position and sight (the others' the door's
    // object's: [I] not mirrored, their callbacks aren't updated); its enable, offered (+0x3D4)
    if (lockType_ != 5) return;
    zd_OBJ* b = blocker();
    if (!b) return;
    callback_->baseSet(b->zd_PosGet(), b->zd_SightGet());  // +0x330 (cb+0x228), +0x324 (cb+0x21C)
    callback_->enable(offered_);                           // +0x1A9 (cb+0xA1)
}

void DoorBlocker::hackArm() {
    // 0x1016D120
    if (lockType_ != 10) return;
    hackTime_ = 0.0f;  // +0x440
    hackWait_ = 5.0f;  // +0x438
    if (DialogManager* dm = DialogManager::instance())
        dm->ownerPlay(door_, 0, false, prepperHackDialogInit_, 0, 3);  // 0x10298830
    hackArmed_ = true;  // +0x43C
    zd_ScannerLog(5, door_);  // (tools)
    // The lock written off for the door's save record (0x101BFB20 through 0x100A6800), then on again
    enable_ = 0;
    on_ = false;
    if (Door* d = door()) d->saveRecord();
    enable_ = 1;
    on_ = true;
}

void DoorBlocker::hackEnd() {
    // 0x1016D080
    if (lockType_ != 10) return;
    hackWait_ = -1.0f;
    if (DialogManager* dm = DialogManager::instance())
        dm->ownerPlay(door_, 0, false, prepperHackDialogEnd_, 0, 3);  // 0x10298830
    hackDone_ = true;  // +0x43D
    zd_ScannerLog(6, door_);  // (tools)
    useEnd(true);      // 0x1016E110(1)
    // The door's sound 0x1A (0x1003A180(0x1A, 0, 0, 0, 0, -1, 0) on its helper)
    if (Door* d = door()) d->sounds().playItem(0x1A, false, nullptr, 0, false, i64(0xFFFFFFFFu));
}

void DoorBlocker::hackUpdate(f32 dt) {
    // 0x1016C0C0's end (0x1016CD65)
    if (!hackArmed_ || hackDone_) return;
    // The Prepper's test: m_PrepperHack_trigTest's run (0x102FE8D0) when it has a method (+0x98, the
    // trigger's +0x28), else the door's gate (0x10152680)
    bool ok = false;
    if (!prepperHackTrigTest_.hasMethod()) {
        Door* d = door();
        ok = d && d->hackGateOk();
    } else {
        ok = prepperHackTrigTest_.run() != 0;
    }
    if (hackWait_ <= 0.0f) {
        if (ok) hackEnd();
    } else {
        hackWait_ = hackWait_ - std::min(hackWait_, dt);  // MTH_FloatMin(wait, dt)
    }
    hackTime_ = hackTime_ + dt;  // +0x440
}

}  // namespace rabbids
