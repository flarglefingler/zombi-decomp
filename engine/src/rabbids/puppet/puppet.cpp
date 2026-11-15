#include "rabbids/puppet/puppet.h"

#include <cmath>

#include "abi/physics.h"
#include "rabbids/entity/entity.h"
#include "rabbids/managers/enemy_manager.h"
#include "rabbids/puppet/generic_action_map.h"
#include "rabbids/interfaces.h"
#include "rabbids/weapons/weapon_entity.h"

namespace rabbids {

namespace {
core::Vec3 column(const core::Mat4& m, int c) { return {m.at(0, c), m.at(1, c), m.at(2, c)}; }
constexpr i64 kMotion = 0x44;  // the MOTION component's class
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

void Puppet::actionVariableSet(i32 action, i32 variable, f32 value) {
    // 0x10273630. Resolve once per call, as the virtual +0x148 does in the DLL.
    const i32 resolved = actions_.resolve(action);
    const auto& ai = *g_AIFunctionTable;
    zd_MDF* kit = actions_.kit();
    const i64 node = actions_.node();

    if (ai.ACT_NodeActionGet(kit, 0, node) != resolved) return;
    const i64 tree = ai.ACT_TreeGet(kit, node, 0);
    if (ai.ACT_TreeVarExists(kit, tree, variable)) ai.ACT_TreeVarFloatSet(kit, tree, variable, value);
}

void Puppet::puppetReset() {
    // 0x10276570
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    actions_.cancel();

    // The category tree: {parent, random, has children} x 45 (0x10276C50 with {-1, 0, 0})
    categoryParents_.assign(45, -1);
    categoryRandom_.assign(45, 0);
    categoryHasChildren_.assign(45, 0);
    struct E {
        i32 index, parent;
        bool random;
    };

    const E entries[] = {
        {8, 6, true},   {9, 6, true},   {14, 6, true},  {15, 6, true},  {16, 6, false}, {41, 6, false}, {43, 6, false},
        {17, 6, false}, {10, 0, true},  {11, 0, true},  {12, 0, true},  {13, 0, false}, {24, 0, true},  {25, 0, true},
        {26, 0, true},  {34, 0, false}, {35, 0, false}, {27, 0, false}, {38, 27, true}, {39, 27, true}, {40, 27, true},
        {18, 2, true},  {19, 2, true},  {20, 2, true},  {21, 2, true},  {22, 2, false}, {42, 2, false}, {44, 2, false},
        {23, 2, false}, {29, 2, false}, {30, 2, false}, {31, 2, false}, {32, 2, false}, {28, 7, false},
    };
    for (const E& e : entries) {
        categoryParents_[size_t(e.index)] = e.parent;
        categoryRandom_[size_t(e.index)] = e.random ? 1 : 0;
    }

    for (size_t i = 0; i < categoryParents_.size(); i++)
        if (categoryParents_[i] != -1) categoryHasChildren_[size_t(categoryParents_[i])] = 1;
    categorySet(0);  // vt+0x120
    soundsAlways_ = true;  // +0x1C8

    // The object's own visuals' draw mask bit 0x1000000 cleared
    const i64 n = ai.OBJ_MdfCountGet(object);
    for (i64 r = 0; r < n; r++)
        if (zd_MDF* m = ai.OBJ_MdfByRankGet(object, r); m && ai.MDF_GetType(m) == 3)
            ai.VIS_DrawMaskSet(m, 0, 0x1000000);
    keptSight_ = {};      // +0xD4
    groundTimer_ = 0.1f;  // +0x234
    speed_ = yawSpeed_ = pitchSpeed_ = 0;  // +0x264, +0x268, +0x26C
}

void Puppet::playGenericAction(i32 generic, bool b1, bool b2, i32 flags) {
    // vt+0x140 (0x10273790): the generic id's kit action for the puppet's category (+0x130, its
    // parents +0x134), played through vt+0x128 without the variation pick (the map picked)
    i32 action = -1;
    if (!actions_.genericBegin(u32(generic), category_, categoryParents_, &action)) return;
    if (action != -1) playAction(action, b1, b2, flags);
    actions_.genericEnd(generic);
}

void Puppet::controlSet(bool apply, bool render) {
    // 0x1005CD60
    g_AIFunctionTable->OBJ_ControlApplySet(object, apply ? 1 : 0);
    g_AIFunctionTable->OBJ_ControlRenderSet(object, render ? 1 : 0);
}

void Puppet::viewportSet(u32 value, u32 mask) {
    // 0x1005EC80
    viewportMask_ = (viewportMask_ & ~mask) | (value & mask);
    g_AIFunctionTable->OBJ_SetViewportVisibility(object, viewportMask_, ~viewportMask_);
}

void Puppet::depthRangeSet(bool on, bool) {
    // 0x10275430: every visual (class 3) of the object
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 n = ai.OBJ_MdfCountGet(object);
    for (i64 r = 0; r < n; r++)
        if (zd_MDF* m = ai.OBJ_MdfByRankGet(object, r); m && ai.MDF_GetType(m) == 3)
            ai.VIS_DrawMaskSet(m, on ? 0x100 : 0, on ? 0 : 0x100);
}

bool Puppet::hasDepthRange() const {
    // 0x10275210: the first visual (class 3) with draw mask bit 0x100, among the table's shape objects
    // (+0x200) or, without a table, the object's own (+0x1C)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    constexpr u32 kDepthRange = 0x100;
    auto ranged = [&](zd_OBJ* o) {
        const i64 n = ai.OBJ_MdfCountGet(o);
        for (i64 r = 0; r < n; r++) {
            zd_MDF* m = ai.OBJ_MdfByRankGet(o, r);
            if (m && ai.MDF_GetType(m) == 3 && (ai.VIS_DrawMaskGet(m) & kDepthRange) != 0) return true;
        }

        return false;
    };

    if (!table_) return ranged(object);
    const i64 count = ai.TBL_NumShapeObjsGet(table_);
    if (count <= 0) return false;
    std::vector<zd_OBJ*> objs(size_t(count), nullptr);
    ai.TBL_ShapeObjsGet(table_, objs.data(), count);
    for (zd_OBJ* o : objs)
        if (o && ranged(o)) return true;

    return false;
}

void Puppet::stateFrom(Puppet& old) {
    // 0x1005EE10
    nextItem_ = old.nextItem_;
    nextKitRank_ = old.nextKitRank_;
    recordedItem_ = old.recordedItem_;
    recordedInstance_ = old.recordedInstance_;
}

void Puppet::actionTakeOver(const Puppet& old) {
    // 0x10272E80
    const PuppetActions& a = old.actions_;
    if (a.action() != -1) {
        if (a.generic() == -1)
            playAction(a.action(), a.b1(), a.b2(), 4);  // vt+0x128
        else
            playGenericAction(a.generic(), a.b1(), a.b2(), 4);  // vt+0x140

        // The node's ratio, so the action goes on where the old puppet's was (+0x100: 0 while the
        // old one's request is still pending, +0xF4), the end callback (+0x208..+0x214), the
        // generic action asked for (+0x21C), and the update's delegate (+0x220..+0x22C)
        actions_.takeOver(a);
        delegateObject_ = old.delegateObject_;
        delegateFn_ = old.delegateFn_;

        return;
    }

    if (actions_.action() != -1) stopAction(actions_.action());  // vt+0x12C
}

bool Puppet::signalNow(i64 list) const {
    // 0x1005D260
    if (!actions_.kit()) return false;
    return g_AIFunctionTable->ACT_CurNumSignalsGet(actions_.kit(), list) > 0;
}

bool Puppet::signalIdNow(i64 list, i64 id, i64 flags) const {
    // 0x100F5080
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_MDF* kit = actions_.kit();
    if (!kit) return false;
    const i64 n = ai.ACT_CurNumSignalsGet(kit, list);
    for (i64 i = 0; i < n; i++) {
        if (ai.ACT_CurSignalIdIdGet(kit, list, i) != id) continue;
        if (flags == -1) return true;
        if ((u32(flags) & u32(ai.ACT_CurSignalFlagsGet(kit, list, i))) != 0) return true;
    }

    return false;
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

    // Each MOTION component of the object (physics::Interface vt+0x2C), its bodies each put on their
    // target with their velocities zeroed (the entity's vt+0x40, 0x72CD10): the repulsive zone, the
    // ragdoll's bodies follow the placement as a teleport
    const i64 motions = ai.OBJ_MdfCountGetByType(object, kMotion);
    for (i64 i = 0; i < motions; i++)
        if (zd_MDF* motion = ai.OBJ_MDFGet(object, kMotion, i))
            if (physics::zd_Entity* entity = g_physics_Interface->zd_EntityGet(motion))
                entity->zd_ResetBodiesToTargets();
    target_ = cmd;  // +0x68
}

core::Mat4 Puppet::matrix() const {
    core::Mat4 m;
    object->zd_MatrixGetM44(&m);
    return m;
}

void Puppet::boneMatrixGet(u32 bone, core::Mat4* m) const {
    // 0x10273E30
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.SKL_BoneExists(skeleton_, i64(u64(bone))) != 0) {
        ai.SKL_GlobalGet(skeleton_, i64(u64(bone)), m);
        return;
    }

