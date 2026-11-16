#include "Rabbids/Gameplay/Hazards/radar_jammer.h"

#include <algorithm>

#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Reflection/Tuning.h"

namespace Rabbids {

RadarJammer::RadarJammer(const reflx::View& values) : AI_Paffable(values, kClassName) {
    const Tuning t(values, kClassName);
    health_ = t.f("m_JammerHealth");
    radius_ = t.f("m_JamRadius");  // [I, T284] the m_DebugRadius field is omitted
}

void RadarJammer::reset() {
    // 0x1017D290: the paffable reset and tracked sound item 0.
    AI_Paffable::reset();
    jammerSounds_.init(object);
    jammerSounds_.playItem(0, true, nullptr, 0, false, i64(0xFFFFFFFFu));
}

void RadarJammer::update1(f32 dt) {
    // 0x1017D0F0
    AI_Paffable::update1(dt);
    PlayerManager* players = PlayerManager::instance();
    DRCManager* drc = DRCManager::instance();
    if (!players || !drc) return;

    const Gear::Vec3 source = object->posGet();
    for (u32 i = 0; i < 4; ++i) {
        const Player* player = players->player(i);
        if (!player || player->state != 0 || !player->actor || player->actor->health() <= 0.0f) continue;
        const Gear::Vec3 at = player->actor->object->posGet();
        const f32 dx = source.x - at.x, dy = source.y - at.y;

        // 0x1017D184: the PC uses the jammer's Z itself (known bug #91).
        if (dx * dx + dy * dy + source.z * source.z <= radius_ * radius_) drc->jam(object, 3);
    }
}

void RadarJammer::onHit(const DamageInfo& paf) {
    // 0x1017D1F0
    health_ = std::max(0.0f, health_ - paf.damage);
    if (health_ != 0.0f) return;
    jammerSounds_.playItem(1, false, nullptr, 0, false, i64(0xFFFFFFFFu));
    jammerSounds_.trackedStop();
    g_AIFunctionTable->OBJ_DestroyRequest(object);
}

}  // namespace Rabbids
