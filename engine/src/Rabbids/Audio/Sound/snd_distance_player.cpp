#include "Rabbids/Audio/Sound/snd_distance_player.h"

#include <cmath>

#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Triggers/methods.h"

namespace rabbids {

SND_DistancePlayer::SND_DistancePlayer(const reflx::View&) {}

void SND_DistancePlayer::update(f32) {
    // 0x10250DC0: the first active player's actor (0x102DB610) object's position, the origin
    // (DAT_1039A3B0) without one; the distance to this object's position as a float (SQRTPS)
    core::Vec3 player{};
    PlayerManager* pm = PlayerManager::instance();
    for (u32 slot = 0; pm && slot < 4; ++slot) {
        const Player* gamePlayer = pm->player(slot);
        if (gamePlayer && gamePlayer->state == 0 && gamePlayer->actor) {
            player = gamePlayer->actor->object->posGet();
            break;
        }
    }

    const core::Vec3 own = object->posGet();
    const f32 dy = player.y - own.y;
    const f32 dx = player.x - own.x;
    const f32 dz = player.z - own.z;
    const f32 distance = std::sqrt(dy * dy + dx * dx + dz * dz);

    g_slib_ai->instanceParamSet(0, kGlobalParameterId, distance);  // vt+0x88
}

void SND_DistancePlayer::startStop(i32 start) {
    // 0x10250D40
    if (start == 0) g_slib_ai->instanceParamSet(0, kGlobalParameterId, 0.0f);
    g_AIFunctionTable->OBJ_ControlApplySet(object, start);  // sign-extended: the DLL passes the int as an i64
}

namespace {
i32 computeStartStop(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_ComputeStartStop (0x10250D10 -> 0x10250D40) {m_Start} (class 0x2E0E9CE0, one integer): the SCR
    // stock's word 0, else the trigger's struct (0x10250C90); 0 without parameters; always 0 otherwise
    i32 start = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        start = i32(stockWord(stock, 0));
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        start = v->i32Field("m_Start").value_or(v->boolField("m_Start").value_or(false) ? 1 : 0);
    }

    if (auto* player = dynamic_cast<SND_DistancePlayer*>(instance)) player->startStop(start);
    return 0;
}

reflx::Method g_methods[] = {
    {"Exec_ComputeStartStop", 0, 0, &computeStartStop},  // 0x10250D10
};
}  // namespace

void SND_DistancePlayer::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
