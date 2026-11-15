// Tools only, not in the original DLL: the zd_rabbids_ToolsGet export (abi/tools.h), which
// ZOMBI's headless mode and window use to stand in for the game flow and to show the gamecode's state.

#include <algorithm>
#include <array>
#include "rabbids/gpe/ladder.h"
#include "rabbids/gpe/mine_trap.h"
#include "rabbids/gpe/c4_wall/c4_wall.h"
#include "rabbids/gpe/mounted_weapon/mounted_weapon.h"
#include "rabbids/gpe/destructible.h"
#include "rabbids/projectiles/effect_explosion.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>

#include "abi/tools.h"
#include "rabbids/drc/door_picking/app_door_picking.h"
#include "rabbids/drc/digicode/app_digicode.h"
#include "rabbids/managers/ai_manager.h"
#include "rabbids/managers/aiming_help/aiming_help_manager.h"
#include "rabbids/managers/aiming_help/aiming_helper.h"
#include "rabbids/bunny/ai_spawner_template.h"
#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/behaviours/bunny/behaviour_path_move.h"
#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/bunny/bunny_controller.h"
#include "rabbids/bunny/bunny_puppet.h"
#include "rabbids/class_registration.h"
#include "rabbids/scripts/sequencer_ld.h"
#include "rabbids/drc/app_inventory.h"
#include "rabbids/drc/cctv/app_cctv.h"
#include "rabbids/drc/macro_map/app_macro_map.h"
#include "rabbids/drc/app_quest_items.h"
#include "rabbids/inventory/inventory.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/managers/characters_cycling_manager.h"
#include "rabbids/managers/enum_color_manager.h"
#include "rabbids/managers/enum_skin_set_manager.h"
#include "rabbids/managers/enemy_manager.h"
#include "rabbids/managers/interest_manager.h"
#include "rabbids/managers/shape_manager.h"
#include "rabbids/managers/weather_manager.h"
#include "rabbids/managers/ressources_manager.h"
#include "rabbids/gpe/crouch_area.h"
#include "rabbids/gpe/door.h"
#include "rabbids/flow/basic_global.h"
#include "rabbids/flow/developer_menus/debug_input.h"
#include "rabbids/flow/developer_menus/debug_text.h"
#include "rabbids/flow/flow_log.h"
#include "rabbids/flow/game_flow.h"
#include "rabbids/flow/player_zombie_spawner.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/gpe/interactive_bed.h"
#include "rabbids/gpe/workbench.h"
#include "rabbids/drc/workbench/app_workbench.h"
#include "rabbids/gpe/loot/ai_interactive_object_callback.h"
#include "rabbids/gpe/pickable_object.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/vfx/gore_log.h"
#include "rabbids/hud/hud.h"
#include "rabbids/hud/hud_element.h"
#include "rabbids/gpe/interactive_objects_manager.h"
#include "rabbids/local_time.h"
#include "rabbids/mat_anim_group.h"
#include "rabbids/missions/mission_manager.h"
#include "rabbids/paf.h"
#include "rabbids/camera/cam_playable_actor_camera.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/player/human_puppet_third/human_puppet_third.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/string_struct.h"
#include "rabbids/weapons/weapon_entity_hand_to_hand.h"
#include "rabbids/projectiles/effect_bullet_impact.h"
#include "rabbids/projectiles/projectile_base.h"
#include "rabbids/weapons/weapon_puppet.h"

namespace rabbids {

namespace {

// A puppet's water fields (docs/gameplay/water.md 3)
zd_WaterState waterState(const Puppet& p) {
    zd_WaterState w;
    w.inWater = p.inWater();
    w.deep = p.deepWaterFlag();
    w.depth = p.waterDepth();
    w.level = p.waterLevel();
    w.material = p.waterMaterial();
    w.ripple = p.zd_RippleHeld();
    w.deadRipple = p.zd_DeadRippleHeld();

    return w;
}

class Tools final : public zd_RabbidsTools {
public:
    bool zd_MountedWeaponGet(zd_OBJ* object, zd_MountedWeaponState* out) override {
        auto* weapon = instanceOf<MountedWeapon>(object);
        if (!weapon || !out) return false;
        weapon->zd_StateGet(out);
        return true;
    }

    bool zd_LadderGet(zd_OBJ* object, zd_LadderState* out) override {
        auto* ladder = instanceOf<Ladder>(object);
        if (!ladder || !out) return false;
        *out = {ladder->type(), ladder->down().enabled(), ladder->up().reachPosition()};
        return true;
    }

    bool zd_C4Get(zd_OBJ* object, zd_C4State* out) override {
        auto* wall = instanceOf<C4_Wall>(object);
        if (!wall || !out) return false;
        *out = {wall->exploded(), wall->available(), wall->promptEnabled(), wall->countdown(), wall->chargeObject()};
        return true;
    }

    bool zd_MineGet(zd_OBJ* object, zd_MineState* out) override {
        auto* mine = instanceOf<AI_MineTrap>(object);
        if (!mine || !out) return false;
        *out = {mine->trapState(), mine->playerSafe(), mine->pickupEnabled(), mine->fuse(), mine->pafRecords()};
        return true;
    }

    bool zd_DestructibleGet(zd_OBJ* object, zd_DestructibleState* out) override {
        auto* d = instanceOf<GPE_Destructible_Gen>(object);
        if (!d || !out) return false;
        d->zd_StateGet(out);
        return true;
    }

    bool zd_ExplosionGet(zd_OBJ* object, zd_ExplosionState* out) override {
        auto* e = instanceOf<Effect_Explosion>(object);
        if (!e || !out) return false;
        e->zd_StateGet(out);
        return true;
    }

    void zd_PlayerStartSet(const core::Mat4* start) override {
        if (PlayerManager* m = PlayerManager::instance()) m->zd_StartOverrideSet(start);
    }

    void zd_PlayerTeleport(const core::Mat4* to) override {
        if (PlayerManager* m = PlayerManager::instance()) m->teleport(*to);
    }

    bool zd_PlayerSpawned() override {
        const PlayerManager* m = PlayerManager::instance();
        return m && m->spawned();
    }

    void zd_AimSnapVector(const zd_AimSnapCase& c, f32 out[2]) override {
        std::array<AimingHelper::SnapBone, 4> bones;
        for (size_t k = 0; k < bones.size(); k++) {
            bones[k].id = c.boneId[k];
            bones[k].factor = c.boneFactor[k];
            bones[k].position = c.bonePosition[k];
        }

        core::Vec2 yawPitch;
        AimingHelper::snapVectorOf(&yawPitch, {c.point[0], c.point[1]}, c.view, bones, c.offsets, c.frame);
        out[0] = yawPitch.x;
        out[1] = yawPitch.y;
    }

    zd_PlayerObjects zd_PlayerObjectsGet() override {
        zd_PlayerObjects o;
        if (const PlayerManager* m = PlayerManager::instance(); m && m->actor()) {
            o.actor = m->actor()->object;
            o.puppet = m->puppet() ? m->puppet()->object : nullptr;  // (none until its spawn)
            o.camera = m->camera()->object;
        }

        return o;
    }

