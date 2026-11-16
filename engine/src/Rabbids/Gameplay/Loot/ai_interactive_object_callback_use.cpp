// rabbids::AI_InteractiveObjectCallback: the enter callback's delegates (the tests, the begin, the
// open), its end, the exit callback's close and the inventory's close (docs/gameplay/loot.md 4).
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"

#include <cmath>

#include "Rabbids/Zombies/base_enemy_puppet.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Zombies/BunnyPuppet/bunny_puppet.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/Dialogue/dialog_manager.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Gameplay/Loot/loot_trace.h"
#include "Rabbids/Gameplay/Scanner/scanner_pickable.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Flow/Missions/mission_manager.h"
#include "Rabbids/Puppet/human_puppet.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {

constexpr i32 kBody = 2, kPlayerBody = 9;
constexpr i32 kChest = 6;

bool body(i32 type) { return type == kBody || type == kPlayerBody; }

// A player's actor's first puppet (+0x44's +0xBC, vt+0x94(0)); null without
Puppet* playerPuppet(const Player* p) {
    if (!p || !p->actor || !p->actor->puppet()) return nullptr;
    return p->actor->puppet()->puppetOfKind(0);
}

// 0x1019A150: a player's actor's position. [I] Without an actor, zero (as door.cpp's)
core::Vec3 playerPosition(const Player* p) {
    return p && p->actor && p->actor->object ? p->actor->object->posGet() : core::Vec3{};
}

// The DRC manager's 0x102AC010: its backpack (+0x6D9) or the game flags' bit 6 (T18: 0)
bool backpack() {
    const DRCManager* drc = DRCManager::instance();
    return drc && drc->hasBackpack();
}

// 0x1001B0F0 then 0x101E0720: the object's scanner tag retired (+0xC3) and a zombie's marker out
void scannerMark(OBJ* object) {
    if (ScannerPickable* s = object ? instanceOf<ScannerPickable>(object) : nullptr) s->retireUnmark();
}

}  // namespace

bool AI_InteractiveObjectCallback::enterTest(Player* player) {
    // 0x101774D0: a body only, at the player's height (within 0.5 m) unless either is in water
    // deeper than 0.1
    if (!body(m_lootType)) return true;
    BunnyActor* bunny = instanceOf<BunnyActor>(object);  // 0x10049490
    if (!bunny) return true;
    Puppet* bp = bunny->puppet() ? bunny->puppet()->puppetOfKind(0) : nullptr;  // +0xBC vt+0x94(0)
    Puppet* pp = playerPuppet(player);
    if (!bp || !pp) return false;
    if (bp->waterDepthOver(0.1f)) return true;  // 0x10273F90
    if (pp->waterDepthOver(0.1f)) return true;
    const f32 z = playerPosition(player).z;

    return std::fabs(bunny->object->posGet().z - z) <= 0.5f;
}

bool AI_InteractiveObjectCallback::enterLastTest(Player* player) {
    // 0x101779D0: a body only: nothing (query mask 0x800) on the segment from 0.5 m above the body
    // to the player
    if (!body(m_lootType)) return true;
    BunnyActor* bunny = instanceOf<BunnyActor>(object);
    if (!bunny || !player) return true;
    const core::Vec3 p = playerPosition(player);
    const core::Vec3 b = bunny->object->posGet();
    const core::Vec3 origin{b.x, b.y, b.z + 0.5f};
    const core::Vec3 delta{p.x - b.x, p.y - b.y, p.z - b.z};
    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* params = phys.queryParamsNew();  // vt+0xF4
    physics::Ray* ray = phys.rayNew();                     // vt+0xBC

    ray->set(&origin, &delta);
    params->queryMaskSet(0x800, 0);  // (+0x10 / +0x14)
    physics::World* world = phys.worldGet(0);
    ray->commit();
    params->commit();
    physics::Result* result = phys.castRayWorld(0, world, ray, 1, params);
    phys.queriesRun(0);
    const bool hit = result && result->hasHit();  // vt+0x10
    if (result) phys.resultRelease(result);  // 0x1003C1F0
    phys.queryParamsRelease(params);
    phys.rayRelease(ray);

    return !hit;
}

