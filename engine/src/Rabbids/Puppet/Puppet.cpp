// Puppet (source): the parts of rabbids::Puppet (hash 0x83535F61, registration 0x10276CF0) that are not effects, water
// or ragdoll: the actor link and its ranks, the category tree and the generic-action lookup, the reset that builds
// the tree, the kit action's variables, duration and take-over, the signals' reads, the placement from a target
// block, the bone and link helpers, the DYN's uncollided objects and spheres, the ground timer, the sounds' plays,
// the weapon's attachment and the stop. Puppet.h is the layout (the DLL's, 0x2B0 bytes); PuppetEffects.cpp and
// PuppetRagdoll.cpp hold the rest of the class. docs/player.md, Objects and frame order; docs/gameplay/zombies.md
// 7.1; docs/gameplay/melee.md 2.3 (the weapon); docs/known-bugs.md #71, #79 (the sound plays).

#include "Rabbids/Puppet/Puppet.h"

#include <cmath>

#include "Abi/Physics.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Bunnies/EnemyManager.h"
#include "Rabbids/Puppet/ActionMaps.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

namespace Rabbids {

namespace {
Gear::Vec3 column(const Gear::Mat4& matrix, int columnIndex) {
    return {matrix.at(0, columnIndex), matrix.at(1, columnIndex), matrix.at(2, columnIndex)};
}

constexpr i64 kMotion = 0x44;  // the MOTION component's class

// The object's modifiers (the AI table's component classes)
constexpr i64 kVisualClass = 3;  // MDF_GetType's answer for a visual (VIS_*): the modifiers the draw masks belong to

// The visuals' draw mask (VIS_DrawMaskSet)
constexpr i64 kDrawMaskResetBit = 0x1000000;  // [I] cleared by the reset (0x10276570); what sets it isn't traced here
constexpr u32 kDrawMaskDepthRange = 0x100;  // the depth range (0x10275430, 0x10275210)

// The category tree (0x10276570)
constexpr size_t kCategoryCount = 45;  // the tree's entries (0x10276C50 fills them with {-1, 0, 0})
constexpr i32 kCategoryRoot = 0;  // the category the reset sets (vt+0x120)
constexpr u32 kCategoryNoParent = 0xFFFFFFFFu;  // a parent entry of -1: the end of the chain (FUN_102720B0)

// Signal lists (the animation's signals)
constexpr i64 kVaultEndSignalList = 6005;  // list 6005: the vault's last part (FUN_10272BF0)

// The kit action's play flags
// [I] the flags 0x10272E80 plays the old puppet's action with (the header says flag 4)
constexpr i32 kTakeOverPlayFlags = 4;

// The custom flags (vt+0x118)
constexpr u32 kCustomFlagProtected = 0x8000;  // [I] 0x10272BA0: with it, an action that keeps playing forbids the fall

// The ground timer
// The ground timer's 0.1 s (+0x234): reset (0x10276570), ground report (0x10272690)
constexpr f32 kGroundGraceTime = 0.1f;

// The DYN's reports (DYN_ReportGetV: n-th kept report of a type, a vector field of it)
constexpr i64 kReportTypeGround = 2;  // the ground report (1 is the wall's)
constexpr i64 kReportFieldNormal = 1;  // the report's triangle normal
constexpr i64 kReportFieldSpeed = 4;  // the report's speed

// The DYN's spheres (DYN_ZDMFlagsSet)
// A sphere's flag 2: set to switch it off (0x102723F0), cleared to switch it on (0x10272520)
constexpr i64 kZdmFlagOff = 2;

// The sounds
// The flags pushed as 0xFFFFFFFF, 0: SND_Play's for an untracked list
constexpr i64 kSoundPlayFlags = i64(0xFFFFFFFFu);
constexpr u32 kInstanceParameter10 = 0x78;  // instance parameter 10's id: set from +0x270 after each play (0x10039E00)

// [I] the item 0x10274FB0 asks for as it turns the own list off (known-bugs.md #79)
constexpr i32 kOwnListFlushItem = 0x52;

// The weapon (the registration 0x10276CF0's m_Weapon_AttachmentBoneIndexes)
constexpr size_t kWeaponAttachmentCount = 3;  // 0 LeftProp1, 1 RightProp1, 2 MagicBox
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

bool Puppet::category(i32 categoryId) const {
    // FUN_102720B0: the current category, then up its parents (+0x138, count +0x13C)
    u32 current = u32(category_);
    if (current == u32(categoryId)) return true;

    while (current < categoryParents_.size()) {
        current = u32(categoryParents_[current]);
        if (current == kCategoryNoParent) break;
        if (current == u32(categoryId)) return true;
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
    MDF* kit = actions_.kit();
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
    categoryParents_.assign(kCategoryCount, -1);
    categoryRandom_.assign(kCategoryCount, 0);
    categoryHasChildren_.assign(kCategoryCount, 0);

    struct CategoryEntry {
        i32 index, parent;
        bool random;
    };

    // The DLL's table: {category, its parent, one of the parent's random children}
    const CategoryEntry entries[] = {
        {8, 6, true},   {9, 6, true},   {14, 6, true},  {15, 6, true},  {16, 6, false}, {41, 6, false}, {43, 6, false},
        {17, 6, false}, {10, 0, true},  {11, 0, true},  {12, 0, true},  {13, 0, false}, {24, 0, true},  {25, 0, true},
        {26, 0, true},  {34, 0, false}, {35, 0, false}, {27, 0, false}, {38, 27, true}, {39, 27, true}, {40, 27, true},
        {18, 2, true},  {19, 2, true},  {20, 2, true},  {21, 2, true},  {22, 2, false}, {42, 2, false}, {44, 2, false},
        {23, 2, false}, {29, 2, false}, {30, 2, false}, {31, 2, false}, {32, 2, false}, {28, 7, false},
    };
    for (const CategoryEntry& entry : entries) {
        categoryParents_[size_t(entry.index)] = entry.parent;
        categoryRandom_[size_t(entry.index)] = entry.random ? 1 : 0;
    }

    for (size_t i = 0; i < categoryParents_.size(); i++) {
        if (categoryParents_[i] != -1) categoryHasChildren_[size_t(categoryParents_[i])] = 1;
    }

    categorySet(kCategoryRoot);  // vt+0x120
    soundsAlways_ = true;  // +0x1C8

    // The object's own visuals' draw mask bit 0x1000000 cleared
    const i64 modifierCount = ai.OBJ_MdfCountGet(object);
    for (i64 rank = 0; rank < modifierCount; rank++) {
        MDF* modifier = ai.OBJ_MdfByRankGet(object, rank);
        if (modifier && ai.MDF_GetType(modifier) == kVisualClass) ai.VIS_DrawMaskSet(modifier, 0, kDrawMaskResetBit);
    }

    keptSight_ = {};  // +0xD4
    groundTimer_ = kGroundGraceTime;  // +0x234
    pitchSpeed_ = 0;  // +0x26C
    yawSpeed_ = 0;  // +0x268
    speed_ = 0;  // +0x264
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
    const i64 modifierCount = ai.OBJ_MdfCountGet(object);

    for (i64 rank = 0; rank < modifierCount; rank++) {
        MDF* modifier = ai.OBJ_MdfByRankGet(object, rank);
        if (modifier && ai.MDF_GetType(modifier) == kVisualClass) {
            ai.VIS_DrawMaskSet(modifier, on ? kDrawMaskDepthRange : 0, on ? 0 : kDrawMaskDepthRange);
        }
    }
}

bool Puppet::hasDepthRange() const {
    // 0x10275210: the first visual (class 3) with draw mask bit 0x100, among the table's shape objects
    // (+0x200) or, without a table, the object's own (+0x1C)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    auto ranged = [&](OBJ* shapeObject) {
        const i64 modifierCount = ai.OBJ_MdfCountGet(shapeObject);
        for (i64 rank = 0; rank < modifierCount; rank++) {
            MDF* modifier = ai.OBJ_MdfByRankGet(shapeObject, rank);
            if (modifier && ai.MDF_GetType(modifier) == kVisualClass &&
                (ai.VIS_DrawMaskGet(modifier) & kDrawMaskDepthRange) != 0) {
                return true;
            }
        }

        return false;
    };

    if (!table_) return ranged(object);

    const i64 count = ai.TBL_NumShapeObjsGet(table_);
    if (count <= 0) return false;

    std::vector<OBJ*> shapeObjects(size_t(count), nullptr);
    ai.TBL_ShapeObjsGet(table_, shapeObjects.data(), count);
    for (OBJ* shapeObject : shapeObjects) {
        if (shapeObject && ranged(shapeObject)) return true;
    }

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
    const PuppetActions& oldActions = old.actions_;

    if (oldActions.action() != -1) {
        if (oldActions.generic() == -1) {
            playAction(oldActions.action(), oldActions.b1(), oldActions.b2(), kTakeOverPlayFlags);  // vt+0x128
        } else {
            playGenericAction(oldActions.generic(), oldActions.b1(), oldActions.b2(), kTakeOverPlayFlags);  // vt+0x140
        }

        // The node's ratio, so the action goes on where the old puppet's was (+0x100: 0 while the
        // old one's request is still pending, +0xF4), the end callback (+0x208..+0x214), the
        // generic action asked for (+0x21C), and the update's delegate (+0x220..+0x22C)
        actions_.takeOver(oldActions);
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
    MDF* kit = actions_.kit();
    if (!kit) return false;

    const i64 signalCount = ai.ACT_CurNumSignalsGet(kit, list);
    for (i64 i = 0; i < signalCount; i++) {
        if (ai.ACT_CurSignalIdIdGet(kit, list, i) != id) continue;
        if (flags == -1) return true;
        if ((u32(flags) & u32(ai.ACT_CurSignalFlagsGet(kit, list, i))) != 0) return true;
    }

    return false;
}

bool Puppet::hasCommand() {
    // FUN_10272BF0
    const bool commandCategory = category(0) || category(4) || category(5) || category(3);

    // The actor's vt+0xAC (the entity) -> vt+0x12C: the playable actor, itself for the player's
    // (0x100DF6B0), none for the others (0x1005E910)
    if (actor_ && actor_->playableGet()) {
        if (!actions_.b1()) {
            if (!actions_.notPlaying(actions_.action()) || actions_.b2()) {
                if (!signalNow(kVaultEndSignalList)) return false;
            }
        }

        return commandCategory;
    }

    return commandCategory && commanded_;  // (& +0x1F0)
}

void Puppet::placeObject(const SteeringTarget& command) {
    // 0x10275080
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    object->sightBankingSet(&command.dir, &command.up);  // vt+0x30

    if (!command.f51) {
        Gear::Vec3 oldPosition;
        ai.OBJ_OldPosGet(object, &oldPosition);
        ai.OBJ_PosSetCut(object, &oldPosition);
        object->posSet(&command.pos);  // vt+0x1C: a move from the old position
    } else {
        ai.OBJ_PosSetCut(object, &command.pos);
    }

    // Each MOTION component of the object (physics::Interface vt+0x2C), its bodies each put on their
    // target with their velocities zeroed (the entity's vt+0x40, 0x72CD10): the repulsive zone, the
    // ragdoll's bodies follow the placement as a teleport
    const i64 motionCount = ai.OBJ_MdfCountGetByType(object, kMotion);
    for (i64 i = 0; i < motionCount; i++) {
        MDF* motion = ai.OBJ_MDFGet(object, kMotion, i);
        if (!motion) continue;

        if (physics::Entity* entity = g_physics_Interface->entityGet(motion)) entity->resetBodiesToTargets();
    }

    target_ = command;  // +0x68
}

Gear::Mat4 Puppet::matrix() const {
    Gear::Mat4 result;
    object->matrixGetM44(&result);

    return result;
}

void Puppet::boneMatrixGet(u32 bone, Gear::Mat4* out) const {
    // 0x10273E30
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.SKL_BoneExists(skeleton_, i64(u64(bone))) != 0) {
        ai.SKL_GlobalGet(skeleton_, i64(u64(bone)), out);
        return;
    }

    object->matrixGetM44(out);  // vt+0x3C
}

Gear::Vec3 Puppet::sight() const { return column(matrix(), 1); }
Gear::Vec3 Puppet::right() const { return column(matrix(), 0); }
Gear::Vec3 Puppet::up() const { return column(matrix(), 2); }

void Puppet::unColAdd(OBJ* uncollided) {
    // 0x10272350: kept (a reference, +0x254), then DYN_UnColAdd
    if (!dyn_) return;

    unCol_.push_back(uncollided);
    g_AIFunctionTable->DYN_UnColAdd(dyn_, uncollided);
}

void Puppet::unColClear() {
    // 0x102725E0
    if (dyn_) {
        for (OBJ* uncollided : unCol_) g_AIFunctionTable->DYN_UnColRemove(dyn_, uncollided);
    }

    unCol_.clear();
}

void Puppet::unColRemove(OBJ* uncollided) {
    // 0x102724B0: its first reference out of +0x254, then DYN_UnColRemove
    if (!dyn_) return;

    for (auto it = unCol_.begin(); it != unCol_.end(); ++it) {
        if (*it == uncollided) {
            unCol_.erase(it);
            break;
        }
    }

    g_AIFunctionTable->DYN_UnColRemove(dyn_, uncollided);
}

void Puppet::zdmOff(i64 index) {
    // 0x102723F0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!dyn_) return;

    if (index != -1) {
        ai.DYN_ZDMFlagsSet(dyn_, index, kZdmFlagOff, 0);
        return;
    }

    for (i64 i = 0; ai.DYN_ZDMTypeGet(dyn_, i) != -1; i++) ai.DYN_ZDMFlagsSet(dyn_, i, kZdmFlagOff, 0);
}

void Puppet::zdmOn(i64 index) {
    // 0x10272520
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!dyn_) return;