    zd_SurvivorLook zd_SurvivorLookGet() override {
        zd_SurvivorLook s;
        Universe* universe = Universe::instance();
        const SaveManager* saves = universe ? &universe->saves() : nullptr;
        const PlayerManager* pm = PlayerManager::instance();
        const PlayableActor* actor = pm ? pm->actor() : nullptr;

        if (saves) {
            s.index = saves->survivorIndex();
            s.family = saves->family();
            s.outfit = saves->kind();
            s.voiceIndex = saves->voice();
            if (const CharactersCyclingManager* ccm = CharactersCyclingManager::instance()) {
                s.voiceBank = ccm->soundBankWog(s.outfit, s.voiceIndex);
                if (const ai::Model* bank = ccm->soundBankObject(); bank && bank->object)
                    s.boundVoiceObject = bank->object->zd_SaveKeyGet();
            }
        }

        if (actor) {
            s.first = actor->puppetContextObject(0);
            s.third = actor->puppetContextObject(1);
            if (const Shape_Manager* shapes = s.first ? instanceOf<Shape_Manager>(s.first) : nullptr) {
                s.arms = shapes->partObjectGet(4);
                i32 upMat, upColor, lowMat, lowColor;
                bool hat;
                shapes->zd_LookGet(&s.firstSkinSet, &s.firstSkinColor, &upMat, &upColor, &lowMat, &lowColor, &hat);
                if (const CharactersCyclingManager* ccm = CharactersCyclingManager::instance()) {
                    if (const EnumSkinSetManager* sets = ccm->skinSets())
                        if (const EnumSkinSetManager::SkinSet* set = sets->find(s.firstSkinSet))
                            s.firstSkinHead = set->head;
                    if (const EnumColorManager* colors = ccm->colorManager(); colors && s.firstSkinColor)
                        s.firstSkinRgba = colors->color(s.firstSkinColor);
                }
            }

            if (const Shape_Manager* shapes = s.third ? instanceOf<Shape_Manager>(s.third) : nullptr) {
                s.head = shapes->headObject();
                s.accessory = shapes->accessoryObject();
                s.upper = shapes->partObjectGet(4);
                s.lower = shapes->partObjectGet(2);
                s.headId = shapes->headId();
                s.accessoryId = shapes->accessoryId();
                i32 upMat, upColor, lowMat, lowColor;
                bool hat;
                shapes->zd_LookGet(&s.skinSet, &s.skinColor, &upMat, &upColor, &lowMat, &lowColor, &hat);
            }
        }

        if (pm) {
            s.cine = pm->zd_CinePlayer();
            s.cineBagLevel = pm->zd_CineBackpackLevel();
            if (const Shape_Manager* shapes = s.cine ? instanceOf<Shape_Manager>(s.cine) : nullptr) {
                s.cineHead = shapes->headObject();
                s.cineAccessory = shapes->accessoryObject();
                s.cineHeadId = shapes->headId();
                s.cineBag = shapes->partObjectGet(8);
                s.cineUpper = shapes->partObjectGet(4);
                s.cineLower = shapes->partObjectGet(2);
                s.cineBagVisible = s.cineBag && s.cineBag->zd_ControlRenderGet();
            }
        }

        const zd_GameFlow* flow = zd_GameFlow::instance();
        const SaveManager::LastZombie* record = saves && flow ? saves->lastZombieForMap(flow->mapId()) : nullptr;
        if (record) {
            s.corpseInfected = record->infected;
            s.corpseBagLevel = record->backpackLevel;
            for (const PlayerZombieSpawner* sp : PlayerZombieSpawner::zd_All())
                if (const BunnyActor* corpse = sp->zombie()) {
                    if (const Puppet* body = corpse->puppet()) {
                        s.corpse = body->object;
                        if (const Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object)) {
                            s.corpseHead = shapes->headObject();
                            s.corpseAccessory = shapes->accessoryObject();
                            s.corpseUpper = shapes->partObjectGet(4);
                            s.corpseLower = shapes->partObjectGet(2);
                            s.corpseHeadId = shapes->headId();
                            i32 upMat, upColor, lowMat, lowColor;
                            bool hat;
                            shapes->zd_LookGet(&s.corpseSkinSet, &s.corpseSkinColor, &upMat, &upColor, &lowMat,
                                               &lowColor, &hat);
                            s.corpseBag = shapes->partObjectGet(8);
                            s.corpseTorch = shapes->torchObjectGet();
                            s.corpseBagVisible = s.corpseBag && s.corpseBag->zd_ControlRenderGet();
                            s.corpseTorchVisible = s.corpseTorch && s.corpseTorch->zd_ControlRenderGet();
                        }
                    }

                    break;
                }
        }

        return s;
    }

    bool zd_ActionHeld(u32 action) override {
        const PlayerManager* m = PlayerManager::instance();
        return m && m->held(action);
    }

    zd_PlayerState zd_PlayerStateGet() override {
        zd_PlayerState s;
        const PlayerManager* m = PlayerManager::instance();
        if (!m || !m->actor() || !m->puppet()) return s;  // (no puppet until the actor's spawn)
        const PlayableActor& a = *m->actor();
        const HumanPuppet& p = *m->puppet();

        // (the first-person puppet's own readings: the roll, the air and landing times)
        const HumanPuppetFPS* f = p.puppetOfType(1);
        s.behaviour = a.controllerState();
        s.gait = p.gait();
        s.pitch = p.pitch();
        s.stamina = a.stamina();
        s.staminaLow = a.staminaLow();
        s.breathItem = a.breathSounds().item;
        s.breathInstance = a.breathSounds().instances.empty() ? 0 : a.breathSounds().instances[0];
        s.wallBumped = a.wallBumped();
        s.anxiousItem = a.anxiousSounds().item;
        s.anxiousInstance = a.anxiousSounds().instances.empty() ? 0 : a.anxiousSounds().instances[0];
        s.roll = f ? f->roll() : 0.0f;
        s.handIkRuns = f ? f->handIkRuns() : 0;
        s.handIkGap = f ? f->handIkGap() : 0.0f;
        s.groundTimer = p.groundTimer();
        s.airTime = f ? f->airTime() : 0.0f;
        s.landingTime = f ? f->landingTime() : 0.0f;

        {
            const zd_PlayerController& c = a.controller();
            s.lookYaw = c.look().x;
            s.lookPitch = c.look().y;
            s.yawRate = c.yawRate();
            s.pitchRate = c.pitchRate();
            s.assistStrength = c.assist();
            s.assistBlend = c.assistBlend();
            s.assistStrafe = c.strafe();
            s.assistTurnFactor = c.turnFactor();
            s.assistSnapTimer = c.snapTimer();
            s.assistSnapOn = c.snapOn();
            if (const AimingHelpManager* m = AimingHelpManager::instance()) {
                s.assistHelpers = i32(m->helperCount());
                if (const AimingHelper* t = m->best()) {
                    s.assistTarget = true;
                    s.assistDistance = t->distance();
                    s.assistRatio = t->ratio();
                }
            }
        }

        s.torchOn = a.flashLightOn();
        s.torchHighBeam = a.flashLightHighBeam();
        s.torchBattery = a.flashLightBattery();
        s.torchFactor = a.flashLightFactor();
        s.cinematicLocksInputs = m->cinematicLocksInputs();
        s.thirdPerson = a.flashLightThirdPerson();
        s.actionSet = m->actionSet();
        s.action = p.actions().action();
        s.shakeCount = i32(a.shakeCount());
        s.shakeAction = a.shakeFront();
        s.hitMarks = i32(a.hitMarkCount());
        s.hitCopies = i32(a.hitMarkCopyCount());
        s.vomiting = a.vomiting();
        s.vomitTime = a.vomitTime();
        if (const CAM_PlayableActorCamera* camera = a.camera(); camera && camera->object) {
            const ai::AIFunctionTable& table = *g_AIFunctionTable;
            if (zd_MDF* kit = table.OBJ_MDFGet(camera->object, 0xF, 0)) s.cameraKitAction = i32(table.ACT_CurGet(kit));
        }

        s.puppetKind = p.kind();
        s.puppetViews = p.viewportMask() & 0xF;
        s.animSpeed = p.animationSpeed();
        if (const zd_Hud* hud = zd_GameHud()) {
            std::string prompt;
            for (size_t i = 0; i < 4; i++)
                if (!hud->slot(i).empty()) prompt += (prompt.empty() ? "" : " / ") + hud->slot(i);
            std::snprintf(s.prompt, sizeof(s.prompt), "%s", prompt.c_str());
        }

        const InteractiveObjectsManager* iom = nullptr;
        if (const AIManager* am = AIManager::instance(); am && am->interactiveObjects()) {
            iom = am->interactiveObjects();
            s.selectedObject = iom->selection(0).object;
        }

        const PlayableActor& actor = *m->actor();

        // (+0xE40 stays after its interaction; a pickup's template goes with its object, so it's read
        // only while it's alive)
        if (const InteractiveTemplate* t = actor.currentTemplate(); t && actor.zd_CurrentTemplateAlive())
            s.interactionObject = t->object;
        if (const CrouchArea* c = actor.crouchArea()) s.crouchAreaObject = c->object;
        std::snprintf(s.behaviours, sizeof(s.behaviours), "%s", actor.behaviours().text().c_str());
        if (const Puppet* main = const_cast<HumanPuppet&>(p).puppetOfKind(0)) s.water = waterState(*main);
        s.water.lens = actor.zd_WaterScreenOn();
        s.water.lensTime = actor.zd_WaterScreenTime();
        s.health = actor.health();
        s.maxHealth = actor.maxHealth();
        s.dead = actor.dead();
        s.heartbeatItem = actor.heartbeatSounds().item;
        s.aiming = actor.aiming();
        s.actionSpeed = p.actions().speed();

        auto weapon = [&](const Weapon_Entity* w, zd_OBJ*& o, i32& state, i32& action, u32& shots, u32& reached) {
            if (!w) return;
            o = w->object;
            state = w->machine().leaf();
            action = w->puppet() ? w->puppet()->actions().action() : -1;
            shots = w->successfulShots();
            reached = w->entitiesHit();
            if (const auto* h = dynamic_cast<const Weapon_Entity_HandToHand*>(w); h && h->zd_lastSweep().valid) {
                const auto& sw = h->zd_lastSweep();
                s.sweep = true;
                s.sweepAxis = sw.axis;
                s.sweepCentre = sw.centre;
                s.sweepDirection = sw.direction;
                s.sweepRadius = sw.radius;
                s.sweepHalfLength = sw.halfLength;
                s.sweepLength = sw.length;
                s.sweepHits = sw.hits;
            }
        };

        weapon(actor.frontKick(), s.kickObject, s.kickState, s.kickPuppetAction, s.kickShots, s.kickEntitiesHit);
        weapon(actor.weaponInUse(), s.weaponObject, s.weaponState, s.weaponPuppetAction, s.weaponShots,
               s.weaponEntitiesHit);
        if (const Weapon_Entity* w = actor.weaponInUse(); w && w->puppet()) s.weaponPuppetObject = w->puppet()->object;
        if (const Weapon_Entity* w = actor.weaponInUse())
            if (const auto* wp = dynamic_cast<const Weapon_Puppet*>(w->puppet())) {
                for (int i = 0; i < 4; i++) s.weaponCartridges[i] = wp->zd_Cartridge(i);
                s.weaponCartridgeLeftShown = wp->zd_LeftShown();
                s.weaponCartridgeRightShown = wp->zd_RightShown();
            }

        if (const Weapon_Entity* w = actor.weaponInUse(); w && w->computePafOnShoot()) {
            s.weaponFireArm = true;
            s.weaponClip = w->clip();
            s.weaponClipCapacity = w->clipCapacity();
            s.weaponCategory = w->handlingCategory();
            s.weaponLevel = actor.player() ? i32(actor.player()->weaponLevel(u32(w->handlingCategory()))) : 0;
            s.weaponReserve = w->reserve();
            s.weaponFlags = actor.weaponFlags();
            s.reloadRequested = actor.reloadRequested();
            if (const HumanPuppetFPS* fp = actor.puppet() ? actor.puppet()->puppetOfType(1) : nullptr) {
                s.recoilGauge = fp->recoilGaugeNow();
                s.recoilGaugeAtShot = fp->recoilGaugeAtShot();
                s.recoilPitch = fp->recoilPitch();
                s.recoilYaw = fp->recoilYaw();
            }
        }

        return s;
    }

