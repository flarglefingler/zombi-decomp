// sharedLib::TriggerExec's Exec_SendPaf (docs/gameplay/flow/scripts.md 2, Exec_SendPaf; docs/gameplay/
// zombie_types.md 12.1): a script sends damage messages (pafs) to the objects it names or to those a
// zone or a sphere around its sender holds. The data's six calls are all mode 2: M15's SEQ_OnFire and
// SEQ_Default($DA9)_1 (the Front Gates' fire, type 0x200: a burn) and M04-M05's WP_SendFire_Helico.
#include <typeinfo>
#include <vector>

#include "rabbids/class_registration.h"
#include "rabbids/entity/entity.h"
#include "rabbids/interfaces.h"
#include "rabbids/paf.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/puppet/human_puppet.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/scripts/trigger_exec.h"

namespace sharedLib {

using namespace rabbids;

namespace exec {

namespace {

// SendPafParam's m_Mode (0x10022130)
constexpr i32 kModeTargets = 0;
constexpr i32 kModeMotionSphere = 1;
constexpr i32 kModeZoneOverlap = 2;

// A negative count of targets becomes 0x28 (0x10022130's clamp of both max-target fields)
constexpr i32 kDefaultMaxTargets = 0x28;

// FUN_102DB610 asked for two players, from the four slots
constexpr u32 kPlayerSlots = 4;
constexpr size_t kMaxPlayersHit = 2;

// DAT_1035C0E8: the paf's direction, always the world's up
constexpr core::Vec3 kUp{0.0f, 0.0f, 1.0f};

// What every paf of one run shares (the decoded SendPafParam, clamped)
struct Send {
    i32 damageType = 0;                          // m_damageType: the paf's type (0x200: a burn)
    f32 damage = 0.0f;                           // m_damage, below 0 becomes 0
    Entity* sender = nullptr;                    // the sender object's rabbids::Entity (0x1001AF10)
    core::Vec3 position;                         // the sender object's position, else zero
    std::vector<zd_OBJ*> excluded;               // m_AOEMotion_excludedList (modes 1 and 2)
};

// 0x10010780 on the object's rank-0 modifier: the paf's type is m_damageType, its direction DAT_1035C0E8,
// its impulse 0, no weapon (-1), a default body part (0x1001D380(0))
void send(const Send& s, zd_OBJ* target) {
    zd_MDF* modifier = g_AIFunctionTable->OBJ_MdfByRankGet(target, 0);
    zd_PafSend(modifier, u32(s.damageType), kUp, s.damage, 0.0f, s.sender, s.position, -1, 0, 0, zd_PafBodyPart{},
               nullptr);
}

// The excluded list (modes 1 and 2): an entry is the object itself, or an object whose rabbids::Puppet is of
// the same class as the candidate's (the class hashes at vt+0x20; [I] the C++ types here)
bool excluded(const Send& s, zd_OBJ* candidate) {
    for (zd_OBJ* entry : s.excluded) {
        if (entry == candidate) return true;
        const Puppet* entryPuppet = entry ? instanceOf<Puppet>(entry) : nullptr;
        const Puppet* candidatePuppet = instanceOf<Puppet>(candidate);
        if (entryPuppet && candidatePuppet && typeid(*entryPuppet) == typeid(*candidatePuppet)) return true;
    }

    return false;
}

void targets(const Send& s, const std::vector<zd_OBJ*>& list) {
    // Mode 0: each named object. One without a rabbids::Puppet (0x10140E70) gets the paf; a survivor's puppet
    // (rabbids::HumanPuppet, hash 0xFF9082F9) sends it to the first two players' first-person puppets instead,
    // whichever survivor it was; any other puppet (a zombie's) gets none
    for (zd_OBJ* object : list) {
        if (!object) continue;  // [I] the original hands the null object to OBJ_MdfByRankGet
        const Puppet* puppet = instanceOf<Puppet>(object);
        if (!puppet) {
            send(s, object);
            continue;
        }

        if (!dynamic_cast<const HumanPuppet*>(puppet)) continue;
        PlayerManager* manager = PlayerManager::instance();
        size_t hit = 0;
        for (u32 slot = 0; manager && slot < kPlayerSlots && hit < kMaxPlayersHit; ++slot) {
            zd_Player* player = manager->player(slot);
            if (!player || player->state != 0 || !player->actor) continue;
            ++hit;
            Puppet* actorPuppet = player->actor->puppet();
            Puppet* first = actorPuppet ? actorPuppet->puppetOfKind(0) : nullptr;
            if (first) send(s, first->object);
        }
    }
}

void motionSphere(const Send& s, zd_OBJ* senderObject, f32 radius, i32 maxTargets) {
    // Mode 1: the objects whose bodies a sphere of m_AOEMotion_Radius around the sender holds (the default
    // mask, the sender's own bodies ignored; 0x1001CE80 makes the query, 0x100244C0 runs it with the world 0
    // and the count), the paf sent once per returned hit
    physics::Interface& physics = *g_physics_Interface;
    physics::zd_QueryParams* params = physics.zd_QueryParamsNew();
    physics::zd_Sphere* sphere = physics.zd_SphereNew();
    const core::Vec3 centre = senderObject->zd_PosGet();

    sphere->zd_Set(&centre, radius);
    params->zd_IgnoreObject(senderObject);
    sphere->zd_Commit();
    params->zd_Commit();
    physics::zd_Result* result = physics.zd_OverlapSphereWorld(0, physics.zd_WorldGet(0), sphere, maxTargets, params);
    physics.zd_QueriesRun(0);
    for (i32 i = 0; result && i < result->zd_CountGet(); ++i) {
        zd_OBJ* object = result->zd_HitGet(i)->zd_ObjectGet();
        if (excluded(s, object)) continue;
        send(s, object);
    }

    if (result) physics.zd_ResultRelease(result);
    physics.zd_QueryParamsRelease(params);
    physics.zd_SphereRelease(sphere);
}

void zoneOverlap(const Send& s, zd_OBJ* senderObject, i32 maxTargets) {
    // Mode 2: the objects the sender's first ZDE zone overlaps (ZDE_OverlapSnPBvBvGetAllObj, no filter set: a
    // sender without a zone sends nothing, m_AOEZDE_MaxTargets of them at most). The excluded list read is the
    // motion one (+0x2C): m_AOEZDE_excludedList (+0x40) is read by nothing
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_MDF* zone = ai.OBJ_MDFGet(senderObject, 0x13, 0);
    if (!zone || maxTargets <= 0) return;
    std::vector<zd_OBJ*> found(size_t(maxTargets), nullptr);
    const i64 count = ai.ZDE_OverlapSnPBvBvGetAllObj(zone, found.data(), maxTargets);
    for (i64 i = 0; i < count; ++i) {
        if (excluded(s, found[size_t(i)])) continue;
        send(s, found[size_t(i)]);
    }
}

}  // namespace

i32 sendPaf(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1001BBE0 -> 0x10022130 {m_SenderPaf, m_damage, m_damageType, m_Mode, m_targets, m_AOEMotion_Radius,
    // m_AOEMotion_MaxTargets, m_AOEMotion_excludedList, m_AOEZDE_MaxTargets, m_AOEZDE_excludedList}
    // (SendPafParam 0x29290E4E, 0x50 bytes; 0x1001A600). Only the trigger's struct is read: the SCR stock
    // (0xA423B612) does nothing. Always 0
    const reflx::View* v = methodParams(p);
    if (!v) return 0;

    Send s;
    s.damageType = v->i32Field("m_damageType").value_or(0);
    s.damage = v->f32Field("m_damage").value_or(0.0f);
    if (s.damage < 0.0f) s.damage = 0.0f;
    f32 radius = v->f32Field("m_AOEMotion_Radius").value_or(0.0f);
    if (radius < 0.0f) radius = 0.0f;
    i32 motionMax = v->i32Field("m_AOEMotion_MaxTargets").value_or(0);
    if (motionMax < 0) motionMax = kDefaultMaxTargets;
    i32 zoneMax = v->i32Field("m_AOEZDE_MaxTargets").value_or(0);
    if (zoneMax < 0) zoneMax = kDefaultMaxTargets;
    s.excluded = paramObjects(*v, "m_AOEMotion_excludedList");

    // The sender: its position and its entity, both only when its reference is valid (else zero and none)
    zd_OBJ* senderObject = paramObject(*v, "m_SenderPaf");
    if (senderObject) {
        s.sender = instanceOf<Entity>(senderObject);
        s.position = senderObject->zd_PosGet();
    }

    switch (v->i32Field("m_Mode").value_or(0)) {
        case kModeTargets:
            targets(s, paramObjects(*v, "m_targets"));
            break;
        case kModeMotionSphere:
            if (senderObject) motionSphere(s, senderObject, radius, motionMax);
            break;
        case kModeZoneOverlap:
            if (senderObject) zoneOverlap(s, senderObject, zoneMax);
            break;
        default:
            break;
    }

    return 0;
}

}  // namespace exec

}  // namespace sharedLib
