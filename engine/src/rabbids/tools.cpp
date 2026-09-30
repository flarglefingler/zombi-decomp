// Tools only, not in the original DLL: the zd_rabbids_ToolsGet export (abi/tools.h), which
// zd_player and zd_viewer use to stand in for the game flow and to show the gamecode's state.

#include "abi/tools.h"
#include "rabbids/cam_playable_actor_camera.h"
#include "rabbids/human_puppet_fps.h"
#include "rabbids/playable_actor.h"
#include "rabbids/player_manager.h"

namespace rabbids {

namespace {

class Tools final : public zd_RabbidsTools {
public:
    bool zd_PlayerCreate() override {
        PlayerManager* m = PlayerManager::instance();
        return m && m->createPlayer();
    }
    void zd_PlayerSpawn(const core::Mat4* start) override {
        if (PlayerManager* m = PlayerManager::instance()) m->spawn(*start);
    }
    void zd_PlayerTeleport(const core::Mat4* to) override {
        if (PlayerManager* m = PlayerManager::instance()) m->teleport(*to);
    }
    bool zd_PlayerSpawned() override {
        const PlayerManager* m = PlayerManager::instance();
        return m && m->spawned();
    }
    zd_PlayerObjects zd_PlayerObjectsGet() override {
        zd_PlayerObjects o;
        if (const PlayerManager* m = PlayerManager::instance(); m && m->actor()) {
            o.actor = m->actor()->object;
            o.puppet = m->puppet()->object;
            o.camera = m->camera()->object;
        }
        return o;
    }
    bool zd_ActionHeld(u32 action) override {
        const PlayerManager* m = PlayerManager::instance();
        return m && m->held(action);
    }
    zd_PlayerState zd_PlayerStateGet() override {
        zd_PlayerState s;
        const PlayerManager* m = PlayerManager::instance();
        if (!m || !m->actor()) return s;
        const PlayableActor& a = *m->actor();
        const HumanPuppetFPS& p = *m->puppet();
        s.behaviour = a.behaviour();
        s.gait = p.gait();
        s.pitch = p.pitch();
        s.stamina = a.stamina();
        s.staminaLow = a.staminaLow();
        s.breathItem = a.breathSounds().item;
        s.breathInstance = a.breathSounds().instances.empty() ? 0 : a.breathSounds().instances[0];
        s.wallBumped = a.wallBumped();
        s.roll = p.roll();
        s.groundTimer = p.groundTimer();
        s.airTime = p.airTime();
        s.landingTime = p.landingTime();
        s.torchOn = a.flashLightOn();
        s.torchHighBeam = a.flashLightHighBeam();
        s.torchBattery = a.flashLightBattery();
        s.torchFactor = a.flashLightFactor();
        s.action = p.actions().action();
        s.animSpeed = p.animationSpeed();
        return s;
    }
};

Tools g_tools;

}  // namespace

}  // namespace rabbids

extern "C" __attribute__((visibility("default"))) zd_RabbidsTools* zd_rabbids_ToolsGet() { return &rabbids::g_tools; }