bool AI_InteractiveObjectCallback::enterBegin(Player* player) {
    // 0x10177B70
    loot_trace::line("loot begin asked: object %08X (serial %u) type %d items %d backpack %d", object->saveKeyGet(),
                     object->debugSerialGet(), m_lootType, entryCount(), backpack() ? 1 : 0);
    if (!body(m_lootType)) return true;
    BunnyActor* bunny = instanceOf<BunnyActor>(object);

    // The refusals' end (LAB_10177D35): the callback's m_Angle 0 (+0x168), its use ended (vt+0xCC)
    // with `aborted`, the object's scanner tag marked
    auto refuse = [&](bool aborted) {
        loot_trace::line("loot begin REFUSED (aborted %d)", aborted ? 1 : 0);
        m_enterCallback->angleSet(0.0f);
        m_enterCallback->endUse(aborted);
        scannerMark(object);

        return false;
    };

    if (bunny) {
        if (backpack()) {
            // In water deeper than 0.1 (the body's or the player's): the water's search, 0x1000027,
            // and its end, 0x1000028; the camera's action set 0x2C0; no walk to the point
            Puppet* bp = bunny->puppet() ? bunny->puppet()->puppetOfKind(0) : nullptr;
            Puppet* pp = playerPuppet(player);
            if ((bp && bp->waterDepthOver(0.1f)) || (pp && pp->waterDepthOver(0.1f))) {
                m_enterCallback->genericActionSet(0x1000027);     // vt+0xF8
                m_exitCallback->savedActionSet(0x1000028);        // vt+0xFC
                m_enterCallback->cameraActionDefaultSet(0x2C0);   // +0xB4 (the template's +0x4C)
                m_enterCallback->reachPositionSet(false);         // +0x148
            }
        }

        if (entryCount() != 0 && bunny->fakePlayerZombie()) {
            // John Doe: everything handed over at once (0x10097C80), the prompt off and its user
            // forgotten (0x1015E130). [I] His items are still the record's, not this container's (T88)
            bunny->playerZombieLootTake();
            m_enterCallback->promptOff();

            return refuse(false);
        }

        if (bunny->jammer() && bunny->jammerNeedBooh() && !bunny->jammerFinished()) {
            bunny->jammerSearchedSet();  // +0xCC2
            loot_trace::line("loot begin REFUSED: a jammer that still needs her booh");
            return false;
        }
    }

    if (entryCount() != 0 && backpack()) {
        loot_trace::line("loot begin ACCEPTED");
        return true;
    }

    if (Puppet* pp = playerPuppet(player)) pp->playItem(0x37, 0);  // 0x10274F20(0x37, 0)
    if (emptyShown_) return false;
    emptyShown_ = true;
    m_enterCallback->userSet(player);  // +0x110
    m_enterCallback->timedTextShow(m_Text_Empty, 1.5f);  // 0x1015DF70
    m_enterCallback->userSet(nullptr);

    return refuse(true);
}

