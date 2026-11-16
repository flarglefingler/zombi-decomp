// rabbids::BunnyActor's radar jammer (docs/gameplay/zombie_types.md 8): the damage that sends her
// away, her teleport points and draws, the torch's flicker (and every other zombie's clearing it),
// whether the enemy manager still counts her.

#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Library/random.h"

namespace rabbids {

void BunnyActor::healthSet(f32 value, bool head, bool notify) {
    // 0x10097500 (vt+0xE0): a jammer adds every loss that doesn't kill to +0xCBC; then the Actor's
    // (0x10255280); a loss that kills takes its sonar entry out of the players list's (0x101F12C0)
#pragma clang fp contract(off)
    if (m_RadarJammer_Enabled && value < health() && 0.0f < value) jammerDamage_ = (health() - value) + jammerDamage_;
    const f32 before = health();
    Actor::healthSet(value, head, notify);
    if (0.0f < before && health() <= 0.0f) sonar_.unregister();
}

bool BunnyActor::jammerTeleportDue() const {
    // 0x100B2540: alive and at least m_JammerDamageBeforeTeleport (+0x484) taken since the last
    return 0.0f < health() && m_JammerDamageBeforeTeleport <= jammerDamage_;
}

std::vector<OBJ*> BunnyActor::jammerPointObjects() const {
    // 0x100A5E40: a copy of the teleport points (+0xCB0). [I] Each the level's object of its key
    // (the tuning's references), left out when it doesn't resolve
    std::vector<OBJ*> out;
    for (u32 key : jammerPoints_)
        if (OBJ* o = g_ai_EngineInterface->levelObjectGet(key)) out.push_back(o);

    return out;
}

void BunnyActor::jammerDrawsAfterTeleport() {
    // 0x100A5F00: the next reappearance's and re-attack's random parts (+0xCC8, +0xCCC), two draws
    // of the table
    m_JammerTimeBeforeReappearingMaxRand = g_zd_RandomTable.next() * m_JammerTimeBeforeReappearing[1];
    m_JammerTimeBeforeReAttaquingMaxRand = g_zd_RandomTable.next() * m_JammerTimeBeforeReAttaquing[1];
}

bool BunnyActor::jammerAlive() const {
    // 0x10098320: a jammer whose death isn't handled yet (+0xCC3)
    return m_RadarJammer_Enabled && !jammerDeathHandled_;
}

void BunnyActor::jammerTorchUpdate(PlayableActor& player, f32 d, f32 dt) {
    // vt+0x50's part (0x10094640), `d` the distance to the player
#pragma clang fp contract(off)
    if (!m_RadarJammer_Enabled || jammerDeathHandled_) {
        // Every other zombie (and a jammer whose death is handled) clears the player's jammer
        // curve (+0xEB8 −1; its clock 0 when one was set): docs/known-bugs.md #90
        player.jammerCurveClear();
        return;
    }

    // Within her radius (0x100982E0: m_RadarJammer_Radius while her death isn't handled), the DRC manager's
    // jamming with her object and type (0x102AC2E0, called twice)
    if (d < m_RadarJammer_Radius) {
        if (DRCManager* drc = DRCManager::instance()) {
            drc->jam(object, m_JammerType);
            drc->jam(object, m_JammerType);
        }
    }

    if (d <= m_JammerRadiusNotToFlick) {
        player.jammerCurveClear();  // 0x10096300
    } else if (!player.jammerCurveRunning()) {  // 0x10097A20
        // Her flicker's clock (+0xCD4); past m_JammerTimeBetween2Flick plus its draw (+0xCD0): a new
        // draw (0x10013170(0, MaxRand)) and one of the three curves by the generator (0x100962C0)
        jammerFlickClock_ = jammerFlickClock_ + dt;
        if (m_JammerTimeBetween2Flick[0] + m_JammerTimeBetween2FlickMaxRand < jammerFlickClock_) {
            jammerFlickClock_ = 0.0f;
            m_JammerTimeBetween2FlickMaxRand = (m_JammerTimeBetween2Flick[1] - 0.0f) * g_zd_RandomTable.next() + 0.0f;
            player.jammerCurveStart(randomRange(0, 3));
        }
    } else {
        jammerFlickClock_ = 0.0f;
    }
}

}  // namespace rabbids