    object->zd_MatrixGetM44(m);  // vt+0x3C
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

void Puppet::unColClear() {
    // 0x102725E0
    if (dyn_)
        for (zd_OBJ* o : unCol_) g_AIFunctionTable->DYN_UnColRemove(dyn_, o);
    unCol_.clear();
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

i32 Puppet::boneLink(zd_OBJ* o, u32 bone, const core::Mat4* offset) {
    // 0x10272150
    if (!table_) return -1;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i32 link = i32(ai.TBL_LinkCreate(table_, i64(u64(bone)), o));
    if (offset) ai.TBL_LinkOffsetSet(table_, link, offset);

    return link;
}

void Puppet::boneUnlink(i32& link) {
    // 0x102722D0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (table_ && link != -1 && ai.TBL_LinkExists(table_, link)) ai.TBL_LinkDestroy(table_, link);
    link = -1;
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
    // while it reports ground, with the report's triangle normal and speed (+0x238 / +0x244, the
    // paired actions' alignment reads them), counting down to 0 otherwise. Without a DYN (a
    // weapon's puppet): 0.1 s.
    if (!dyn_ || g_AIFunctionTable->DYN_HasGroundReport(dyn_) != 0) {
        groundTimer_ = 0.1f;
        if (dyn_) {
            g_AIFunctionTable->DYN_ReportGetV(dyn_, 0, 2, 1, &groundNormal_);
            g_AIFunctionTable->DYN_ReportGetV(dyn_, 0, 2, 4, &groundSpeed_);
        }
    } else {
        groundTimer_ = std::fmax(0.0f, groundTimer_ - dt);
    }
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

void Puppet::playSoundAt(i32 item, zd_SoundInstanceList& list, zd_OBJ* at, i32 switchVariable, i32 switchValue,
                         i32 kitRank) {
    // 0x10274E90
    if (!soundsAlways_ && &list == &ownSounds_) return;
    sounds_.play(list, item, at, kitRank, false, i64(0xFFFFFFFFu), switchVariable, switchValue, 0);  // 0x10039F00
    soundListParamSet(list, 0x78, soundParam10_ ? 1.0f : 0.0f);                                   // 0x10039E00
    if (followMode_ != 0)  // 0x10039CE0
        for (i32 instance : list.instances) g_slib_ai->zd_InstanceOwnerSet(instance, object, 1, 1, followMode_);
}

void Puppet::playItem(i32 item, i32 kitRank) {
    // 0x10274F20
    if (!soundsAlways_) return;
    const i32 instance = sounds_.playItem(item, false, nullptr, kitRank, false, i64(0xFFFFFFFFu));  // 0x1003A180
    if (recordedItem_ >= 0 && item == recordedItem_) recordedInstance_ = instance;
    sounds_.listParamSet(false, 0x78, soundParam10_ ? 1.0f : 0.0f);  // 0x10039E60(0x78, v, 0): the tracked list
    if (followMode_ != 0) sounds_.listOwnerSet(false, object, 1, 1, followMode_);  // 0x10039D40(0, ...)
}

void Puppet::stop() {
    // 0x10274490
    weaponSet(nullptr);  // vt+0x188(0)
    if (ragdollSome_ && !ragdollIdle_)
        if (EnemyManager* m = EnemyManager::instance()) m->ragdollAwake(false);  // +0x298 − 1
    ragdollSome_ = false;
    ragdollIdle_ = true;
    soundsAlwaysSet(false);
}

void Puppet::soundsAlwaysSet(bool on) {
    // 0x10274FB0
    soundsAlways_ = on;
    if (on) return;
    soundListStop(ownSounds_);                        // 0x1003A440
    playSoundAt(0x52, ownSounds_, object, -1, -1, 0);  // (kept from playing by the flag: known-bugs.md #79)
}

void Puppet::afterPhysics(f32) {
    // vt+0x80 (0x10275160): vt+0x54 (the signals), 0x10275000, vt+0x7C (0x1019F8A0: nothing)
    signals();
    signalSoundsForget();
}

void Puppet::actionBone(u32 hash, i32 action, i32 item, f32 time, core::Mat4& out) const {
    // 0x10273050
    if (zd_MDF* kit = actions_.kit())
        g_AIFunctionTable->ACT_ActionItemBonePosGet(kit, action, item, time, i64(hash), &out);
}

f32 Puppet::actionDuration(i32 action) const {
    // 0x102731E0
    const i32 a = actions_.resolve(action);  // vt+0x148
    zd_MDF* kit = actions_.kit();
    if (!kit) return 0.0f;
    if (g_AIFunctionTable->ACT_ActionExists(kit, a) == 0) return 0.0f;

    return g_AIFunctionTable->ACT_ActionDurationGet(kit, a, -1);
}

void Puppet::weaponFieldsRead(const reflx::View& v) {
    // 0x10276CF0's m_Weapon_AttachmentBoneIndexes (3 bone hashes), m_Debug_Scale, m_Debug_WeaponScale
    for (size_t i = 0; i < 3 && i < v.arraySize("m_Weapon_AttachmentBoneIndexes"); i++)
        attachBones_[i] = v.keyElement("m_Weapon_AttachmentBoneIndexes", i).value_or(u32(-1));
    debugScale_ = v.f32Field("m_Debug_Scale").value_or(1.0f);
    debugWeaponScale_ = v.f32Field("m_Debug_WeaponScale").value_or(1.0f);
}

void Puppet::weaponSet(Weapon_Entity* w) {
    // 0x10275AF0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!table_ || !skeleton_) {
        weapon_ = w;
        return;
    }

    if (weaponLink_ != -1) {
        if (ai.TBL_LinkExists(table_, weaponLink_) != 0) ai.TBL_LinkDestroy(table_, weaponLink_);
        weaponLink_ = -1;
    }

    if (weapon_) weapon_->attachTo(nullptr);  // vt+0x12C(0)
    if (!w) {
        weapon_ = nullptr;
        return;
    }

    const i32 index = w->attachIndex();  // 0x10053460
    const u32 bone = 0 <= index && index < 3 ? attachBones_[index] : u32(-1);
    Puppet* wp = w->puppet() ? w->puppet()->puppetOfKind(kind_) : nullptr;  // vt+0x94(+0x288)

    if (wp && ai.SKL_BoneExists(skeleton_, bone) != 0) {
        weaponLink_ = ai.TBL_LinkCreate(table_, bone, wp->object);

        // FUN_103004A0 on the identity (DAT_1035C090): a uniform scale
        const f32 s = debugWeaponScale_ / debugScale_;
        core::Mat4 offset = core::Mat4::identity();
        offset.m[0] = offset.m[5] = offset.m[10] = s;
        ai.TBL_LinkOffsetSet(table_, weaponLink_, &offset);
    }

    w->attachTo(this);  // vt+0x12C(this)
    weapon_ = w;
}

bool Puppet::hasAction(i32 action, bool withItems) const {
    // 0x10272F90
    zd_MDF* kit = actions_.kit();
    if (!kit) return true;
    const bool exists = g_AIFunctionTable->ACT_ActionExists(kit, action) != 0;
    if (!withItems) return exists;

    return exists && 0 < g_AIFunctionTable->ACT_ActionItemsNbGet(kit, action);
}

bool Puppet::wallContact(core::Vec3& normal, core::Vec3& speed) const {
    // 0x102727A0
    if (!g_AIFunctionTable->DYN_HasWallReport(dyn_)) return false;
    g_AIFunctionTable->DYN_ReportGetV(dyn_, 0, 0, 1, &normal);
    g_AIFunctionTable->DYN_ReportGetV(dyn_, 0, 0, 4, &speed);

    return true;
}

bool Puppet::canFall() const {
    // 0x10272BA0
    const u32 flags = customFlags();
    if (category(3)) return false;
    if (flags & 0x8000)
        if (!actions_.zd_NotPlaying(actions_.action()) || actions_.b2()) return false;

    return true;
}

}  // namespace rabbids
