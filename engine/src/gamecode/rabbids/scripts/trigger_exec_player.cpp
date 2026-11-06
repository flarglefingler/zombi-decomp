// sharedLib::TriggerExec's execs on the players: the torch's script modes, a scripted action and
// a sound on a player (docs/gameplay/flow/scripts.md 2).
#include <memory>
#include <cmath>

#include "rabbids/behaviours/behaviour_manager.h"
#include "rabbids/behaviours/player/behaviour_player_action.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/scripts/trigger_exec.h"
#include "rabbids/vector.h"

namespace sharedLib {

using namespace rabbids;

namespace exec {

i32 switchPlayerFlashLightMode(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1001BDF0 -> 0x10022F90 {m_FlashLightType}: the SCR stock's word 0, else the trigger's
    // struct (0xB8CC131E, 0x1001A7F0); 0 without parameters. The active players' actors
    // (0x102DB610, at most 4): none, 0; else the first one's torch mode (the jump table at
    // 0x1002307C, PlayableActor::switchFlashLightMode) and 1, a type past 23 included
    i32 type = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        type = i32(stockWord(stock, 0));
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        type = v->i32Field("m_FlashLightType").value_or(0);
    }
    PlayerManager* pm = PlayerManager::instance();
    zd_Player* first = nullptr;
    for (u32 slot = 0; pm && slot < 4 && !first; ++slot)
        if (zd_Player* player = pm->player(slot); player && player->state == 0 && player->actor)
            first = player;
    if (!first) return 0;
    first->actor->switchFlashLightMode(type);
    return 1;
}

namespace {
// 0x102DB320: slot `id` (below 4) active with a game player: that player's actor (+0x44)
PlayableActor* playerActor(u32 id) {
    PlayerManager* pm = PlayerManager::instance();
    zd_Player* player = pm && id < 4 ? pm->player(id) : nullptr;
    return player ? player->actor : nullptr;
}
}  // namespace

i32 startPlayerAction(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1001BD30 -> 0x10022D20 {m_PlayerId, m_ActionId}: the SCR stock's words 0 and 4, else the
    // trigger's struct (0x1001A2E0); 0 without parameters. With that player's actor (0x102DB320),
    // 0x100242E0: behaviour 0x23 from its table (0x1025D300; without the table's slot a bare
    // object of the same class, vtable 0x1031A89C) with the action at +8, started directly
    // (0x10253F60). 1 whether or not the player exists.
    u32 id = 0;
    i32 action = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        id = stockWord(stock, 0);
        action = i32(stockWord(stock, 4));
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        id = u32(v->i32Field("m_PlayerId").value_or(0));
        action = v->i32Field("m_ActionId").value_or(0);
    }
    if (PlayableActor* actor = playerActor(id)) {
        zd_BehaviourHandle h;
        actor->startDirect(h, std::make_unique<zd_BehaviourPlayerAction>(action));
    }
    return 1;
}

i32 forcePlayerMovesSet(ai::Model*, const reflx::zd_MethodParams* params) {
    // 0x1001B700 -> 0x1001FF30, ForcePlayerMoves (0x48BA4E85).
    // Event tracks call this every frame; they merge into +0x1010 rather
    // than moving or teleporting the actor directly.
    zd_OBJ* mover = nullptr;
    zd_OBJ* targeter = nullptr;
    bool onlyInFront = false;
    if (const auto stock = methodStock(params); !stock.empty()) {
        mover = stockObject(stock, 0x28);
        targeter = stockObject(stock, 0x2C);
        onlyInFront = (stockWord(stock, 0) & 0xFF) != 0;
    } else {
        const reflx::View* values = methodParams(params);
        if (!values) return 0;
        mover = paramObject(*values, "m_Object_Mover");
        targeter = paramObject(*values, "m_Object_Targeter");
        onlyInFront = values->boolField("m_Target_HeadLookAtOnlyWhenTargeterIsInFront").value_or(false);
    }
    PlayableActor* actor = playerActor(0);
    if (!actor || !actor->puppet()) return 0;

    zd_EntityCommand command;
    if (mover) {
        command.goToObject(mover, 0.0001f);  // 0x38D1B717
        command.speed.factor2(1.0f);
    }
    if (targeter) {
        command.sight.object(targeter);
        const core::Vec3 direction = targeter->zd_PosGet() - actor->eye();
        const core::Vec3 sight = actor->object->zd_SightGet();
        const bool nonzero = std::fabs(direction.x) > 1e-7f || std::fabs(direction.y) > 1e-7f ||
                             std::fabs(direction.z) > 1e-7f;
        if (!onlyInFront || (nonzero && core::dot(sight, direction) > 0.0f)) {
            command.look.direction(vecSlerp(actor->puppet()->look(), direction, 0.1f, true));  // 0x103006B0
        }
    }
    actor->zd_ForcedMoveSet(command);
    return 1;
}

i32 forcePlayerDyn(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1001B6D0 -> 0x1001FE40 {m_ForceTo}: the SCR stock's word 0, else the trigger's struct
    // (0x10019DF0); 0 without parameters. Player 0's actor (0x102DB320(0)) with a puppet (+0xBC)
    // whose vt+0x94(0) gives one: that puppet's steering (vt+0xD4, 0x1007EF50: its +0x304) gets
    // its control bit 0 (+0x1AC) cleared for a nonzero m_ForceTo, set for 0. Any control bit
    // switches the DYN's apply off and moves the object by the steering's velocity (0x1027FB50).
    // 1 when it was written, else 0.
    i32 forceTo = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        forceTo = i32(stockWord(stock, 0));
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        forceTo = v->i32Field("m_ForceTo").value_or(0);
    }
    PlayableActor* actor = playerActor(0);
    HumanPuppet* puppet = actor ? actor->puppet() : nullptr;
    // (vt+0x94(0), 0x10072400: kind 0 is the puppet itself)
    if (!puppet || puppet->puppetOfKind(0) != puppet) return 0;
    if (forceTo != 0) puppet->steeringControlSet(0, 1);
    else puppet->steeringControlSet(1, 0);
    return 1;
}

i32 startPlayersound(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1001BD60 -> 0x10022D90 {m_PlayerId, m_SoundId, m_soundBank}: the SCR stock's three words,
    // else the trigger's struct (class 0x3E44E9FC, cached at the trigger's +0x70); 0 without
    // parameters. With that player's actor, its puppet (+0xBC) plays the item from that kit
    // (0x10274F20, Entity::playItem). 1 whether or not the player exists.
    u32 id = 0;
    i32 sound = 0, bank = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        id = stockWord(stock, 0);
        sound = i32(stockWord(stock, 4));
        bank = i32(stockWord(stock, 8));
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        id = u32(v->i32Field("m_PlayerId").value_or(0));
        sound = v->i32Field("m_SoundId").value_or(0);
        bank = v->i32Field("m_soundBank").value_or(0);
    }
    if (PlayableActor* actor = playerActor(id)) actor->playItem(sound, bank);
    return 1;
}

}  // namespace exec

}  // namespace sharedLib
