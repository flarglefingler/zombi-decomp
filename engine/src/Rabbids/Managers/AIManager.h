#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Rabbids/Reflection/Reflection.h"

// AIManager (header): AIManager, AchievementManager.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ai_manager.h                       AIManager
//   AchievementManager.h               AchievementManager

namespace Rabbids {

class AIDirector;
class AimingHelpManager;
class AchievementManager;
class CharactersCyclingManager;
class DRCManager;
class EnemyManager;
class EntityManager;
class GameManager;
class InteractiveObjectsManager;
class InterestManager;
class ItemsDropManager;
class RessourcesManager;
class LevelManager;
class MusicManager;
class SFXManager;
class ScoreManager;
class SoundManager;
class WeatherManager;

// rabbids::AIManager (hash 0x07322AFE, size 0xA8, registration 0x102850A0, constructor 0x10284B80,
// vtable 0x103480A8): the managers' block, the AI of the kit world _kit_interne itself (its .mdf's
// _kit_interne.ai), not an object's. Its constructor makes it the global DAT_1038D7B4; each manager
// sets itself in its slot (its vt+0x0C), and its update (vt+0x1C, 0x10284E80), which the world
// applies before every object (0x601010 -> 0x6A21D0), runs the managers' updates (vt+0x4C) in a
// fixed order. docs/player.md, Interactions.
class AIManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::AIManager";

    explicit AIManager(const reflx::View& values);
    ~AIManager() override;

    // vt+0x10 (0x10285070): the universe's 0x1018F7E0 (the game flow's direct start when a world
    // loads without the flow asking: Rabbids/Flow/Universe.h)
    void reset() override;

    // vt+0x14 (0x10284DB0): +0x34 0, then the managers' vt+0x48 in the order +0x3C level, +0x44 game,
    // +0x38 difficulty, +0x4C SFX, +0x54 enemy, +0x50 interest, +0x60 AI director, +0x40 sound, +0x48
    // tracking, +0x58 entity, +0x5C DRC, +0x64 score, +0x68 chill, +0x6C achievements, +0x78 aiming
    // help, +0x7C interactive objects, +0x80 trap, +0x84 weather, +0x88 music, +0x90 rumble, +0x94
    // message, +0x98 zombi friend. Run here: the game manager's (GameManager::worldInit), the SFX
    // manager's, the AI director's (the seeded generator's reseed), the DRC manager's (its
    // applications' table, DRCManager::appsInit) and the achievements'. The others' slots are the
    // default (nothing) or an equivalent run at the instance's own init or reset: the enemy manager's
    // (EnemyManager::start), the sound manager's (0x102A4C00), the weather manager's (0x102B85C0),
    // the music manager's (0x102BBA40), the interactive objects' (0x102B5310); the difficulty
    // (0x10285830), tracking (0x1028CB80), chill (0x102B6DF0) and rumble (0x102BE470) managers' only reset state of
    // managers the port doesn't hold (no reader in the campaign: docs/formats/census.md; the chill manager SA-018);
    // the aiming help manager's (0x102B4660: its list emptied) runs after the achievements'. +0x34
    // isn't reset (the reinit of the worlds' modifiers would reset it mid-session,
    // docs/deviations.md T74 (2))
    void init() override;

    // DAT_1038D7B4 (the constructor's)
    static AIManager* instance();

    // vt+0x1C (0x10284E80): +0x34 counts the updates; the managers' vt+0x4C with dt in this order:
    // +0x38 difficulty, +0x58 entity, +0x44 game, +0x3C level, +0x48 tracking, +0x4C SFX, +0x54
    // enemy, +0x50 interest, 0x1029FF80, +0x40 sound, +0x68 chill, +0x5C DRC, +0x64, +0x6C
    // achievement, +0x78 aiming help, +0x7C interactive objects, +0x80 trap, +0x84 weather, +0x88
    // music, +0x90 rumble, +0x94 message, +0x98 zombi friend (no null checks). [I] Only the entity,
    // game, SFX (whose update is empty), enemy, interest, sound, DRC, interactive objects', weather
    // and music managers exist here; the slots of the others are empty and skipped.
    void update(f32 dt) override;

    // +0x34: the updates counted so far (the paired actions start on a frame of it: 0x1025EC20,
    // 0x10091A60)
    u32 updates() const { return updates_; }

    // +0x60, set by the director's attach (its vt+0x0C, 0x102A05D0) and cleared by its destructor
    AIDirector* director() const { return director_; }
    void directorSet(AIDirector* d) { director_ = d; }

    AchievementManager* achievements() const { return achievements_; }
    void achievementsSet(AchievementManager* manager) { achievements_ = manager; }

    // +0x40, set by the manager's attach (its vt+0x0C, 0x102A5770)
    SoundManager* sound() const { return sound_; }
    void soundSet(SoundManager* m) { sound_ = m; }

    // +0x78, set by the manager's attach (its vt+0x0C, 0x102B4720) and cleared by its destructor (0x102B41D0)
    AimingHelpManager* aimingHelp() const { return aimingHelp_; }
    void aimingHelpSet(AimingHelpManager* m) { aimingHelp_ = m; }

    // +0x7C, set by the manager's attach (its vt+0x0C, 0x102B66E0)
    InteractiveObjectsManager* interactiveObjects() const { return interactiveObjects_; }
    void interactiveObjectsSet(InteractiveObjectsManager* m) { interactiveObjects_ = m; }
    WeatherManager* weather() const { return weather_; }  // +0x84
    void weatherSet(WeatherManager* m) { weather_ = m; }