    i32 zd_BulletsGet(zd_BulletInfo* out, i32 max) override {
        i32 n = 0;
        for (const Projectile_Base::zd_Event& e : Projectile_Base::zd_EventsTake())
            if (n < max)
                out[n++] = {e.flight ? 2 : (e.impact ? 1 : 0),
                            e.object,
                            e.position,
                            e.dir,
                            e.speed,
                            e.life,
                            e.order,
                            e.velocity};

        return n;
    }

    i32 zd_ShotsGet(zd_ShotInfo* out, i32 max) override {
        i32 n = 0;
        for (const Weapon_Entity::zd_Press& p : Weapon_Entity::zd_PressesTake()) {
            if (n >= max) break;
            zd_ShotInfo& i = out[n++];
            i = zd_ShotInfo{};
            i.weapon = p.weapon ? p.weapon->object : nullptr;
            i.shot = p.shot;
            i.origin = p.origin;
            i.aim = p.aim;
            i.aimPoint = p.aimPoint;
            i.dir = p.dir;
            i.angle = p.angle;
            i.tilt = p.tilt;
            i.roll = p.roll;
            i.rayHits = p.rayHits;
            i.criticalBonus = p.criticalBonus;
            auto add = [&](const zd_ShotRecordInfo& r) {
                if (i.count < i32(std::size(i.records))) i.records[i.count++] = r;
            };

            if (!p.shot) {
                for (const zd_WeaponHit& h : p.hits) {
                    const Entity* e = h.entity.get();
                    for (const zd_HitEnvironment& env : h.environment)
                        add({nullptr, 0, -1, false, i32(i8(env.material)), env.position, env.normal, env.order, 0});
                    for (const zd_PafBodyPart& bp : h.parts)
                        add({e ? e->object : nullptr, bp.kind(), bp.part(), (bp.flags & 1) != 0, i32(bp.material),
                             bp.position, bp.normal, bp.count, 0});
                }
            } else {
                for (const zd_WeaponPafRecord& r : p.records)
                    add({r.entity ? r.entity->object : nullptr, r.entity ? r.part.kind() : 0,
                         r.entity ? r.part.part() : -1, r.entity && (r.part.flags & 1) != 0, i32(r.material),
                         r.position, r.normal, r.order, r.distance});
            }
        }

        return n;
    }

    bool zd_PlayerWeaponGive(u32 entityKey, i32 clip, i32 reserve) override {
        PlayerManager* m = PlayerManager::instance();
        return m && m->actor() && m->actor()->zd_WeaponGive(entityKey, clip, reserve);
    }

    void zd_PlayerSurfaceGet(i32* material, f32* noiseRadius) override {
        const PlayerManager* m = PlayerManager::instance();
        *material = m && m->actor() ? m->actor()->groundMaterial() : -1;
        *noiseRadius = -1.0f;
        if (const InterestManager* im = InterestManager::instance(); im && m && m->actor()) {
            const zd_OBJRef* self = g_AIFunctionTable->OBJ_ObjRefGet(m->actor()->object);
            for (const auto& [priority, s] : im->stimuli())
                if (s.type == 0x10 && s.emitter == self) *noiseRadius = s.radius;
        }
    }

    i32 zd_StimuliGet(zd_StimulusInfo* out, i32 max) override {
        i32 n = 0;
        for (const Weapon_Entity::zd_Stimulus& st : Weapon_Entity::zd_StimuliTake()) {
            if (n >= max) break;
            out[n++] = {st.position, st.type, st.timer, st.radius, st.priority};
        }

        return n;
    }

    void zd_PlayerPafSend(u32 type, f32 damage, i32 f2C, f32 fromDegrees) override {
        const PlayerManager* m = PlayerManager::instance();
        if (!m || !m->actor() || !m->puppet()) return;
        const HumanPuppet& p = *m->puppet();
        zd_MDF* target = g_AIFunctionTable->OBJ_MdfByRankGet(p.object, 0);
        core::Vec3 dir = p.sight();
        core::Vec3 pos = p.position();

        if (fromDegrees == fromDegrees) {
            // The sight turned clockwise by the angle (the flat sight; 0x10301500's convention)
            const core::Vec3 s = p.sight();
            const f32 a = fromDegrees * 0.017453292f;
            const core::Vec3 from{s.x * std::cos(a) + s.y * std::sin(a), s.y * std::cos(a) - s.x * std::sin(a), 0.0f};

            pos = {pos.x + from.x * 3.0f, pos.y + from.y * 3.0f, pos.z};
            dir = {-from.x, -from.y, 0.0f};
        }

        zd_PafSend(target, type, dir, damage, 0.0f, nullptr, pos, -1, f2C, 0, zd_PafBodyPart{}, nullptr);
    }

    // The living zombie nearest the player (its body), for the test switches
    const Puppet* nearestZombie() const {
        const BunnyActor* best = nearestZombieActor();
        return best ? best->puppet() : nullptr;
    }

    // ... and its actor
    const BunnyActor* nearestZombieActor() const {
        const PlayerManager* m = PlayerManager::instance();
        if (!m || !m->puppet()) return nullptr;
        const core::Vec3 at = m->puppet()->position();
        const BunnyActor* best = nullptr;
        f32 bestD = 0.0f;

        auto consider = [&](const BunnyActor* a) {
            if (!a || !a->puppet() || !a->alive()) return;
            const core::Vec3 p = a->puppet()->position();
            const f32 d = (p.x - at.x) * (p.x - at.x) + (p.y - at.y) * (p.y - at.y) + (p.z - at.z) * (p.z - at.z);
            if (!best || d < bestD) best = a, bestD = d;
        };

        for (const AI_Spawner_Template* sp : AI_Spawner_Template::zd_All())
            consider(sp->zombieObject() ? sp->zombie() : nullptr);

        // The enemy manager's live zombies too: a spawner a horde uses keeps only its last
        // (rabbids::AI_Horde)
        if (const EnemyManager* em = EnemyManager::instance())
            for (const EnemyManager::Enemy& e : em->alive())
                if (e.ref && g_AIFunctionTable->SCR_ObjRefResolve(e.ref)) consider(instanceOf<BunnyActor>(e.object));

        return best;
    }

