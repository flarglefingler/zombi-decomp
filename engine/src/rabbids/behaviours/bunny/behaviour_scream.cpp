#include "rabbids/behaviours/bunny/behaviour_scream.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "rabbids/behaviours/bunny/behaviour_play_generic.h"
#include "rabbids/bunny/ai_spawner_template.h"
#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/class_registration.h"
#include "rabbids/entity/entity_command.h"
#include "rabbids/interfaces.h"
#include "rabbids/msvc_algorithm.h"
#include "rabbids/managers/enemy_manager.h"
#include "rabbids/paf.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"

namespace rabbids {

namespace {
// 0x10092E90 then 0x10091DB0(generic, 0, 0, −1): the table's behaviour 0x3E (or the default),
// started at once (0x10253F60) into `h`
void playGeneric(Actor& on, zd_BehaviourHandle& h, i32 generic) {
    std::unique_ptr<zd_Behaviour> b = on.behaviourTable().create(0x3E);
    if (!b) b = std::make_unique<zd_BehaviourPlayGeneric>();
    if (auto* p = dynamic_cast<zd_BehaviourPlayGeneric*>(b.get())) p->configure(generic, false, false, -1);
    on.startDirect(h, std::move(b));
}

// 0x10090330: the reference's object's actor
Entity* targetEntity(zd_OBJRef* ref) { return zd_EntityOfRef(ref); }
}  // namespace

void zd_BehaviourScream::enter(bool resumed) {
    // 0x100AD010
    sub_.release();
    if (resumed) {
        target_ = nullptr;
        return;
    }

    playGeneric(*owner_, sub_, 0x20003A);
    phase_ = 0;
    if (auto* zombie = dynamic_cast<BunnyActor*>(owner_))  // 0x100987C0
        if (BaseEnemy_Puppet* p = zombie->body()) p->effects().screamBurstStart();
}

i32 zd_BehaviourScream::update(f32, bool abort) {
    // 0x100AD230
    if (abort) return kAborted;
    if (!target_ || !g_AIFunctionTable->SCR_ObjRefResolve(target_)) return kFailed;
    Entity* target = targetEntity(target_);
    if (!target) return kFailed;
    i32 result = kRunning;
    bool signal = false;

    if (phase_ == 0) {
        if (sub_.ended()) {  // 0x100A14D0
            if (sub_.succeeded()) {  // 0x100A1460
                playGeneric(*owner_, sub_, 0x20003B);
                phase_ = 1;
            } else {
                sub_.release();
                result = kFailed;
            }
        }
    } else if (phase_ == 1) {
        if (!sub_.ended()) {
            // The cry's hit window: its first puppet's list 1001 live (+0x144)
            const Puppet* p = owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr;
            signal = p && p->hitSignal();
        } else {
            signal = sub_.succeeded();
            result = signal ? kDone : kFailed;
            sub_.release();
        }

        if (!screamed_ && signal) {
            screamed_ = true;
            scream();
        }
    }

    // Facing and looking at the target (0x10259FC0.., 0x1025A4E0 twice, 0x1025B880)
    zd_EntityCommand c;
    c.sight.entity(target);
    c.look.entity(target);
    owner_->commandSubmit(c);

    return result;
}

void zd_BehaviourScream::exit(bool aborted) {
    // 0x100AD130
    if (aborted)  // 0x100987E0
        if (auto* zombie = dynamic_cast<BunnyActor*>(owner_))
            if (BaseEnemy_Puppet* p = zombie->body()) p->effects().screamBurstStop();
    if (!sub_.null() && !sub_.ended()) sub_.kill(false);  // 0x10097990(.., 0)
    sub_.release();
}

void zd_BehaviourScream::scream() {
    // 0x100AD230's scream
#pragma clang fp contract(off)
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    if (!zombie) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // His listed spawners (0x100AD8C0); one of them gone: nothing at all
    std::vector<zd_OBJ*> list;
    if (!zombie->screamerSpawners(list)) return;
    u32 n = zombie->screamerSpawnCount();  // +0x56C m_Screamer_NbZombiToSpawn
    if (n < list.size()) {
        // The nearest him first (0x100ACE50 over 0x100AC580: MSVC's sort, an introsort whose
        // insertion sort takes 32 entries or fewer, rabbids/msvc_algorithm.h), by the 3D distance
        // to his object
        const core::Vec3 at = zombie->object->zd_PosGet();
        auto distance = [&](zd_OBJ* o) {
            const core::Vec3 p = o->zd_PosGet();
            const f32 dz = p.z - at.z, dy = p.y - at.y, dx = p.x - at.x;
            return std::sqrt(dy * dy + dx * dx + dz * dz);
        };

        zd_MsvcSort(list.begin(), list.end(), [&](zd_OBJ* a, zd_OBJ* b) { return distance(a) < distance(b); });
    } else {
        n = u32(list.size());
    }

    // The first n copied at their spawner's position (OBJ_DuplicatePosSet) and applied (vt+0x6C),
    // marked a screamer's (+0x16C), kept (0x100AD830), while his copies are fewer than his maximum
    for (u32 i = 0; i < n; i++) {
        if (!(zombie->screamerCopyCount() < zombie->screamerMax())) break;
        zd_OBJ* model = list[i];
        const core::Vec3 pos = model->zd_PosGet();
        zd_OBJ* copy = ai.OBJ_DuplicatePosSet(model, &pos);

        if (!copy) continue;
        ai.OBJ_ControlApplySet(copy, 1);
        if (AI_Spawner_Template* s = instanceOf<AI_Spawner_Template>(copy)) s->screamerSpawnSet();  // 0x100931F0
        zombie->screamerCopyAdd(copy);
    }

    // The sleepers within m_Screamer_AwakeSleepersRadius (the enemy manager's 0x10291D10, 2D) whose
    // first puppet lies (category 6) wake (0x100963E0)
    if (EnemyManager* m = EnemyManager::instance())
        for (Actor* a : m->actorsWithin(zombie->object->zd_PosGet(), zombie->screamerAwakeRadius())) {
            const Puppet* first = a->puppet() ? a->puppet()->puppetOfKind(0) : nullptr;
            if (!first || !first->category(6)) continue;
            if (auto* b = dynamic_cast<BunnyActor*>(a)) b->sleeperWake();
        }

    // The first player (0x102DB610): a paf 0x200000, no damage, from the screamer, along the screamer to the
    // player, at his position, on his first puppet's object (OBJ_MdfByRankGet(0), 0x10010780)
    PlayableActor* pa = nullptr;
    if (PlayerManager* pm = PlayerManager::instance())
        for (int i = 0; i < 4 && !pa; i++)
            if (zd_Player* p = pm->slot(i); p && p->state == 0 && p->actor) pa = p->actor;
    if (!pa) return;
    const core::Vec3 pp = pa->object->zd_PosGet();
    const core::Vec3 sp = zombie->object->zd_PosGet();
    const core::Vec3 dir{pp.x - sp.x, pp.y - sp.y, pp.z - sp.z};
    const Puppet* first = pa->puppet() ? pa->puppet()->puppetOfKind(0) : nullptr;

    if (!first) return;
    zd_PafSend(ai.OBJ_MdfByRankGet(first->object, 0), 0x200000, dir, 0.0f, 0.0f, owner_, pp, -1, 0, 0, zd_PafBodyPart{},
               nullptr);
}

}  // namespace rabbids