    // +0x88, set by the manager's attach (its vt+0x0C, 0x102BBBB0) and cleared by its destructor
    MusicManager* music() const { return music_; }
    void musicSet(MusicManager* m) { music_ = m; }

    // +0x3C, set by the manager's attach (its vt+0x0C, 0x10286CA0); its update isn't mirrored
    LevelManager* level() const { return level_; }
    void levelSet(LevelManager* m) { level_ = m; }

    // +0x44, set by the manager's attach (its vt+0x0C, 0x10289E20)
    GameManager* game() const { return game_; }
    void gameSet(GameManager* m) { game_ = m; }

    // +0x58, set by the manager's attach (its vt+0x0C, 0x102A77A0)
    EntityManager* entities() const { return entities_; }
    void entitiesSet(EntityManager* m) { entities_ = m; }

    // +0x54, set by the manager's attach (0x10293B75)
    EnemyManager* enemies() const { return enemies_; }
    void enemiesSet(EnemyManager* m) { enemies_ = m; }

    // +0x50, set by the manager's attach
    InterestManager* interest() const { return interest_; }
    void interestSet(InterestManager* m) { interest_ = m; }

    // +0x4C, set by the manager's attach (its vt+0x0C, 0x1028ED80); its update (vt+0x4C) is empty
    SFXManager* sfx() const { return sfx_; }
    void sfxSet(SFXManager* m) { sfx_ = m; }

    // +0x5C, set by the manager's attach (its vt+0x0C, 0x102AFD00)
    DRCManager* drc() const { return drc_; }
    void drcSet(DRCManager* m) { drc_ = m; }

    // +0x64, set by the manager's constructor (0x102A83A0); not in the update
    ScoreManager* score() const { return score_; }
    void scoreSet(ScoreManager* m) { score_ = m; }

    // +0x8C, set by the manager's attach (its vt+0x0C, 0x102BD810); not in the update
    CharactersCyclingManager* characters() const { return characters_; }
    void charactersSet(CharactersCyclingManager* m) { characters_ = m; }

    // +0xA0, set by the manager's reset (its vt+0x10, 0x102CB690) and cleared by its destructor
    // (0x102C9CA0); not in the update (the zombies' start asks for it, 0x1009B4D0)
    ItemsDropManager* itemsDrop() const { return itemsDrop_; }
    void itemsDropSet(ItemsDropManager* m) { itemsDrop_ = m; }

    // +0x9C, set by the manager's reset (its vt+0x10, 0x102C4CF0) and cleared by its destructor
    // (0x102C2E00); not in the update (0x10169670 reads it)
    RessourcesManager* ressources() const { return ressources_; }
    void ressourcesSet(RessourcesManager* m) { ressources_ = m; }

private:
    AIDirector* director_ = nullptr;              // +0x60
    AimingHelpManager* aimingHelp_ = nullptr;     // +0x78
    AchievementManager* achievements_ = nullptr;  // +0x6C
    u32 updates_ = 0;  // +0x34
    CharactersCyclingManager* characters_ = nullptr;  // +0x8C
    ItemsDropManager* itemsDrop_ = nullptr;           // +0xA0
    RessourcesManager* ressources_ = nullptr;         // +0x9C
    DRCManager* drc_ = nullptr;                       // +0x5C
    ScoreManager* score_ = nullptr;                   // +0x64
    EntityManager* entities_ = nullptr;  // +0x58
    LevelManager* level_ = nullptr;      // +0x3C
    GameManager* game_ = nullptr;        // +0x44
    EnemyManager* enemies_ = nullptr;    // +0x54
    InterestManager* interest_ = nullptr;  // +0x50
    SoundManager* sound_ = nullptr;  // +0x40
    SFXManager* sfx_ = nullptr;      // +0x4C
    InteractiveObjectsManager* interactiveObjects_ = nullptr;  // +0x7C
    WeatherManager* weather_ = nullptr;  // +0x84
    MusicManager* music_ = nullptr;      // +0x88
};

// 0x102B1770, vtable 0x1034AEF8, AIManager +0x6C.
class AchievementManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::AchievementManager";
    explicit AchievementManager(const reflx::View& values);
    ~AchievementManager() override;
    static AchievementManager* instance();

    void worldInit();                       // vt+0x48, 0x102B1260
    void managerUpdate(f32 dt);                    // vt+0x4C, 0x102B14C0
    void structSet(const reflx::View& values); // 0x102428B0 / 0x10243520
    void award(u32 index);                  // 0x102B12E0
    void killsCheck(u32 kills);             // 0x102B13D0
    void itemCheck(i32 type);               // 0x102B1310
    u32 earned() const { return earned_; }
    void restore(u32 saved);                // 0x101BE4F0 -> 0x102B1610

private:
    struct Object {
        bool active = false;
        u32 key = 0;
    };

    struct Entry {
        bool active = false;
        u32 name = 0;
        i32 type = 0;
        u32 pounds = 0, currentCombos = 0, combos = 0, comboMultiplier = 0;
        i32 kills = 0;
        f32 fever = 0, lastFever = 0;
        std::vector<Object> objects;
    };

    std::vector<Entry> entries_;
    f32 displayDuration_ = 0;  // reflected +0x40; the PC notification uses literal 2 instead
    f32 displayTimer_ = -1;   // +0x4C
    u32 current_ = 0;         // +0x58
    u32 earned_ = 0;          // +0x5C, cleared by save restore, not worldInit
};

}  // namespace Rabbids