    bool zd_ZombieReset(char* text, i32 size) override {
        BunnyActor* a = const_cast<BunnyActor*>(nearestZombieActor());
        if (!a) return false;
        auto flags = [&](char* out, size_t n) {
            std::snprintf(
                out, n,
                "explosive %d spitter %d super %d evolved %d screamer %d armour %u doctor %d rage %.2f hit %d loop %d",
                a->explosive(), a->spitter(), a->superZombie(), a->evolved(), a->screamer(), a->armoured(), a->d2e(),
                f64(a->rage()), a->hitReceived(), a->phasesLoop());
        };

        char before[256], after[256];
        flags(before, sizeof(before));
        a->zd_Reset();
        flags(after, sizeof(after));
        std::snprintf(text, size_t(size), "before: %s | after: %s", before, after);

        return true;
    }

    i32 zd_LootCallbacksGet(zd_LootCallbackState* out, i32 max) override {
        i32 n = 0;
        for (const AI_InteractiveObjectCallback* c : AI_InteractiveObjectCallback::zd_All()) {
            if (n >= max) break;
            zd_LootCallbackState& s = out[n++];
            s.object = c->object;
            s.enterSaved = c->enterCallback().savedAction();
            s.exitSaved = c->exitCallback().savedAction();
            s.enterPoint = c->enterCallback().globalPosition();
            s.exitPoint = c->exitCallback().globalPosition();
        }

        return n;
    }

    bool zd_GamerTagGet(char* text, i32 size) override {
        for (const PlayerZombieSpawner* sp : PlayerZombieSpawner::zd_All()) {
            const BunnyActor* a = sp->zombie();
            if (!a || !a->playerZombie()) continue;
            const zd_HudElement* e = a->gamerTag();
            const zd_Hud* hud = zd_GameHud();
            std::snprintf(text, size_t(size), "id %d name \"%s\" score %d made %d shown %d at %.2f,%.2f listed %zu",
                          a->gamerTagId(), a->gamerTagName().c_str(), a->gamerTagScore(), e ? 1 : 0,
                          e && (e->flags() & 1) ? 1 : 0, e ? double(e->x()) : -1.0, e ? double(e->y()) : -1.0,
                          hud ? hud->gamerTagCount() : size_t(0));

            return true;
        }

        return false;
    }

    bool zd_ZombiePafSend(u32 type, f32 damage, i32 weaponType, i32 part) override {
        const PlayerManager* m = PlayerManager::instance();
        if (!m || !m->actor() || !m->puppet()) return false;
        const Puppet* body = nearestZombie();
        if (!body) return false;
        const Puppet& p = *body;
        zd_MDF* target = g_AIFunctionTable->OBJ_MdfByRankGet(p.object, 0);
        core::Vec3 pos = p.position();

        if (const auto* e = dynamic_cast<const BaseEnemy_Puppet*>(&p)) pos = e->headPosition();
        zd_PafBodyPart record;
        if (part >= 0) {
            record.flags = zd_PafBodyPart::flagsOf(1, u8(part), true);
            record.position = pos;
            record.count = 1;
        }

        zd_PafSend(target, type, m->puppet()->sight(), damage, 20.0f, m->actor(), pos, weaponType, 0, 0, record,
                   nullptr);
        return true;
    }

    bool zd_ObjectPafSend(zd_OBJ* object, u32 type, f32 damage, i32 weaponType, i32 part) override {
        const PlayerManager* m = PlayerManager::instance();
        if (!object || !m || !m->actor() || !m->puppet()) return false;
        zd_MDF* target = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0);
        if (!target) return false;
        zd_PafBodyPart record;
        if (part >= 0) {
            record.flags = zd_PafBodyPart::flagsOf(1, u8(part), true);
            record.position = object->zd_PosGet();
            record.count = 1;
        }

        zd_PafSend(target, type, m->puppet()->sight(), damage, 0.0f, m->actor(), object->zd_PosGet(), weaponType, 0, 0,
                   record, nullptr);
        return true;
    }

    i32 zd_ScriptMethodCall(zd_OBJ* object, const char* className, i32 rank, const char* method, u32 argument,
                            u32 argument1, zd_OBJ* stockObject) override {
        // The binding of ai::Trigger (0x6DBA50: the object's rank-th AI modifier of the class, 0x102FE760: the
        // class registrator's method of the name), then the call with the SCR stock (0x6688B0)
        const u32 classId = reflx::hashName(className);
        zd_MDF* modifier = nullptr;
        for (i64 i = 0, found = 0; !modifier; i++) {
            zd_MDF* m = g_AIFunctionTable->OBJ_MDFGet(object, 0x45, i);
            if (!m) break;
            const char* name = g_ai_EngineInterface->zd_ModelClassNameGet(m);
            if (name && reflx::hashName(name) == classId && found++ == rank) modifier = m;
        }

        ai::Model* instance = modifier ? g_ai_EngineInterface->zd_ModelGet(modifier) : nullptr;
        if (!instance) return -2;
        const reflx::zd_Method* record =
            g_reflx_ClassRegistratorInterface->zd_MethodGet(classId, reflx::hashName(method));
        if (!record) return -3;
        std::array<u8, 0x8c> stock{};
        std::memcpy(stock.data(), &argument, sizeof(argument));
        std::memcpy(stock.data() + sizeof(argument), &argument1, sizeof(argument1));
        if (stockObject) {
            const u32 word = g_ai_EngineInterface->zd_ScrObjectWordGet(stockObject);  // the SCR object word at +0x28
            std::memcpy(stock.data() + 0x28, &word, sizeof(word));
        }

        const reflx::zd_MethodParams params{stock.data(), u32(stock.size()), 0xA423B612u, false};
        return record->function(instance, &params);
    }

    i32 zd_SequencerTriggersRun(zd_OBJ* object, i32 index, bool execution) override {
        const Sequencer_LD* sequencer = instanceOf<Sequencer_LD>(object);
        if (!sequencer) return -1;
        i32 passed = 0;
        for (size_t i = 0; i < sequencer->sequences().size(); i++) {
            const Sequencer_LD::Sequence& sequence = sequencer->sequences()[i];
            if (index < 0 ? sequence.complete : size_t(index) != i) continue;
            for (const ai::Trigger& trigger : execution ? sequence.execution : sequence.activation)
                if (trigger.hasMethod() && trigger.run() != 0) passed++;
        }

        return passed;
    }

    bool zd_ZombieOmniscientSet(zd_OBJ* spawner) override {
        for (const AI_Spawner_Template* sp : AI_Spawner_Template::zd_All()) {
            if (sp->object != spawner) continue;
            BunnyActor* a = sp->zombieObject() ? const_cast<BunnyActor*>(sp->zombie()) : nullptr;
            if (!a || !a->alive()) return false;
            a->omniscientSet(1, -1.0f);  // vt+0x150

            return true;
        }

        return false;
    }

    bool zd_ZombieSpawnerEvolvedSet(zd_OBJ* spawner) override {
        for (AI_Spawner_Template* sp : AI_Spawner_Template::zd_All()) {
            if (sp->object != spawner) continue;
            if (sp->zombieObject()) return false;
            sp->zd_EvolvedForCheckSet();
            return true;
        }

        return false;
    }

    bool zd_ZombieSpawnerRoamingRadiusSet(zd_OBJ* spawner, f32 radius) override {
        for (AI_Spawner_Template* sp : AI_Spawner_Template::zd_All()) {
            if (sp->object != spawner) continue;
            if (sp->zombieObject()) return false;
            sp->zd_RoamingRadiusForCheckSet(radius);
            return true;
        }

        return false;
    }

    bool zd_ZombieSpawnerItemAdd(zd_OBJ* spawner, i32 type, i32 count) override {
        for (AI_Spawner_Template* sp : AI_Spawner_Template::zd_All()) {
            if (sp->object != spawner) continue;
            if (sp->zombieObject()) return false;
            sp->zd_ItemForCheckAdd(type, count);
            return true;
        }

        return false;
    }

    i32 zd_PafsGet(zd_PafInfo* out, i32 max) override {
        i32 n = 0;
        for (const zd_Paf& paf : zd_PafsTake()) {
            if (n >= max) break;
            zd_PafInfo& i = out[n++];
            i = zd_PafInfo{};
            i.target = paf.target ? g_AIFunctionTable->MDF_OwnerGet(paf.target) : nullptr;
            const Entity* sender = paf.sender.get();
            i.sender = sender ? sender->object : nullptr;
            i.type = paf.type;
            i.damage = paf.damage;
            i.impulse = paf.impulse;
            i.pos = paf.pos;
            i.dir = paf.dir;
            i.weaponType = paf.weaponType;
            if (!paf.parts.empty()) {
                i.partFlags = paf.parts[0].flags;
                i.partNormal = paf.parts[0].normal;
                i.partMaterial = paf.parts[0].material;
            }
        }

        return n;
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
            for (const DoorBlocker& lock : d->locks())
                if (lock.type() == 9) s.keypadCode = lock.digicodeUnlockNumber();
            for (size_t i = 0; i < d->locks().size() && i < 4; i++) {
                const DoorBlocker& lock = d->locks()[i];
                zd_DoorState::Lock& l = s.lockInfo[i];
                l.type = lock.type();
                l.active = lock.active();
                l.on = lock.on();
                l.offered = lock.offered();
                l.enabled = lock.callback().enabled();
                std::snprintf(l.text, sizeof(l.text), "%s", lock.callback().text().text().c_str());
                std::snprintf(l.failText, sizeof(l.failText), "%s", lock.failText().text().c_str());
            }

            s.fieldBind[0] = d->fieldBind(0);
            s.fieldBind[1] = d->fieldBind(1);
            s.unstickRuns = d->zd_unstick().runs;
            s.unstickFound = d->zd_unstick().found;
            s.unstickPlaced = d->zd_unstick().placed;
        }