    if (index != -1) {
        ai.DYN_ZDMFlagsSet(dyn_, index, 0, kZdmFlagOff);
        return;
    }

    for (i64 i = 0; ai.DYN_ZDMTypeGet(dyn_, i) != -1; i++) ai.DYN_ZDMFlagsSet(dyn_, i, 0, kZdmFlagOff);
}

i32 Puppet::boneLink(OBJ* linked, u32 bone, const Gear::Mat4* offset) {
    // 0x10272150
    if (!table_) return -1;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i32 link = i32(ai.TBL_LinkCreate(table_, i64(u64(bone)), linked));
    if (offset) ai.TBL_LinkOffsetSet(table_, link, offset);

    return link;
}

void Puppet::boneUnlink(i32& link) {
    // 0x102722D0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (table_ && link != -1 && ai.TBL_LinkExists(table_, link)) ai.TBL_LinkDestroy(table_, link);

    link = -1;
}

Gear::Mat4 Puppet::boneOrIdentity(u32 hash) const {
    // 0x10273E90
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::Mat4 result;
    if (skeleton_ && ai.SKL_BoneExists(skeleton_, i64(i32(hash))) != 0) {
        ai.SKL_OwnerGet(skeleton_, i64(i32(hash)), &result);
    }

    return result;
}

void Puppet::groundTimerUpdate(f32 dt) {
    // vt+0x160 (0x10272690): the ground timer, the DYN's ground report with a grace time: 0.1 s
    // while it reports ground, with the report's triangle normal and speed (+0x238 / +0x244, the
    // paired actions' alignment reads them), counting down to 0 otherwise. Without a DYN (a
    // weapon's puppet): 0.1 s.
    if (!dyn_ || g_AIFunctionTable->DYN_HasGroundReport(dyn_) != 0) {
        groundTimer_ = kGroundGraceTime;

        if (dyn_) {
            g_AIFunctionTable->DYN_ReportGetV(dyn_, 0, kReportTypeGround, kReportFieldNormal, &groundNormal_);
            g_AIFunctionTable->DYN_ReportGetV(dyn_, 0, kReportTypeGround, kReportFieldSpeed, &groundSpeed_);
        }
    } else {
        groundTimer_ = std::fmax(0.0f, groundTimer_ - dt);
    }
}

i32 Puppet::playSound(i32 item, SoundInstanceList& list, i32 switchVariable, i32 switchValue, i32 kitRank) {
    // 0x10274DE0
    i32 instance = -1;

    if (soundsAlways_ || &list != &ownSounds_) {
        // (the flags pushed as 0xFFFFFFFF, 0: SND_Play's for an untracked list)
        instance = sounds_.play(list, item, object, kitRank, false, kSoundPlayFlags, switchVariable, switchValue, 0);
        soundListParamSet(list, kInstanceParameter10, soundParam10_ ? 1.0f : 0.0f);  // 0x10039E00
        if (recordedItem_ >= 0 && item == recordedItem_) recordedInstance_ = instance;
        if (followMode_ != 0) g_slib_ai->instanceOwnerSet(instance, object, 1, 1, followMode_);
    }

    return instance;
}

void Puppet::playSoundAt(i32 item, SoundInstanceList& list, OBJ* at, i32 switchVariable, i32 switchValue, i32 kitRank) {
    // 0x10274E90
    if (!soundsAlways_ && &list == &ownSounds_) return;

    sounds_.play(list, item, at, kitRank, false, kSoundPlayFlags, switchVariable, switchValue, 0);  // 0x10039F00
    soundListParamSet(list, kInstanceParameter10, soundParam10_ ? 1.0f : 0.0f);  // 0x10039E00

    if (followMode_ != 0) {  // 0x10039CE0
        for (i32 instance : list.instances) g_slib_ai->instanceOwnerSet(instance, object, 1, 1, followMode_);
    }
}

void Puppet::playItem(i32 item, i32 kitRank) {
    // 0x10274F20
    if (!soundsAlways_) return;

    const i32 instance = sounds_.playItem(item, false, nullptr, kitRank, false, kSoundPlayFlags);  // 0x1003A180
    if (recordedItem_ >= 0 && item == recordedItem_) recordedInstance_ = instance;

    // 0x10039E60(0x78, v, 0): the tracked list
    sounds_.listParamSet(false, kInstanceParameter10, soundParam10_ ? 1.0f : 0.0f);
    if (followMode_ != 0) sounds_.listOwnerSet(false, object, 1, 1, followMode_);  // 0x10039D40(0, ...)
}

void Puppet::stop() {
    // 0x10274490
    weaponSet(nullptr);  // vt+0x188(0)

    if (ragdollSome_ && !ragdollIdle_) {
        if (EnemyManager* enemyManager = EnemyManager::instance()) enemyManager->ragdollAwake(false);  // +0x298 − 1
    }

    ragdollSome_ = false;
    ragdollIdle_ = true;
    soundsAlwaysSet(false);
}

void Puppet::soundsAlwaysSet(bool on) {
    // 0x10274FB0
    soundsAlways_ = on;
    if (on) return;

    soundListStop(ownSounds_);  // 0x1003A440
    playSoundAt(kOwnListFlushItem, ownSounds_, object, -1, -1,
                0);  // (kept from playing by the flag: known-bugs.md #79)
}

void Puppet::afterPhysics(f32) {
    // vt+0x80 (0x10275160): vt+0x54 (the signals), 0x10275000, vt+0x7C (0x1019F8A0: nothing)
    signals();
    signalSoundsForget();
}

void Puppet::actionBone(u32 hash, i32 action, i32 item, f32 time, Gear::Mat4& out) const {
    // 0x10273050
    if (MDF* kit = actions_.kit()) {
        g_AIFunctionTable->ACT_ActionItemBonePosGet(kit, action, item, time, i64(hash), &out);
    }
}

f32 Puppet::actionDuration(i32 action) const {
    // 0x102731E0
    const i32 resolved = actions_.resolve(action);  // vt+0x148
    MDF* kit = actions_.kit();
    if (!kit) return 0.0f;
    if (g_AIFunctionTable->ACT_ActionExists(kit, resolved) == 0) return 0.0f;

    return g_AIFunctionTable->ACT_ActionDurationGet(kit, resolved, -1);
}

void Puppet::weaponFieldsRead(const reflx::View& view) {
    // 0x10276CF0's m_Weapon_AttachmentBoneIndexes (3 bone hashes), m_Debug_Scale, m_Debug_WeaponScale
    for (size_t i = 0; i < kWeaponAttachmentCount && i < view.arraySize("m_Weapon_AttachmentBoneIndexes"); i++) {
        m_Weapon_AttachmentBoneIndexes[i] = view.keyElement("m_Weapon_AttachmentBoneIndexes", i).value_or(u32(-1));
    }

    m_Debug_Scale = view.f32Field("m_Debug_Scale").value_or(1.0f);
    debugWeaponScale_ = view.f32Field("m_Debug_WeaponScale").value_or(1.0f);
}

void Puppet::weaponSet(Weapon_Entity* newWeapon) {
    // 0x10275AF0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!table_ || !skeleton_) {
        weapon_ = newWeapon;
        return;
    }