void AI_InteractiveObjectCallback::enterActivate() {
    // 0x10177D70
    loot_trace::line("loot activation: object %08X (serial %u) parts state %d open %d -> %s", object->saveKeyGet(),
                     object->debugSerialGet(), partsState_, open_ ? 1 : 0,
                     partsState_ == 0 ? "the container opens and the screen is asked"
                                      : "NO open and NO screen: the parts aren't still");
    if (partsState_ == 0) {
        sounds_.play(partsSound_, 2, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);  // item 2 on +0x5F8
        BunnyActor* bunny = instanceOf<BunnyActor>(object);
        bool water = false;
        if (Player* user = m_enterCallback->user()) {
            Puppet* pp = playerPuppet(user);
            water = pp && pp->waterDepthOver(0.1f);
        }

        if (water) {
            sounds_.play(searchSound_, 0x38, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
        } else if (!bunny) {
            sounds_.play(searchSound_, 0x34, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
        } else if (BunnyPuppet* bp = dynamic_cast<BunnyPuppet*>(bunny->body())) {
            bp->lootSoundStart();  // vt+0xA4, 0x1008D8E0
        }

        partsOpen();  // 0x10177E90
        DRCManager* drc = DRCManager::instance();
        if (!drc) {
            loot_trace::line("loot activation: NO DRC manager, no screen");
            return;
        }

        drc->lootOpen(this);  // 0x102AC8C0
    }

    if (BunnyActor* bunny = instanceOf<BunnyActor>(object)) bunny->playerCorpseSearched();  // 0x10177E6D
    if (!m_NoMoreDialogByMission) {
        dialogPlay();  // 0x10178420
        m_NoMoreDialogByMission = true;
    }
}

i32 AI_InteractiveObjectCallback::dialogPick() const {
    // 0x101B1B70 (its third argument 0: an active flag counts as well as a validated one)
    MissionManager* missions = MissionManager::instance();  // DAT_1039602C
    if (!missions) return -1;
    i32 pick = -1;
    for (size_t i = 0; i < m_DialogByMission.size(); i++) {
        const DialogByMission& d = m_DialogByMission[i];
        if (i == 0 && d.fromMission == 0) {
            pick = i32(i);
            continue;
        }

        s_mission* m = missions->mission(d.fromMission);  // 0x102E6B40
        if (!m || !(m->active || m->validated)) continue;  // +0x24, +0x25
        if (d.fromObjective != 0) {
            const s_objective* o = m->objective(d.fromObjective);  // 0x102E6DC0
            if (!o || !(o->active || o->validated)) continue;      // +0x38, +0x39
        }

        pick = i32(i);
    }

    return pick;
}

void AI_InteractiveObjectCallback::dialogPlay() {
    // 0x10178420
    if (dialogIndex_ >= i32(m_DialogByMission.size())) return;
    const i32 pick = dialogPick();
    if (pick == -1 || pick < dialogIndex_) return;

    // The index's entry, not the pick's
    if (DialogManager* dm = DialogManager::instance())
        dm->ownerPlay(object, 0, false, m_DialogByMission[size_t(dialogIndex_)].txdRank, -1, 0);  // 0x10298830
    dialogIndex_++;
    if (Universe* u = Universe::instance(); u && object)
        u->saves().dialogWrite(object->saveKeyGet(), u32(dialogIndex_));  // 0x101BFAF0
}

void AI_InteractiveObjectCallback::enterEnd(bool aborted) {
    // 0x10178400: the close when it isn't closing
    loot_trace::line("loot enter callback's end: aborted %d parts state %d", aborted ? 1 : 0, partsState_);
    if (partsState_ != 2) exitActivate();
}

void AI_InteractiveObjectCallback::exitActivate() {
    // 0x10177610
    loot_trace::line("loot exit callback's activation (the close): parts state %d items %d", partsState_,
                     int(m_itemsToLoot.size()));
    BunnyActor* bunny = instanceOf<BunnyActor>(object);
    if (partsState_ != 2) {
        if (!m_itemsToLoot.empty() || m_lootType == kChest) partsClose();
        if (!bunny)
            soundListStop(searchSound_);  // 0x1003A440 (+0x60C)
        else if (BunnyPuppet* bp = dynamic_cast<BunnyPuppet*>(bunny->body()))
            bp->lootSoundStop();  // 0x1008DA10
        DRCManager* drc = DRCManager::instance();
        if (!drc) return;
        drc->lootClose(this, true);  // 0x102ACC70
    }

    if (m_Save) {
        // 0x101BFBD0: the items into the save's lootInventories record (0x10178310)
        if (Universe* u = Universe::instance(); u && object) {
            std::vector<SaveManager::LootItem> saved;
            for (const Item& i : m_itemsToLoot) saved.push_back({i.type, i.count});
            u->saves().lootWrite(object->saveKeyGet(), saved);
        }
    }

    if (bunny) bunny->playerCorpseSearched();  // 0x101776FD, after the optional loot snapshot
}

void AI_InteractiveObjectCallback::closeByApp(Player* player) {
    // 0x10177710
    loot_trace::line("loot closed by the app: parts state %d exit callback in use %d -> %s", partsState_,
                     m_exitCallback->inUse() ? 1 : 0,
                     !m_exitCallback->inUse() && player ? "the exit callback's use starts" : "NO exit use is started");
    if (partsState_ != 2) {
        if (m_itemsToLoot.empty() && m_lootType != kChest)
            scannerMark(object);
        else
            partsClose();
        BunnyActor* bunny = instanceOf<BunnyActor>(object);
        if (!bunny)
            soundListStop(searchSound_);
        else if (BunnyPuppet* bp = dynamic_cast<BunnyPuppet*>(bunny->body()))
            bp->lootSoundStop();
    }

    if (!m_exitCallback->inUse() && player) m_exitCallback->startUse(player);  // 0x10161CB0, 0x10161CC0 (vt+0xC4)
}

}  // namespace rabbids
