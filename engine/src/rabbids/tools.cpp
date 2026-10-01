// Tools only, not in the original DLL: the zd_rabbids_ToolsGet export (abi/tools.h), which
// zd_player and zd_viewer use to stand in for the game flow and to show the gamecode's state.

#include <cstdio>

#include "abi/tools.h"
#include "rabbids/ai_manager.h"
#include "rabbids/crouch_area.h"
#include "rabbids/door.h"
#include "rabbids/hud_active_text.h"
#include "rabbids/interactive_objects_manager.h"
#include "rabbids/local_time.h"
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
        s.behaviour = a.controllerState();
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
        std::snprintf(s.prompt, sizeof(s.prompt), "%s", zd_HudActiveText().c_str());
        if (const AIManager* am = AIManager::instance(); am && am->interactiveObjects())
            s.selectedObject = am->interactiveObjects()->selection(0).object;
        const PlayableActor& actor = *m->actor();
        if (const InteractiveTemplate* t = actor.currentTemplate()) s.interactionObject = t->object;
        if (const CrouchArea* c = actor.crouchArea()) s.crouchAreaObject = c->object;
        std::snprintf(s.behaviours, sizeof(s.behaviours), "%s", actor.behaviours().text().c_str());
        return s;
    }
    i32 zd_DoorsGet(zd_DoorState* out, i32 max) override {
        const PlayerManager* m = PlayerManager::instance();
        if (!m) return 0;
        i32 n = 0;
        for (const Door* d : m->doors()) {
            if (n >= max) break;
            zd_DoorState& s = out[n++];
            s.object = d->object;
            s.state = d->state();
            s.flags = d->flags();
            s.angle = d->openAngle();
            s.progress = d->progress();
            s.direction = d->direction();
            s.enabled = d->callback().enabled();
            s.locks = i32(d->locks().size());
            s.lockedMask = d->lockedMask();
            s.fieldBind[0] = d->fieldBind(0);
            s.fieldBind[1] = d->fieldBind(1);
            s.unstickRuns = d->zd_unstick().runs;
            s.unstickFound = d->zd_unstick().found;
            s.unstickPlaced = d->zd_unstick().placed;
        }
        return n;
    }

    void zd_LocalSecondSet(i32 second) override { rabbids::zd_LocalSecondSet(second); }

    i32 zd_CommodesGet(zd_CommodeState* out, i32 max) override {
        const PlayerManager* m = PlayerManager::instance();
        if (!m) return 0;
        i32 n = 0;
        for (const Door* d : m->doors())
            for (const DoorBlocker& l : d->locks()) {
                if (l.type() != 5 || n >= max) continue;
                zd_CommodeState& s = out[n++];
                s.door = d->object;
                s.commode = l.blocker();
                s.on = l.on();
                s.active = l.active();
                s.offered = l.offered();
                s.enabled = l.callback().enabled();
                s.inUse = l.callback().inUse();
            }
        return n;
    }
};

Tools g_tools;

}  // namespace

}  // namespace rabbids

extern "C" __attribute__((visibility("default"))) zd_RabbidsTools* zd_rabbids_ToolsGet() { return &rabbids::g_tools; }