    if (weaponLink_ != -1) {
        if (ai.TBL_LinkExists(table_, weaponLink_) != 0) ai.TBL_LinkDestroy(table_, weaponLink_);
        weaponLink_ = -1;
    }

    if (weapon_) weapon_->attachTo(nullptr);  // vt+0x12C(0)

    if (!newWeapon) {
        weapon_ = nullptr;
        return;
    }

    const i32 index = newWeapon->attachIndex();  // 0x10053460
    const u32 bone =
        0 <= index && index < i32(kWeaponAttachmentCount) ? m_Weapon_AttachmentBoneIndexes[index] : u32(-1);
    Puppet* weaponPuppet = newWeapon->puppet() ? newWeapon->puppet()->puppetOfKind(kind_) : nullptr;  // vt+0x94(+0x288)

    if (weaponPuppet && ai.SKL_BoneExists(skeleton_, bone) != 0) {
        weaponLink_ = ai.TBL_LinkCreate(table_, bone, weaponPuppet->object);

        // FUN_103004A0 on the identity (DAT_1035C090): a uniform scale
        const f32 scale = debugWeaponScale_ / m_Debug_Scale;
        Gear::Mat4 offset = Gear::Mat4::identity();
        offset.m[0] = offset.m[5] = offset.m[10] = scale;
        ai.TBL_LinkOffsetSet(table_, weaponLink_, &offset);
    }

