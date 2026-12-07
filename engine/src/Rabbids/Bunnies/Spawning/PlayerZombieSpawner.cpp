#include "Rabbids/Bunnies/Spawning/PlayerZombieSpawner.h"

#include <algorithm>
#include <cstdio>

#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Bunnies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/Entity/EntityManager.h"
#include "Rabbids/Flow/LevelManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Managers/GameManager.h"

// The code of the two classes of PlayerZombieSpawner.h: PlayerZombieSpawner (the kit object that, on its first
// update, makes the previous survivor's zombie, 0x10237C10, 0x10236ED0, 0x102373B0) and ProhibitedPlayerZombie (the
// zone where he doesn't come back, 0x1018D810, 0x1018D870). The flow log's notes tell what each step did.
// Was: PlayerZombieSpawner.cpp, prohibited_player_zombie.cpp (wave 4.2).
// Specified by docs/gameplay/flow/death.md 4 (the death and the revisit).

namespace Rabbids {

namespace {
// The shipped score thresholds of Mng_Score.reflx, used when no ScoreManager is there (the DLL reads it unchecked)
constexpr u32 kShippedMinScoreEvolved = 500;
constexpr u32 kShippedMinScoreSuper = 2000;

// The previous survivor's zombie (0x102373B0)
constexpr u32 kBackpackBodyPart = 8;     // the body part that wears the saved backpack level
constexpr i32 kStationaryStance = 0x12;  // the fake survivor's stance (0x10236ED0, local +0x2C)
constexpr size_t kScoreNoteSize = 96;    // the flow log note of an evolved or super zombie

std::vector<PlayerZombieSpawner*>& all() {
    static std::vector<PlayerZombieSpawner*> result;
    return result;
}

void note(const char* message) {
    FlowEvent event{FlowEvent::kNote};
    std::snprintf(event.text, sizeof(event.text), "%s", message);
    flowLogAdd(event);
}
}  // namespace

const std::vector<PlayerZombieSpawner*>& PlayerZombieSpawner::allInstances() { return all(); }

PlayerZombieSpawner::PlayerZombieSpawner(const reflx::View& values) {
    // PlayerZombieSpawner.obj's m_ZombiActor and m_Model are both Zombie_Actor; the former is
    // passed to 0x102BD4A0. Its m_FamilySet [2] is a fallback when no DNA family resolves.
    Tuning tuning(values, kClassName);
    actorModel_ = tuning.readKey("m_ZombiActor");
    bodyModel_ = tuning.readKey("m_Model");

    for (size_t i = 0, count = values.arraySize("m_FamilySet"); i < count; i++) {
        familySet_.push_back(values.element("m_FamilySet", i).i32Field("m_value").value_or(0));
    }

    all().push_back(this);
    note("death: player zombie spawner made");
}

PlayerZombieSpawner::~PlayerZombieSpawner() { std::erase(all(), this); }

void PlayerZombieSpawner::reset() {
    // 0x601BC0 drops the old area's duplicated actor before the kit object's reinit. Its
    // general sweep is not mirrored; retire this spawner's copy before another life is loaded.
    if (zombieRef_) {
        if (OBJ* oldZombie = g_AIFunctionTable->SCR_ObjRefResolve(zombieRef_)) {
            g_AIFunctionTable->OBJ_DestroyRequest(oldZombie);
        }
    }

    pending_ = true;  // +0x120: first update after the state is loaded
    zombie_ = nullptr;
    zombieRef_ = nullptr;
}

BunnyActor* PlayerZombieSpawner::zombie() const {
    return zombieRef_ && g_AIFunctionTable->SCR_ObjRefResolve(zombieRef_) ? zombie_ : nullptr;
}

void PlayerZombieSpawner::update(f32) {
    // 0x10237C10: once, outside network play, if no dead survivor belongs in this map the
    // spawner destroys itself. The entity manager's lock keeps creation to one entity a frame.
    if (!pending_) return;

    const GameFlow* flow = GameFlow::instance();
    if (!flow || (flow->flags() & GameFlow::kFlagMultiplayer)) return;

    // Ours (co-op, coop.md 12.39): the previous survivor's zombie is the host's; a guest makes its copy from the host's record only,
    // and in a session the spawner stays for the next record (a player's death in this area makes one at once)
    if (!CoopLink::playerZombieMayMake()) return;

    Universe* universe = Universe::instance();
    const SaveManager::LastZombie* record = universe ? universe->saves().lastZombieForMap(flow->mapId()) : nullptr;
    if (!record) {
        note("death: no previous survivor in this map");
        pending_ = false;
        if (object && !CoopLink::active()) g_AIFunctionTable->OBJ_DestroyRequest(object);
        return;
    }

    EntityManager* entities = EntityManager::instance();
    CharactersCyclingManager* characters = CharactersCyclingManager::instance();
    OBJ* actorTemplate = g_ai_EngineInterface->objectGet(actorModel_ ? actorModel_ : bodyModel_);

    if (!entities || entities->locked() || !characters || !actorTemplate) return;

    // The survivor's DNA: his family and outfit, the family set's first when none resolves
    const reflx::View dna({}, &record->dna, {}, nullptr);
    const reflx::View spawn = dna.structField("m_SpawnData");
    i32 family = spawn.structField("m_Family").i32Field("m_value").value_or(0);
    const i32 outfit = spawn.structField("m_Template").i32Field("m_value").value_or(0);

    if (!family && !familySet_.empty()) family = familySet_.front();
    OBJ* made = characters->playerZombieMake(actorTemplate, family, outfit, Shape_Manager::spawnDataOf(spawn),
                                             record->infected);
    if (!made) return;

    Entity* entity = instanceOf<Entity>(made);
    if (!entity) return;

    entities->request(entity, false, 1, this, &readyCallback, 0, false);  // 0x10237D60
    entities->lock();
    pending_ = false;
}

void PlayerZombieSpawner::readyCallback(ai::Model* owner, Entity*, Entity* ready, i32) {
    static_cast<PlayerZombieSpawner*>(owner)->ready(ready);
}

void PlayerZombieSpawner::ready(Entity* entity) {
    // 0x102373B0: spawn in the dead survivor's position, then build callback type 9 with every
    // saved item/count. The fake John Doe takes 0x10098870's stuck type 1 and 100 health.
    Universe* universe = Universe::instance();
    const GameFlow* flow = GameFlow::instance();
    const SaveManager::LastZombie* record =
        universe && flow ? universe->saves().lastZombieForMap(flow->mapId()) : nullptr;

    if (!entity || !record) return;

    const Gear::Vec3 sight = object ? object->sightGet() : Gear::Vec3{1, 0, 0};
    entity->spawn(record->position, sight, true, true);
    zombie_ = dynamic_cast<BunnyActor*>(entity);
    if (!zombie_) return;

    zombieRef_ = g_AIFunctionTable->OBJ_ObjRefGet(entity->object);

    // 0x102373B0: the previous survivor wears the saved backpack level on body part 8.
    // The human outfit table links the physical flashlight separately at Spine2/id 1;
    // the zombie outfit tables do not list it. TBL_SetShape (0x69EC70) makes that
    // link, while the backpack is hidden by default and must be shown here.
    if (Puppet* body = zombie_->puppet()) {
        if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object)) {
            shapes->partsShow(kBackpackBodyPart, record->backpackLevel >= 0);
            if (record->backpackLevel >= 0) shapes->partMaterialLevelSet(kBackpackBodyPart, 0, record->backpackLevel);
        }
    }

    if (!record->infected) {
        // 0x10236ED0 applies this stationary tuning only in mode 2 (the fake/uninfected
        // former survivor). An infected survivor takes mode 3 and keeps a walking zombie's
        // normal tuning.
        ZombiTunning tuning;
        tuning.stance = kStationaryStance;  // local +0x2C
        tuning.ragdoll = true;              // +0x34
        tuning.keepCadaver = true;          // +0xB1
        zombie_->tuningTake(tuning);
    }

    std::vector<BunnyActor::PlayerZombieLootItem> loot;
    for (const SaveManager::ZombieItem& item : record->inventory) {
        loot.push_back({item.type, item.count});
    }

    // 0x102373B0 compares ScoreWhenDead (+0x98) with the ScoreManager's +0x54/+0x58,
    // then calls 0x100960D0 or 0x100993E0. The shipped Mng_Score.reflx has 500 and 2000.
    // The fake John Doe takes the stuck branch before this comparison. [I] Without a score manager
    // (the DLL reads it unchecked) the shipped 500 and 2000.
    if (!record->fake) {
        const ScoreManager* scores = ScoreManager::instance();
        const u32 evolvedFrom = scores ? scores->minScoreEvolved() : kShippedMinScoreEvolved;
        const u32 superFrom = scores ? scores->minScoreSuper() : kShippedMinScoreSuper;

        if (record->score >= superFrom) {
            zombie_->superZombieSet(true);
        } else if (record->score >= evolvedFrom) {
            zombie_->evolvedSet(true);
        }

        if (zombie_->evolved() || zombie_->superZombie()) {
            char variant[kScoreNoteSize];
            std::snprintf(variant, sizeof(variant), "death: player zombie score %u, variant %s, hp %.0f, door %.1f",
                          record->score, zombie_->superZombie() ? "super" : "evolved", zombie_->maxHealth(),
                          zombie_->doorBreakRate());
            note(variant);
        }
    }

    // The tag's index is the spawner's request index (0x10236ED0 puts it in the request's +4: 0, the only
    // record offline), its score the record's, its name 0x102DA810's of the record's DNA
    const PlayerManager* players = PlayerManager::instance();
    const std::string name =
        players ? players->survivorName(reflx::View({}, &record->dna, {}, nullptr)) : std::string();

    zombie_->playerZombieRecordSet(record->fake, loot, 0, i32(record->score), name);
    CoopLink::playerZombieMade(
        universe->saves());  // ours (co-op): the host's record to the guests; a guest's copy made (coop.md 12.39)

    FlowEvent log{FlowEvent::kNote};
    std::snprintf(log.text, sizeof(log.text), "death: player zombie spawned at %.3f %.3f %.3f, fake %d, loot %zu",
                  record->position.x, record->position.y, record->position.z, record->fake ? 1 : 0, loot.size());
    flowLogAdd(log);
}

ProhibitedPlayerZombie::~ProhibitedPlayerZombie() {
    // 0x1018D810: with a game manager, the object taken out of its list
    if (GameManager* game = GameManager::instance()) game->prohibitedZoneRemove(object);
}

void ProhibitedPlayerZombie::init() {
    // 0x1018D870
    if (GameManager* game = GameManager::instance()) game->prohibitedZoneAdd(object);
}

}  // namespace Rabbids