        return n;
    }

    void zd_LocalSecondSet(i32 second) override { rabbids::zd_LocalSecondSet(second); }
    void zd_CriticalRollForce(bool on) override { Weapon_Entity::zd_criticalRollForced = on; }

    i32 zd_FlowStateGet() override {
        const zd_GameFlow* flow = zd_GameFlow::instance();
        return flow ? flow->current() : -1;
    }

    bool zd_DebugMenuOpen() override {
        zd_GameFlow* flow = zd_GameFlow::instance();
        return flow && flow->debugMenuOpen();
    }

    void zd_DebugMenuKey(i32 button) override {
        if (button >= 0 && button < DebugInput::kCount) DebugInput::hostPress(DebugInput::Button(button));
    }

    bool zd_DebugMenuActive() override {
        const BasicGlobal* global = BasicGlobal::instance();
        return global && const_cast<BasicGlobal*>(global)->menus().active();
    }

    i32 zd_DebugTextGet(zd_DebugTextLine* out, i32 max) override {
        const std::vector<DebugTextLine>& lines = DebugText::lastFrame();
        i32 n = 0;
        for (const DebugTextLine& line : lines) {
            if (n >= max) break;
            out[n].x = line.x;
            out[n].y = line.y;
            out[n].argb = line.argb;
            std::snprintf(out[n].text, sizeof(out[n].text), "%s", line.text.c_str());
            ++n;
        }

        return n;
    }

    void zd_SaveServiceStart() override {
        if (Universe* u = Universe::instance()) u->saves().activate();
    }

    void zd_SaveServiceStep() override {
        if (Universe* u = Universe::instance()) u->saves().update();
    }

    bool zd_SaveServiceReady() override {
        Universe* u = Universe::instance();
        return u && u->saves().listed() && !u->saves().busy();
    }

    bool zd_SaveContinue(u32 slot) override {
        Universe* u = Universe::instance();
        return u && u->saves().continueLoad(slot);
    }

    bool zd_SaveDifficultyGet(bool* easy, bool* survivor) override {
        Universe* u = Universe::instance();
        if (!u) return false;
        *easy = u->saves().casual();
        *survivor = u->saves().survivorMode();

        return true;
    }

    void zd_TestChickenSet(bool on) override {
        if (Universe* universe = Universe::instance()) universe->saves().zd_TestChickenSet(on);
    }

    void zd_TestSurvivalSet(bool on) override {
        if (Universe* universe = Universe::instance()) universe->saves().zd_TestSurvivalSet(on);
    }

    void zd_TestSequenceDone(i32 map, u32 sequencerKey, u32 index) override {
        if (Universe* universe = Universe::instance()) universe->saves().zd_TestSequenceDone(map, sequencerKey, index);
    }

    void zd_TestActivatorDone(i32 map, u32 eventKey) override {
        if (Universe* universe = Universe::instance()) universe->saves().zd_TestActivatorDone(map, eventKey);
    }

    void zd_TestMissionPlayerTake() override {
        if (MissionManager* mm = MissionManager::instance()) mm->zd_TestPlayerTake();
    }

    bool zd_TestAreaChange(u32 state, i32 mapId) override {
        Universe* universe = Universe::instance();
        if (!universe || universe->gameFlow().current() != 0x14) return false;
        if (!universe->gameFlow().lifeEnded()) universe->saves().snapshot();
        universe->gameFlow().levelChange(state, mapId, 6, true);

        return true;
    }

    bool zd_BedUse(u32 objectKey) override {
        zd_OBJ* object = g_ai_EngineInterface ? g_ai_EngineInterface->zd_LevelObjectGet(objectKey) : nullptr;
        InteractiveBed* bed = object ? instanceOf<InteractiveBed>(object) : nullptr;
        PlayerManager* pm = PlayerManager::instance();

        return bed && pm && bed->zd_UseForCheck(pm->slot(0));
    }

    i32 zd_PlayerZombieLootTake() override {
        for (PlayerZombieSpawner* spawner : PlayerZombieSpawner::zd_All())
            if (BunnyActor* body = spawner->zombie()) return body->playerZombieLootTake();
        return 0;
    }

    void zd_TorchFull() override {
        if (PlayerManager* pm = PlayerManager::instance())
            if (PlayableActor* actor = pm->actor()) actor->flashLightLoad(true, 99.0f);
    }

    i32 zd_FlowEventsGet(zd_FlowEvent* out, i32 max) override {
        i32 n = 0;
        for (const zd_FlowEvent& e : zd_FlowLogTake()) {
            if (n >= max) break;
            out[n++] = e;
        }

        return n;
    }

    bool zd_MissionAct(i32 action, i32 mission, i32 objective) override {
        // The exec bodies' checks (rabbids/scripts/trigger_exec_missions.cpp) and calls
        MissionManager* mm = MissionManager::instance();
        if (!mm) return false;
        switch (action) {
            case 0:
                return mm->objective(mission, objective) && mm->activate(mission, objective);
            case 1:
                return mm->objective(mission, objective) && mm->hasPlayer() && mm->validate(mission, objective);
            case 2:
                return mm->missionSilence(mission);
            case 3:
                return mm->objectiveSilence(mission, objective);
            case 4:
                return mm->reset(mission);
            default:
                return false;
        }
    }

    bool zd_SubtitlesShow(bool show) override {
        Universe* u = Universe::instance();
        if (!u) return false;
        u->subtitlesOffSet(!show);
        return true;
    }

    void zd_InventoryStateSet(const zd_InventoryStateInfo* state) override {
        PlayerManager* m = PlayerManager::instance();
        if (!m) return;
        if (!state) {
            m->zd_InventoryStateSet(nullptr);
            return;
        }

        zd_InventoryLayout l;
        l.nbSlot = state->nbSlot;
        l.nbHolster = state->nbHolster;
        l.hotkeys = state->hotkeys;
        for (i32 i = 0; i < state->itemCount && i < 30; i++)
            l.items.push_back({state->items[i].type, state->items[i].count, state->items[i].countMax});
        l.currentItem = state->currentItem;
        m->zd_InventoryStateSet(&l);
    }

    bool zd_ProfileSelect(bool rebirth) override {
        Universe* u = Universe::instance();
        return u && u->saves().zd_TestProfileSelect(rebirth);
    }

    bool zd_InventoryItemGive(i32 type, i32 count, i32 countMax) override {
        // Exec_InventoryAddItem's body (0x10020C60; the save's 0x101BB530 first: [I] not mirrored)
        PlayerManager* m = PlayerManager::instance();
        PlayableActor* a = m ? m->actor() : nullptr;
        Inventory* inv = a ? a->inventory() : nullptr;

        if (!inv || !inv->fits(type, count)) return false;  // 0x1024A290
        inv->add(type, count, countMax, true);                // 0x1024A1C0
        return true;
    }

    bool zd_DrcLevelSet(i32 level) override {
        PlayerManager* m = PlayerManager::instance();
        zd_Player* gp = m ? m->slot(0) : nullptr;
        if (!gp) return false;
        gp->drcLevelSet(level);  // 0x1019A820

        return true;
    }

    zd_PlayerScore zd_PlayerScoreGet() override {
        zd_PlayerScore out;
        const PlayerManager* pm = PlayerManager::instance();
        const zd_Player* gp = pm ? pm->player(0) : nullptr;

        if (!gp) return out;
        out.present = true;
        out.score = gp->score;
        out.kills = gp->kills;
        out.deaths = gp->deaths;
        for (size_t i = 0; i < 6; i++) out.xp[i] = gp->weaponXp[i];

        return out;
    }

    zd_DrcInfo zd_DrcGet() override {
        zd_DrcInfo out;
        const DRCManager* d = DRCManager::instance();
        if (!d) return out;
        out.present = true;
        out.ready = d->ready();
        out.current = d->current();
        out.backpack = d->hasBackpack();
        out.prepperPad = d->hasPrepperPad();
        out.events = d->events();
        for (i32 i = 0; i < 5; i++) out.tutorials[i] = d->tutorialState(i);
        if (auto* app = dynamic_cast<const AppDoorPicking*>(d->applicationAt(17)); app && app->on()) {
            out.pickingPin = i32(app->zd_Pin());
            out.pickingGoal = app->zd_Goal();
            out.pickingAngle = app->zd_Angle();
            out.pickingTolerance = app->zd_Tolerance();
            out.pickingBlend = app->zd_Blend();
        }

        if (auto* app = dynamic_cast<const APPDigicode*>(d->applicationAt(29)); app && app->on()) {
            out.keypadDigits = app->zd_Digits();
            out.keypadAccepted = app->zd_Accepted();
        }

        PlayerManager* m = PlayerManager::instance();
        if (const zd_Player* p = m ? m->slot(0) : nullptr) {
            out.level = p->drcLevel;
            out.display = p->drcDisplay;
        }

        if (m) out.actionSet = m->actionSet();
        if (m) out.mouseHeld = m->zd_MouseHeld();
        if (m) {
            out.touchFlags = m->touchFlags();
            out.touchDown = m->touching();
            out.pointerShown = m->zd_PointerShown();
            out.zonesUsed = m->zonesUsed();
            out.touchX = m->zd_TouchPosition().x;
            out.touchY = m->zd_TouchPosition().y;
        }

        if (const AppInventory* inv = d->inventory()) {
            out.selection = inv->selection();
            out.dragged = inv->dragged();
            out.draggedLoot = inv->draggedLoot();
            out.trashShown = inv->trashShown();
            for (i32 i = 0; i < 4; i++) out.hotkeys[i] = inv->hotkey(i);
        }

        const PlayableActor* a = m ? m->actor() : nullptr;
        out.searching = a && a->isRunning(0x43);
        if (const APPQuestItems* q = d->questItems())
            for (i32 i = 0; i < APPQuestItems::kEntries; i++) out.quest[i] = {q->entry(i).type, q->entry(i).count};

        return out;
    }

    zd_WorkbenchInfo zd_WorkbenchGet(u32 benchKey) override {
        zd_WorkbenchInfo out;
        zd_OBJ* object = benchKey && g_ai_EngineInterface ? g_ai_EngineInterface->zd_LevelObjectGet(benchKey) : nullptr;
        if (const GPE_Workbench* bench = object ? instanceOf<GPE_Workbench>(object) : nullptr) {
            out.bench = true;
            out.benchOn = bench->on();
            out.benchEnded = bench->ended();
            out.prompt = bench->callback().offered();
        }

        const DRCManager* d = DRCManager::instance();
        if (const auto* app =
                d ? dynamic_cast<const APPWorkbench*>(d->applicationAt(DRCManager::kWorkbenchApplication)) : nullptr) {
            out.present = true;
            out.on = app->on();
            out.closeAsked = app->closeAsked();
            out.popup = app->zd_PopupShown();
            out.current = app->zd_Current();
            out.kitSelected = app->zd_KitSelected();
            out.popupChoice = app->zd_PopupChoice();
            out.carousel = app->zd_CarouselIndex();
            for (const APPWorkbench::zd_WeaponLine& w : app->zd_Weapons()) {
                if (out.weapons >= 13) break;
                out.weapon[out.weapons].type = w.type;
                for (int i = 0; i < 4; i++) out.weapon[out.weapons].states[i] = w.states[size_t(i)];
                out.weapons++;
            }

            for (const APPWorkbench::zd_KitLine& k : app->zd_Kits()) {
                if (out.kits >= 4) break;
                out.kit[out.kits++] = {k.index, k.icon, k.count, k.type, k.available};
            }
        }

        const PlayerManager* pm = PlayerManager::instance();
        const PlayableActor* actor = pm ? pm->actor() : nullptr;
        if (const Weapon_Entity* w = actor ? actor->weaponInHand() : nullptr) {
            out.handType = w->weaponType();
            for (u32 i = 0; i < WeaponPerkForUpdagrade::kPerks; i++)
                if (w->perks().perks[i].onWeapon) out.handPerks |= 1u << i;
            out.handDamage = w->damage();
            out.handTimer = w->shootAnimTimerBeforeSkip();
            out.handAngleIdle = w->openingAngleIdle();
            out.handAngleMove = w->openingAngleMove();
            out.handCapacity = w->clipCapacityNow();
            out.handClip = w->clip();
        }

        return out;
    }

    zd_MacroMapInfo zd_MacroMapGet() override {
        zd_MacroMapInfo out;
        DRCManager* d = DRCManager::instance();
        const APPMacroMap* m = d ? d->macroMap() : nullptr;

        if (!m) return out;
        out.present = true;
        out.travel = m->travel();
        out.quickView = m->quickView();
        out.travelling = m->travelling();
        out.popup = m->popupShown();
        out.popupChoice = m->popupChoice();
        out.currentPlace = m->currentPlace();
        out.selection = m->selection();
        out.destination = m->destination();
        out.scrollX = m->zd_Scroll().x;
        out.scrollY = m->zd_Scroll().y;
        out.shelter = m->zd_Shelter();
        for (i32 i = 0; i < APPMacroMap::kLevels; i++) {
            if (m->visited(i)) out.visited |= 1u << i;
            if (m->zd_Sewer(i)) out.sewers |= 1u << i;
            if (m->zd_ShelterFlag(i)) out.shelters |= 1u << i;
        }

        return out;
    }

    zd_CctvInfo zd_CctvGet() override {
        zd_CctvInfo out;
        const DRCManager* d = DRCManager::instance();
        const auto* app = d ? dynamic_cast<const APP_CCTV*>(d->applicationAt(27)) : nullptr;

        if (!app) return out;
        out.present = true;
        out.on = app->on();
        out.lettersUnlocked = app->lettersUnlocked();
        out.category = app->category();
        out.ward = app->ward();
        out.row = app->row();
        out.popup = app->popup();
        app->pictoFrames(out.pictoFrames);

        return out;
    }

    bool zd_ShortcutDiscover(i32 shortcutId) override {
        GameManager* gm = GameManager::instance();
        if (!gm) return false;
        gm->shortcutDiscover(shortcutId);  // 0x101B38D0
        return true;
    }

    zd_WeatherInfo zd_WeatherGet() override {
        zd_WeatherInfo out;
        if (const WeatherManager* w = WeatherManager::instance()) {
            out.present = true;
            out.covered = w->covered();
            out.target = w->state();
            out.value = w->value();
            out.outsideObjects = w->listCount(5);
            out.insideObjects = w->listCount(6);
            out.cone = w->coneValue();
            out.inside = w->insideValue();
            out.cameraRainSerial = w->cameraRainSerial();
            out.cameraRainRendered = w->cameraRainRendered();
            out.cameraRainActiveLayers = w->cameraRainActiveLayers();
            out.cameraRainGroups = w->cameraRainGroups();
            out.onLensEmitterMask = w->onLensEmitterMask();
            out.coneLightAlpha = w->coneLightAlpha();
            out.coneHeavyAlpha = w->coneHeavyAlpha();
            out.drcGate = w->drcGate();
            out.drcRendered = w->drcRainRendered();
            out.drcActiveLayers = w->drcRainActiveLayers();
            out.drcScale = w->drcRainScale();
            const PlayerManager* pm = PlayerManager::instance();
            const zd_Player* p0 = pm ? pm->player(0) : nullptr;
            if (const auto* third =
                    p0 && p0->actor ? dynamic_cast<const HumanPuppetThird*>(p0->actor->puppet()) : nullptr) {
                out.thirdFxRunning = 0;
                for (i32 i = 0; i < 3; i++) {
                    if (third->fxItemRunning(i)) out.thirdFxRunning |= 1 << i;
                    out.thirdFxKept[i] = i32(third->fxItemEffects(i));
                }
            }
        }

        return out;
    }

    bool zd_WeatherSet(i32 target) override {
        WeatherManager* w = WeatherManager::instance();
        if (!w || target < 0 || target > 2) return false;
        w->stateSet(target);
        return true;
    }

    zd_InventoryInfo zd_InventoryGet() override {
        zd_InventoryInfo out;
        const PlayerManager* m = PlayerManager::instance();
        const PlayableActor* a = m ? m->actor() : nullptr;
        const Inventory* inv = a ? a->inventory() : nullptr;
        const AppInventory* app = inv ? inv->application() : nullptr;

        if (!app) return out;
        out.present = true;
        out.nbSlot = app->slotCount();
        out.equipped = app->equipped();
        out.currentType = app->currentType();
        out.currentSlot = app->currentSlot();
        out.emptySlots = app->emptySlots();
        out.naked = app->naked();
        const DRCManager* d = DRCManager::instance();
        out.backpack = d && d->hasBackpack();
        for (i32 i = 0; i < AppInventory::kSlots; i++) {
            const AppInventory::Slot& sl = app->slot(i);
            out.slots[i] = {sl.type, sl.count, sl.countMax};
        }

        out.itemCount = inv->itemCount() < 64 ? inv->itemCount() : 64;
        for (i32 i = 0; i < out.itemCount; i++) out.items[i] = {inv->itemType(i), inv->itemObject(i)};
        return out;
    }

    i32 zd_GoreEventsGet(zd_GoreEvent* out, i32 max) override {
        i32 n = 0;
        for (const zd_GoreEvent& e : zd_GoreLogTake()) {
            if (n >= max) break;
            out[n++] = e;
        }

        return n;
    }

    i32 zd_MatAnimChannelSet(i32 target, i32 channel, bool on) override {
        const PlayerManager* m = PlayerManager::instance();
        if (!m || !m->actor() || !m->puppet()) return -1;
        matAnimPuppet_ = nullptr;
        matAnimLevels_.clear();
        matAnimChannel_ = channel;
        if (target == 0 || target == 2) {
            // Through the puppet's Shape_Manager's channel calls, as the gamecode makes them: the zombie's
            // as its decay's start does (0x10265D90: 0x102742D0(channel, 1, 0x7F), then 0x102742F0(channel,
            // 0x1C, 0)), the arms' as the player's close headshot does (0x100DC660: 0x1027B550(0xE, 1, 4),
            // then 0x1027B490(0xE, 0x1C, 0))
            Puppet* body = target == 0 ? const_cast<Puppet*>(nearestZombie()) : m->puppet();
            const Shape_Manager* sm = body ? instanceOf<Shape_Manager>(body->object) : nullptr;
            if (!sm) return -1;
            const u32 regions = target == 0 ? 0x7F : 4;
            body->channelSet(channel, on, regions);
            if (on) body->channelFloatSet(channel, 0x1C, 0.0f);
            matAnimPuppet_ = body;

            return sm->zd_ChannelEntries(channel, regions);
        }

        // The weapon in use's weapon puppet (vt+0x1D4, its +0xBC's vt+0x94(0), its object +0x1C), as
        // 0x100DC660 reaches it: 0x1005C470 with its calls, the level on (SetInt 0x10000001) and its clock
        // at 0 (SetFloat 0x1C); off, the switch alone (0x10010E20's). The levels matched are kept for the
        // reads.
        const Weapon_Entity* w = m->actor()->weaponInUse();
        const Weapon_Puppet* wp = w ? w->weaponPuppet(0) : nullptr;
        if (!wp) return -1;
        zd_OBJ* o = wp->object;
        std::vector<zd_MatAnimCall> calls{zd_MatAnimSetIntCall(0x10000001, on ? 1 : 0)};
        if (on) calls.push_back(zd_MatAnimSetFloatCall(0x1C, 0.0f));
        calls.push_back([this, o](i64 inst, i64 level) { matAnimLevels_.push_back({o, inst, level}); });

        return zd_MatAnimGroupApply(o, 0, channel, calls, false);
    }

    bool zd_MatAnimChannelGet(f32 out[3]) override {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        if (matAnimPuppet_) {
            // 0x10274290 -> 0x1027AB70: the channel's first entry whose object renders and whose level is on
            const Shape_Manager* sm = instanceOf<Shape_Manager>(matAnimPuppet_->object);
            if (!sm || !sm->zd_ChannelOn(matAnimChannel_)) return false;
            out[0] = matAnimPuppet_->channelFloatGet(matAnimChannel_, 0x1C);
            out[1] = matAnimPuppet_->channelFloatGet(matAnimChannel_, 0x1D);
            out[2] = matAnimPuppet_->channelFloatGet(matAnimChannel_, 0x1E);

            return true;
        }

        // As 0x1027AB70 reads one: the first level that's on (MATANIM_GetInt 0x10000001) of an object
        // that renders (OBJ_IsRender)
        for (const MatAnimLevel& l : matAnimLevels_) {
            if (!ai.OBJ_IsRender(l.object) || ai.MATANIM_GetInt(l.inst, l.level, 0x10000001) != 1) continue;
            out[0] = ai.MATANIM_GetFloat(l.inst, l.level, 0x1C);
            out[1] = ai.MATANIM_GetFloat(l.inst, l.level, 0x1D);
            out[2] = ai.MATANIM_GetFloat(l.inst, l.level, 0x1E);

            return true;
        }

        return false;
    }