    newWeapon->attachTo(this);  // vt+0x12C(this)
    weapon_ = newWeapon;
}

#ifdef ZD_VR
void Puppet::weaponLinkBreak() {
    if (weaponLink_ == -1) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.TBL_LinkExists(table_, weaponLink_) != 0) ai.TBL_LinkDestroy(table_, weaponLink_);
    weaponLink_ = -1;
}

bool Puppet::weaponBoneGet(const Weapon_Entity& weapon, Gear::Mat4& matrix) const {
    const i32 index = weapon.attachIndex();
    if (!skeleton_ || index < 0 || index >= i32(kWeaponAttachmentCount)) return false;
    const u32 bone = m_Weapon_AttachmentBoneIndexes[index];
    if (g_AIFunctionTable->SKL_BoneExists(skeleton_, bone) == 0) return false;
    g_AIFunctionTable->SKL_GlobalGet(skeleton_, bone, &matrix);
    return true;
}
#endif

bool Puppet::hasAction(i32 action, bool withItems) const {
    // 0x10272F90
    MDF* kit = actions_.kit();
    if (!kit) return true;

    const bool exists = g_AIFunctionTable->ACT_ActionExists(kit, action) != 0;
    if (!withItems) return exists;

    return exists && 0 < g_AIFunctionTable->ACT_ActionItemsNbGet(kit, action);
}

bool Puppet::wallContact(Gear::Vec3& normal, Gear::Vec3& speed) const {
    // 0x102727A0
    if (!g_AIFunctionTable->DYN_HasWallReport(dyn_)) return false;

    g_AIFunctionTable->DYN_ReportGetV(dyn_, 0, 0, kReportFieldNormal, &normal);
    g_AIFunctionTable->DYN_ReportGetV(dyn_, 0, 0, kReportFieldSpeed, &speed);

    return true;
}

bool Puppet::canFall() const {
    // 0x10272BA0
    const u32 flags = customFlags();
    if (category(3)) return false;

    if (flags & kCustomFlagProtected) {
        if (!actions_.notPlaying(actions_.action()) || actions_.b2()) return false;
    }

    return true;
}

}  // namespace Rabbids
