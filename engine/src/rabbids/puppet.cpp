#include "rabbids/puppet.h"

#include <cmath>

#include "rabbids/entity.h"
#include "rabbids/generic_action_map.h"
#include "rabbids/interfaces.h"

namespace rabbids {

namespace {
core::Vec3 column(const core::Mat4& m, int c) { return {m.at(0, c), m.at(1, c), m.at(2, c)}; }
}  // namespace

void Puppet::setActor(Entity* actor) {
    // 0x10274B00: the actor (+0xBC); the puppet's apply and render ranks are the actor's + 1
    actor_ = actor;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (actor && actor->object != object) {
        ai.OBJ_ApplyRankSet(object, ai.OBJ_ApplyRankGet(actor->object) + 1);
        ai.OBJ_RenderRankSet(object, ai.OBJ_RenderRankGet(actor->object) + 1);
    }
}

bool Puppet::category(i32 c) const {
    // FUN_102720B0: the current category, then up its parents (+0x138, count +0x13C)
    u32 cur = u32(category_);
    if (cur == u32(c)) return true;
    while (cur < categoryParents_.size()) {
        cur = u32(categoryParents_[cur]);
        if (cur == 0xFFFFFFFFu) break;
        if (cur == u32(c)) return true;
    }
    return false;
}

i32 Puppet::genericLookup(i32 generic) const {
    // 0x1025BCF0
    const GenericActionMap* map = actions_.genericMap();
    return map ? map->lookup(u32(generic), category_, categoryParents_, nullptr) : -1;
}

void Puppet::playGenericAction(i32 generic, bool b1, bool b2, i32 flags) {
    // vt+0x140 (0x10273790): the generic id's kit action for the puppet's category (+0x130, its
    // parents +0x134), played through vt+0x128 without the variation pick (the map picked)
    i32 action = -1;
    if (!actions_.genericBegin(u32(generic), category_, categoryParents_, &action)) return;
    if (action != -1) playAction(action, b1, b2, flags);
    actions_.genericEnd(generic);
}

bool Puppet::signalNow(i64 list) const {
    // 0x1005D260
    if (!actions_.kit()) return false;
    return g_AIFunctionTable->ACT_CurNumSignalsGet(actions_.kit(), list) > 0;
}

bool Puppet::hasCommand() {
    // FUN_10272BF0
    const bool c = category(0) || category(4) || category(5) || category(3);
    // The actor's vt+0xAC (the entity) -> vt+0x12C: the playable actor, itself for the player's
    // (0x100DF6B0), none for the others (0x1005E910)
    if (actor_ && actor_->zd_PlayableGet()) {
        if (!actions_.b1()) {
            if (!actions_.zd_NotPlaying(actions_.action()) || actions_.b2()) {
                if (!signalNow(6005)) return false;
            }
        }
        return c;
    }
    return c && commanded_;  // (& +0x1F0)
}

void Puppet::placeObject(const SteeringTarget& cmd) {
    // 0x10275080
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    object->zd_SightBankingSet(&cmd.dir, &cmd.up);  // vt+0x30
    if (!cmd.f51) {
        core::Vec3 old;
        ai.OBJ_OldPosGet(object, &old);
        ai.OBJ_PosSetCut(object, &old);
        object->zd_PosSet(&cmd.pos);  // vt+0x1C: a move from the old position
    } else {
        ai.OBJ_PosSetCut(object, &cmd.pos);
    }
    target_ = cmd;  // +0x68
}

core::Mat4 Puppet::matrix() const {
    core::Mat4 m;
    object->zd_MatrixGetM44(&m);
    return m;
}

core::Vec3 Puppet::sight() const { return column(matrix(), 1); }
core::Vec3 Puppet::right() const { return column(matrix(), 0); }
core::Vec3 Puppet::up() const { return column(matrix(), 2); }

void Puppet::unColAdd(zd_OBJ* o) {
    // 0x10272350: kept (a reference, +0x254), then DYN_UnColAdd
    if (!dyn_) return;
    unCol_.push_back(o);
    g_AIFunctionTable->DYN_UnColAdd(dyn_, o);
}

void Puppet::unColRemove(zd_OBJ* o) {
    // 0x102724B0: its first reference out of +0x254, then DYN_UnColRemove
    if (!dyn_) return;
    for (auto it = unCol_.begin(); it != unCol_.end(); ++it)
        if (*it == o) {
            unCol_.erase(it);
            break;
        }
    g_AIFunctionTable->DYN_UnColRemove(dyn_, o);
}

void Puppet::zdmOff(i64 index) {
    // 0x102723F0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!dyn_) return;
    if (index != -1) {
        ai.DYN_ZDMFlagsSet(dyn_, index, 2, 0);
        return;
    }
    for (i64 i = 0; ai.DYN_ZDMTypeGet(dyn_, i) != -1; i++) ai.DYN_ZDMFlagsSet(dyn_, i, 2, 0);
}

void Puppet::zdmOn(i64 index) {
    // 0x10272520
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!dyn_) return;
    if (index != -1) {
        ai.DYN_ZDMFlagsSet(dyn_, index, 0, 2);
        return;
    }
    for (i64 i = 0; ai.DYN_ZDMTypeGet(dyn_, i) != -1; i++) ai.DYN_ZDMFlagsSet(dyn_, i, 0, 2);
}

core::Mat4 Puppet::boneOrIdentity(u32 hash) const {
    // 0x10273E90
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    core::Mat4 m;
    if (skeleton_ && ai.SKL_BoneExists(skeleton_, i64(i32(hash))) != 0) ai.SKL_OwnerGet(skeleton_, i64(i32(hash)), &m);
    return m;
}

void Puppet::groundTimerUpdate(f32 dt) {
    // vt+0x160 (0x10272690): the ground timer, the DYN's ground report with a grace time: 0.1 s
    // while it reports ground, counting down to 0 otherwise. (It also keeps the report's normal
    // and speed, +0x238 / +0x244, which nothing here reads yet.)
    if (g_AIFunctionTable->DYN_HasGroundReport(dyn_) != 0)
        groundTimer_ = 0.1f;
    else
        groundTimer_ = std::fmax(0.0f, groundTimer_ - dt);
}

i32 Puppet::playSound(i32 item, zd_SoundInstanceList& list, i32 switchVariable, i32 switchValue, i32 kitRank) {
    // 0x10274DE0
    i32 instance = -1;
    if (soundsAlways_ || &list != &ownSounds_) {
        // (the flags pushed as 0xFFFFFFFF, 0: SND_Play's for an untracked list)
        instance = sounds_.play(list, item, object, kitRank, false, i64(0xFFFFFFFFu), switchVariable, switchValue, 0);
        soundListParamSet(list, 0x78, soundParam10_ ? 1.0f : 0.0f);  // 0x10039E00
        if (recordedItem_ >= 0 && item == recordedItem_) recordedInstance_ = instance;
        if (followMode_ != 0) g_slib_ai->zd_InstanceOwnerSet(instance, object, 1, 1, followMode_);
    }
    return instance;
}

void Puppet::afterPhysics(f32) {
    // vt+0x80 (0x10275160): vt+0x54 (the signals), 0x10275000, vt+0x7C (0x1019F8A0: nothing)
    signals();
    signalSoundsForget();
}

}  // namespace rabbids