private:
    // zd_MatAnimChannelSet's target: a puppet whose Shape_Manager's channel was switched, or the weapon's
    // levels its helper matched (the object, the instance and the level)
    Puppet* matAnimPuppet_ = nullptr;
    i32 matAnimChannel_ = 0;
    struct MatAnimLevel {
        zd_OBJ* object = nullptr;
        i64 inst = 0, level = 0;
    };

    std::vector<MatAnimLevel> matAnimLevels_;

public:
    i32 zd_ZombiesGet(zd_ZombieState* out, i32 max) override {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        i32 n = 0;
        for (const AI_Spawner_Template* sp : AI_Spawner_Template::zd_All()) {
            if (n >= max) break;
            zd_ZombieState& s = out[n++];
            s = zd_ZombieState{};
            s.spawner = sp->object;
            s.applied = ai.OBJ_IsApply(sp->object) != 0;
            s.status = sp->status();
            s.timer = sp->timer();
            s.delay = sp->delay();
            s.zombieType = sp->tuning().zombieType;
            if (const BunnyActor* a = sp->zombieObject() ? sp->zombie() : nullptr) zombieFill(s, a);
        }

        return n;
    }

    bool zd_ZombieInspect(zd_OBJ* object, zd_ZombieState* out) override {
        const BunnyActor* actor = instanceOf<BunnyActor>(object);
        if (!actor || !out) return false;
        *out = zd_ZombieState{};
        zombieFill(*out, actor);
        out->decaying = actor->decaying();
        out->keepCadaver = actor->keepCadaver();
        if (Puppet* puppet = actor->puppet()) {
            out->decayClock = puppet->channelFloatGet(0xB, 0x1C);
            out->decayOpacity = puppet->channelFloatGet(0xB, 0x1E);
            out->decayThreshold = puppet->channelFloatGet(0xB, 0x1D);
        }

        return true;
    }

    i32 zd_PlayerZombiesGet(zd_ZombieState* out, i32 max) override {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        i32 n = 0;
        for (const PlayerZombieSpawner* sp : PlayerZombieSpawner::zd_All()) {
            if (n >= max) break;
            zd_ZombieState& s = out[n++];
            s = zd_ZombieState{};
            s.spawner = sp->object;
            s.applied = ai.OBJ_IsApply(sp->object) != 0;
            if (const BunnyActor* a = sp->zombie()) zombieFill(s, a);
        }

        return n;
    }

    static void zombieFill(zd_ZombieState& s, const BunnyActor* a) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        {
            s.actor = a->object;
            s.actorApplies = ai.OBJ_IsApply(a->object) != 0;
            s.actorRank = i32(ai.OBJ_ApplyRankGet(a->object));
            s.health = a->health();
            s.maxHealth = a->maxHealth();
            s.registered = a->registered();
            s.speedCategory = a->speedCategory();
            if (const zd_BunnyController* c = a->controller()) {
                s.brainState = c->machine().leaf();
                if (const zd_BehaviourRecord* r = c->handle().record()) {
                    s.behaviour = r->behaviour ? r->behaviour->id() : -1;
                    s.behaviourFlags = r->flags;
                    if (auto* pm = dynamic_cast<const zd_BehaviourPathMove*>(r->behaviour.get())) {
                        s.pathOutcome = pm->outcome();
                        s.pathCrossing = pm->crossingState();
                        s.waypoint = pm->waypoint();
                    }
                }

                if (const Entity* t = c->target(false)) s.target = t->object;
                s.pointValid = c->pointValid();
                s.point = c->point();
                s.pointStimulus = c->pointStimulus();
                s.phase = c->phase();
            }

            const std::string bt = a->behaviours().text();
            std::snprintf(s.behaviours, sizeof s.behaviours, "%s", bt.c_str());
            s.perceived = a->perceived();
            s.slotFlags = a->slot(0).flags;
            s.slotTimer = a->slot(0).timer;
            s.detectorRun = a->detectorRun();
            if (const Entity* b = a->bestTarget(true, true)) s.bestTarget = b->object;
            s.rage = a->rage();
            s.maxSpeed = a->maxSpeed();
            if (const BaseEnemy_Puppet* bp = a->body()) {
                s.puppetSpeedCategory = bp->speedCategory();
                s.lookAtWeight = bp->lookAtWeight();
                s.lookType = bp->target().i4C;
                if (const auto* bunny = dynamic_cast<const BunnyPuppet*>(bp)) {
                    s.penetrationReach = bunny->penetrationReach();
                    s.penetrationShift = bunny->penetrationShift();
                }
            }

            s.hits = a->zd_lastHit().count;
            s.boltLootCount = a->boltLootCount();
            s.hanging = a->zd_Hanging();
            s.ropeVisible = a->zd_RopeObject() && ai.OBJ_IsRender(a->zd_RopeObject());
            s.underWaterCurtain = a->underWaterCurtain();
            if (const BaseEnemy_Puppet* body = a->body()) s.water = waterState(*body);
            if (const BaseEnemy_Puppet* body = a->body()) {
                s.stuckBolts = i32(body->effects().stuckProjectileCount());
                for (size_t i = 0; i < body->effects().stuckProjectileCount(); ++i) {
                    if (zd_OBJ* bolt = body->effects().stuckProjectileObject(i)) {
                        ++s.liveBolts;
                        if (ai.OBJ_IsRender(bolt)) ++s.visibleBolts;
                    }
                }

                s.rainChannel = body->effects().rainChannel();
                s.rainVisible = body->effects().rainVisible();
                s.rainFxCount = body->effects().rainFxCount();
                s.curtainOn = body->effects().curtainOn();
                s.curtainFxCount = body->effects().curtainFxCount();
                if (zd_OBJ* bolt = body->effects().stuckProjectileObject(0)) s.firstBoltPosition = bolt->zd_PosGet();
            }

            s.lastHitBone = a->zd_lastHit().bone;
            s.lastHitDamage = a->zd_lastHit().damage;
            s.lastHitLevel = a->zd_lastHit().level;
            s.lastHitDown = a->zd_lastHit().down;
            s.lastHitHeadshot = a->zd_lastHit().headshot;
            s.lastHitBehaviour = a->zd_lastHit().behaviour;
            s.lastHitGeneric = a->zd_lastHit().generic;
            s.lastHitFall = a->zd_lastHit().fall;
            s.lastHitFront = a->zd_lastHit().front;
            s.comboLevel = a->comboLevel();
            s.comboCount = a->comboCount();
            s.finishHimEnabled = a->finishHimOffered();
            s.jammer = a->jammer();
            s.jammerDamage = a->jammerDamageTaken();
            if (auto* body = dynamic_cast<BaseEnemy_Puppet*>(a->enemyPuppet())) {
                std::string hooks;
                for (const char* h : body->zd_EffectHooksTake()) hooks += (hooks.empty() ? "" : ", ") + std::string(h);
                std::snprintf(s.effects, sizeof(s.effects), "%s", hooks.c_str());
            }

            s.timeDead = a->timeDead();
            s.cheap = a->cheap();
            s.released = a->released();
            if (const EnemyManager* em = EnemyManager::instance()) {
                s.ragdollsAwake = em->ragdolls();
                s.ragdollMax = em->ragdollMax();
                s.deadCount = u32(em->dead().size());
                s.cadaverCount = u32(em->cadavers().size());
            }

            if (Puppet* rp = a->puppet()) {
                std::string cmds;
                for (const auto& [c, v] : rp->zd_RagdollCommandsTake()) {
                    char one[32];
                    std::snprintf(one, sizeof one, "%s0x%X(%.3f)", cmds.empty() ? "" : " ", u32(c), v);
                    cmds += one;
                }

                std::snprintf(s.ragdollCommands, sizeof(s.ragdollCommands), "%s", cmds.c_str());
                s.ragdollFlags = rp->zd_RagdollFlagsGet();
                rp->zd_RagdollBodies(s);
            }

            const Puppet* p = a->puppet();
            if (!p) return;
            s.puppet = p->object;
            s.puppetApplies = ai.OBJ_IsApply(p->object) != 0;
            s.puppetRank = i32(ai.OBJ_ApplyRankGet(p->object));
            s.position = p->position();
            s.sight = p->sight();
            s.action = p->actions().action();
            s.nodeAction =
                p->actions().kit() ? i32(ai.ACT_NodeActionGet(p->actions().kit(), 0, p->actions().node())) : -1;
            s.category = p->categoryCurrent();
            s.groundTimer = p->groundTimer();
            s.speed = p->animationSpeed();

            if (const Shape_Manager* m = instanceOf<Shape_Manager>(p->object)) {
                s.family = m->family();
                s.outfit = m->outfit();
                s.shape = m->shapeIndex();
                s.variant = m->variantIndex();
                s.head = m->headId();
                s.accessory = m->accessoryId();
                s.headObject = m->headObject();
                s.upperObject = m->partObjectGet(4);
                s.lowerObject = m->partObjectGet(2);
                m->zd_LookGet(&s.skinSet, &s.skinColor, &s.upBodyMat, &s.upBodyColor, &s.lowBodyMat, &s.lowBodyColor,
                              &s.hat);
                s.upSkinSub = m->partSubGet(4, 0);
                s.upClothSub = m->partSubGet(4, 1);
                s.lowSkinSub = m->partSubGet(2, 0);
                s.lowClothSub = m->partSubGet(2, 1);
            }
        }
    }

    i32 zd_LootsGet(zd_LootState* out, i32 max, bool* looting, i32* lootCount, i32 (*entries)[3]) override {
        const DRCManager* drc = DRCManager::instance();
        const AppInventory* app = drc ? drc->inventory() : nullptr;
        const AI_InteractiveObjectCallback* looted = app && app->looting() ? app->lootContainer() : nullptr;

        if (looting) *looting = app && app->looting();
        if (lootCount) *lootCount = app ? app->lootCount() : 0;
        if (entries)
            for (i32 i = 0; i < 8; i++) {
                const AppInventory::Slot s = app ? app->lootEntry(i) : AppInventory::Slot{};
                entries[i][0] = s.type;
                entries[i][1] = s.count;
                entries[i][2] = s.countMax;
            }

        i32 n = 0;
        for (const AI_InteractiveObjectCallback* c : AI_InteractiveObjectCallback::zd_All()) {
            if (n >= max) break;
            zd_LootState& s = out[n++];
            s.object = c->object;
            s.type = c->lootType();
            s.applied =
                c->modifier && g_AIFunctionTable->MDF_IsApply && g_AIFunctionTable->MDF_IsApply(c->modifier) != 0;
            s.enterOn = c->enterCallback().enabled();
            s.enterUse = c->enterCallback().inUse();
            s.exitOn = c->exitCallback().enabled();
            s.exitUse = c->exitCallback().inUse();
            s.parts = c->partsState();
            s.open = c->open();
            s.looted = c == looted;
            s.count = c->entryCount();
            s.dialogs = c->zd_DialogCount();
            s.dialogIndex = c->zd_DialogIndex();
            s.noMoreDialog = c->zd_NoMoreDialog();
            for (i32 i = 0; i < 8 && i < s.count; i++) {
                s.items[i][0] = c->item(i).type;
                s.items[i][1] = c->item(i).count;
            }
        }

        return n;
    }

    i32 zd_RessourcesGet(zd_RessourceState* out, i32 max, i32* areas, i32 maxAreas, i32* scanned, bool* dealt,
                         i32* place) override {
        const RessourcesManager* m = RessourcesManager::instance();
        *scanned = 0;
        *dealt = false;
        *place = -1;
        if (!m) return -1;
        *dealt = m->dealt();
        if (const DRCManager* drc = DRCManager::instance())
            if (const auto* mm = dynamic_cast<const APPMacroMap*>(drc->applicationAt(24))) *place = mm->currentPlace();
        i32 n = 0;
        for (const RessourcesManager::Weapon& w : m->weapons())
            if (n < max) out[n++] = {true, 1, w.type, w.mapId, w.area};
        for (const RessourcesManager::Item& i : m->items())
            if (n < max) out[n++] = {false, i.qty, i.type, i.mapId, i.area};
        for (const i32 a : m->scannedCapture())
            if (*scanned < maxAreas) areas[(*scanned)++] = a;

        return n;
    }

    i32 zd_PickupsGet(zd_PickupState* out, i32 max) override {
        i32 n = 0;
        for (const PickableObject* p : PickableObject::zd_All()) {
            if (n >= max) break;
            zd_PickupState& s = out[n++];
            s.object = p->object;
            s.type = p->inventoryType();
            s.count = p->capacityCount();
            s.countMax = p->capacityMax();
            s.picked = p->picked();
            s.applied =
                p->modifier && g_AIFunctionTable->MDF_IsApply && g_AIFunctionTable->MDF_IsApply(p->modifier) != 0;
            s.copy = p->object && g_AIFunctionTable->OBJ_IsDuplicated(p->object) != 0;
        }

        return n;
    }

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
