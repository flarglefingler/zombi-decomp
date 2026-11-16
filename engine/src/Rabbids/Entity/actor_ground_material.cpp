// rabbids::Actor's ground material check (0x10255B50, docs/gameplay/zombies.md 5.10): the game
// material above, under and against an actor with m_GMat_Check (only PC_Actor's, the player's),
// the damage a surface does to it, and what the player's noise reads. The GMatManager's records
// (m_Materials) give the damage by material and the seconds to the next sample.
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Managers/gmat_manager.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Puppet/Puppet.h"

namespace Rabbids {

namespace {
constexpr u32 kSurfaceDamageType = 0x4000;  // 0x10254FF0's paf type, behaviour 0xD (0x10254890)
constexpr i32 kHumanType = 0x15;            // m_type 0x15: the player's actor (a human)

// DYN_ReportGetI: the wall reports (type mask 1), the newest, and its fields 201 (the layer-0
// material id) and 206 (the COB's modifier)
constexpr i64 kWallReports = 1, kReportMaterial = 201, kReportCob = 206;
}  // namespace

void Actor::groundMaterialUpdate(f32 dt) {
    // 0x10255B50. The surface above (0x10255CC0), under and against the actor (0x10255D80), each
    // sampled when its timer has run out, and the timers counted down otherwise
    if (!m_GMat_Check) return;
    GMatManager* gmat = GMatManager::instance();  // (DAT_1038D7B4 + 0x70)
    if (!puppet_) return;
    const Gear::Vec3 up{0.0f, 0.0f, 1.0f};              // DAT_1035C0E8
    const Gear::Vec3 down{-0.0f, -0.0f, -1.0f};         // the same, negated

    // The ray's start is the puppet's object's position (vt+0x18), the puppet's object ignored
    // (0x10272B50); the record is the list's, else the default one (0x102A8EB0)
    auto sample = [&](const Gear::Vec3& dir, OBJ*& hitObject) -> const GMatManager::Damage* {
        hitObject = nullptr;
        if (!gmat) return nullptr;
        const i32 material = gmat->materialRay(puppet_->object->posGet(), dir, puppet_->object, &hitObject);
        return gmat->damageRecord(material);
    };

    // The damage to this kind of actor: a human's (m_type 0x15), else a freak's
    auto damageOf = [&](const GMatManager::Damage& d) { return type() == kHumanType ? d.humans : d.freaks; };

    if (0.0f < gmatUpTimer_) {
        gmatUpTimer_ = gmatUpTimer_ - dt;
    } else {
        // 0x10255CC0: the ray up
        OBJ* hitObject = nullptr;
        if (const GMatManager::Damage* d = sample(up, hitObject)) {
            gmatDamage_ = damageOf(*d);
            gmatUpTimer_ = d->timer;
            if (0.0f < gmatDamage_) surfaceDamage(hitObject);
            gmatUp_ = d->id;
        } else {
            gmatUp_ = -1;
        }
    }

    if (0.0f < gmatDownTimer_) {
        gmatDownTimer_ = gmatDownTimer_ - dt;
    } else {
        // The ray down: the surface under the actor, which the player's noise reads (+0x2B8)
        OBJ* hitObject = nullptr;
        if (const GMatManager::Damage* d = sample(down, hitObject)) {
            gmatDamage_ = damageOf(*d);
            gmatDownTimer_ = d->timer;
            if (0.0f < gmatDamage_) surfaceDamage(hitObject);
            gmatDown_ = d->id;
        } else {
            gmatDown_ = -1;
        }
    }

    if (0.0f < gmatContactTimer_) {
        gmatContactTimer_ = gmatContactTimer_ - dt;
    } else {
        // 0x10255D80: the material of the DYN's newest wall report (0x10272AD0: DYN_ReportGetI
        // fields 201 and 206, the object of the COB's modifier) in the list only (0x102A8F30)
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        OBJ* hitObject = nullptr;
        i32 material = 0;

        if (puppet_->dyn()) {
            material = i32(ai.DYN_ReportGetI(puppet_->dyn(), 0, kWallReports, kReportMaterial));
            if (MDF* cob = reinterpret_cast<MDF*>(ai.DYN_ReportGetI(puppet_->dyn(), 0, kWallReports, kReportCob)))
                hitObject = ai.MDF_OwnerGet(cob);
        }

        if (const GMatManager::Damage* d = gmat ? gmat->damageRecordListed(material) : nullptr) {
            gmatDamage_ = damageOf(*d);
            gmatContactTimer_ = d->timer;
            if (0.0f < gmatDamage_) surfaceDamage(hitObject);
            gmatContact_ = d->id;
        } else {
            gmatContact_ = -1;
        }
    }
}

void Actor::surfaceDamage(OBJ* hitObject) {
    // 0x10254FF0: a paf of type 0x4000 with the sample's damage (+0x2AC), no direction or impulse,
    // from the entity of the object the sample hit (0x1001AF10, none for an object without one), at
    // the actor's position, weapon type -1 and an empty body-part record, to the rank-0 modifier of
    // the puppet's object (+0xBC): the actor's own Callback_Paf queues it (0x10254000)
    Entity* sender = hitObject ? instanceOf<Entity>(hitObject) : nullptr;
    MDF* target = g_AIFunctionTable->OBJ_MdfByRankGet(puppet_->object, 0);
    pafMessageSend(target, kSurfaceDamageType, {0.0f, 0.0f, 0.0f}, gmatDamage_, 0.0f, sender, object->posGet(), -1, 0,
                   0, DamageInfoBodyPart{}, nullptr);
}

}  // namespace Rabbids
