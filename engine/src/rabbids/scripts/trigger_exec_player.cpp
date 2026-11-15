// sharedLib::TriggerExec's execs on the players: the torch's script modes, a scripted action and
// a sound on a player (docs/gameplay/flow/scripts.md 2).
#include <cmath>
#include <cstdio>
#include <memory>

#include "rabbids/behaviours/behaviour_manager.h"
#include "rabbids/behaviours/player/behaviour_player_action.h"
#include "rabbids/flow/flow_log.h"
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
        if (zd_Player* player = pm->player(slot); player && player->state == 0 && player->actor) first = player;
    if (!first) return 0;
    first->actor->switchFlashLightMode(type);

    return 1;
}

i32 resetPlayerHealthAndFlashLight(ai::Model*, const reflx::zd_MethodParams*) {
    // 0x1001BB50 -> 0x10021F30 (no parameters read): the first active player's actor (0x102DB610: state 0
    // with an actor) gets its health back to its maximum (vt+0xE0(0x10255240(0), 0, 0)), its battery
    // (+0xEC0) to 99 and its torch count to 99 (0x100E2650): PlayableActor::refill, the body of
    // 0x1001E290. 1; 0 without one.
    PlayerManager* pm = PlayerManager::instance();
    for (u32 slot = 0; pm && slot < 4; ++slot) {
        zd_Player* player = pm->player(slot);
        if (player && player->state == 0 && player->actor) {
            player->actor->refill();
            return 1;
        }
    }

    return 0;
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
        const bool nonzero =
            std::fabs(direction.x) > 1e-7f || std::fabs(direction.y) > 1e-7f || std::fabs(direction.z) > 1e-7f;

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
    if (forceTo != 0)
        puppet->steeringControlSet(0, 1);
    else
        puppet->steeringControlSet(1, 0);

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

i32 shakeCamOfPlayer(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1001BC70 -> 0x10022A00 {playerId, animation, duration}: the SCR stock's words 0 and 4
    // and its float at +0x14, else the trigger's struct (class 0x21CEB97F, cached at the
    // trigger's +0x70); 0 without parameters. With that player's actor (0x102DB320), its camera
    // action list takes the animation on channel 8 for the duration, duplicates allowed
    // (0x100E31B0(animation, 8, duration, 0)). 1 whether or not the player exists.
    u32 id = 0;
    i32 animation = 0;
    f32 duration = 0.0f;

    if (const auto stock = methodStock(p); !stock.empty()) {
        id = stockWord(stock, 0);
        animation = i32(stockWord(stock, 4));
        duration = stockFloat(stock, 0x14);
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        id = u32(v->i32Field("playerId").value_or(0));
        animation = v->i32Field("animation").value_or(0);
        duration = v->f32Field("duration").value_or(0.0f);
    }

    constexpr i32 kScriptChannel = 8;
    if (PlayableActor* actor = playerActor(id)) {
        actor->shakeAdd(animation, kScriptChannel, duration, false);

        zd_FlowEvent e{zd_FlowEvent::kNote};  // (tools)
        std::snprintf(e.text, sizeof(e.text), "shake cam of player %u: animation %d for %.3f s", id, animation,
                      f64(duration));
        zd_FlowLogAdd(e);
    }

    return 1;
}

i32 teleportObjectToPlayerBone(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1001BE80 -> 0x10023600, TeleportObjectToPlayerBoneParam (class 0x915DA8BB, registration
    // 0x10027590: m_Object +0, m_Bone +8, m_RotationOffset +0xC, m_PositionOffset +0x18). The SCR
    // stock holds the object at +0x28, the bone at +4, the vector the body uses at +0x50 and the
    // other one at +0x5C. 0 without parameters, the object, player 0 or its puppet.
    //
    // The body reads only m_PositionOffset (its local at -0x18; m_RotationOffset's, at -0x24, is
    // written and never read): scaled by -pi/180 it's the three angles, and the scaled values
    // are then the offset along the bone's axes (docs/known-bugs.md #217). Both vectors are
    // zero in the two shipped cues.
    zd_OBJ* object = nullptr;
    u32 bone = 0;
    core::Vec3 offset;

    if (const auto stock = methodStock(p); !stock.empty()) {
        object = stockObject(stock, 0x28);
        bone = stockWord(stock, 4);
        offset = {stockFloat(stock, 0x50), stockFloat(stock, 0x54), stockFloat(stock, 0x58)};
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        object = paramObject(*v, "m_Object");
        bone = u32(v->i32Field("m_Bone").value_or(0));
        offset = v->vec3Field("m_PositionOffset").value_or(core::Vec3{});
    }

    if (!object) return 0;

    // Player 0 (0x102DBCF0(0), the manager's +0x10C8), its actor's puppet (+0xBC) of kind 0
    PlayableActor* actor = playerActor(0);
    HumanPuppet* puppet = actor ? actor->puppet() : nullptr;
    Puppet* body = puppet ? puppet->puppetOfKind(0) : nullptr;

    if (!body) return 0;

    // The bone's world matrix, the puppet's object's without that bone (0x10273E30)
    core::Mat4 boneMatrix;
    body->boneMatrixGet(bone, &boneMatrix);

    constexpr f32 kMinusDegrees = -0.017453292f;  // DAT_1031CAD4
    const f32 angle[3] = {offset.x * kMinusDegrees, offset.y * kMinusDegrees, offset.z * kMinusDegrees};

    // The matrix's rows in the DLL's memory are its axes and its translation: Mat4::m in fours
    core::Mat4 out = boneMatrix;  // 0x1000C8C0
    f32* axisX = &out.m[0];
    f32* axisY = &out.m[4];
    f32* axisZ = &out.m[8];
    f32 turned[3];

    // About X: Z' = Z cos - Y sin (kept aside), Y = Z sin + Y cos
    f32 c = std::cos(angle[0]);
    f32 s = std::sin(angle[0]);
    for (int i = 0; i < 3; i++) {
        turned[i] = axisZ[i] * c - axisY[i] * s;
        axisY[i] = axisZ[i] * s + axisY[i] * c;
    }

    // About Y: Z = Z' cos + X sin, X' = X cos - Z' sin (kept aside)
    c = std::cos(angle[1]);
    s = std::sin(angle[1]);
    for (int i = 0; i < 3; i++) {
        const f32 x = axisX[i] * c - turned[i] * s;
        axisZ[i] = turned[i] * c + axisX[i] * s;
        turned[i] = x;
    }

    // About Z: Y = Y cos - X' sin, X = X' cos + Y sin
    c = std::cos(angle[2]);
    s = std::sin(angle[2]);
    for (int i = 0; i < 3; i++) {
        const f32 y = axisY[i];
        axisY[i] = y * c - turned[i] * s;
        axisX[i] = turned[i] * c + y * s;
    }

    // The translation moved along the bone's own axes by the same scaled values
    for (int i = 0; i < 3; i++)
        out.m[12 + i] += boneMatrix.m[4 + i] * angle[1] + boneMatrix.m[i] * angle[0] + boneMatrix.m[8 + i] * angle[2];

    object->zd_MatrixSetM44(&out);  // the object's vt+0x40
    return 1;
}

}  // namespace exec

}  // namespace sharedLib
