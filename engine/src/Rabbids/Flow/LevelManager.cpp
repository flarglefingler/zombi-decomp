#include "Rabbids/Flow/LevelManager.h"

#include <cstdio>
#include <cstdlib>

#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Gear/Logging/Trace.h"
#include "Rabbids/UserInterface/DialogManager.h"

// LevelManager.cpp: four small managers of the kit world (_kit_interne, _kit_fixe), reached through the AI manager.
// LevelManager keeps the level's player spawns (the AI manager's +0x3C) and the CheckPoint objects update the spawn
// the game flow places the players at. OutgameManager runs the front end's camera events and menu sounds.
// ScoreManager adds the score's events to the player's score and plays the Prepper's remark after a death.
//
// Was: level_manager.cpp, check_point.cpp, outgame_manager.cpp, score_manager.cpp
// Specified by: docs/gameplay/flow/streaming.md 5, docs/gameplay/flow/death.md, docs/gameplay/score.md.
// Each part keeps its own comments, addresses and markers.

namespace Rabbids {

namespace {

// The modifier types the AI table's OBJ_MDFGet and OBJ_MdfCountGetByType take (component classes)
constexpr i32 kModifierVisual = 3;
constexpr i32 kModifierEve = 0xD;   // the EVE (event track) modifiers
constexpr i32 kModifierZde = 0x13;  // the ZDE (zone) modifiers

// WOR_MDFGetByID: the worlds' render-parameter modifier (type 0x28) of the minimap (ID 0x76)
constexpr i32 kModifierRenderParameters = 0x28;
constexpr i32 kRenderParametersMiniMap = 0x76;

// The game flow's map types that choose the spawn lists (LevelManager::structSet)
constexpr i32 kMapTypeUnset = 4;            // GF+0x88's value until a MapOverwriter sets it
constexpr i32 kMapTypeDeathmatchFirst = 0;  // [I] the types that take the deathmatch spawn lists
constexpr i32 kMapTypeDeathmatchSecond = 3;
constexpr i32 kMapTypePlayerFirst = 1;      // [I] the types that take m_Spawns_Player
constexpr i32 kMapTypePlayerSecond = 2;

constexpr i32 kCheckPointPlayerSlots = 4;  // the players list's slots a checkpoint tests (0x102DB660, up to 4)
constexpr i64 kHelperFlagsAll = i64(0xFFFFFFFFu);  // the sound helper's flags: every one (the DLL's -1 widened)
constexpr u32 kAchievementScoreToBite = 16;  // the award 0x10 (0x102B12E0) of a score at the bite threshold
constexpr i32 kDeathDialogPriority = 3;  // DialogManager's priority of the Prepper's remark

std::vector<u32> keys(const reflx::View& values, const char* name) {
    std::vector<u32> out;
    for (size_t i = 0, count = values.arraySize(name); i < count; i++) {
        out.push_back(values.keyElement(name, i).value_or(0));
    }

    return out;
}

// A list's pick: one draw of the generator (DAT_1035C010), its value modulo the count; the
// element's object (an empty slot's none)
OBJ* pick(const std::vector<u32>& list) {
    if (list.empty()) return nullptr;
    const i32 count = i32(list.size());
    const u32 key = list[size_t(i32(g_zd_Random.step()) % count)];
    return key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr;
}

}  // namespace

LevelManager_Struct::LevelManager_Struct(const reflx::View& values) {
    spawnsPlayer = keys(values, "m_Spawns_Player");
    spawnsCommander = keys(values, "m_Spawns_Commander");
    spawnsPlayerDeathmatch = keys(values, "m_Spawns_Player_Deathmatch");
    spawnsCommanderDeathmatch = keys(values, "m_Spawns_Commander_Deathmatch");
}

LevelManager::LevelManager(const reflx::View&) {}

LevelManager::~LevelManager() {
    if (AIManager* manager = AIManager::instance(); manager && manager->level() == this) manager->levelSet(nullptr);
}

void LevelManager::init() {
    // vt+0x0C (0x10286CA0)
    if (AIManager* manager = AIManager::instance()) manager->levelSet(this);
}

LevelManager* LevelManager::instance() {
    const AIManager* manager = AIManager::instance();
    return manager ? manager->level() : nullptr;
}

void LevelManager::spawnSet(i32 type, OBJ* spawn) {
    // 0x10286AB0
    if (type == 1) {
        spawnCommander_ = spawn;
    } else {
        spawnPlayer_ = spawn;
    }
}

void LevelManager::structSet(const LevelManager_Struct& lists) {
    // 0x10286B50: the lists copied (0x101E7DF0), the player's spawn (0x102869D0), the commander's
    // (0x102868F0), the copies freed (0x102431F0)
    struct_ = lists;
    const GameFlow* flow = GameFlow::instance();
    const bool multiplayer = flow && (flow->flags() & GameFlow::kFlagMultiplayer);
    const i32 mapType = flow ? flow->mapType() : kMapTypeUnset;

    // 0x102869D0: single player from m_Spawns_Player; in multiplayer by the map type (0, 3 the
    // deathmatch list; 1, 2 m_Spawns_Player; [I] another type: none)
    if (!multiplayer) {
        spawnPlayer_ = pick(struct_.spawnsPlayer);
    } else if (mapType == kMapTypeDeathmatchFirst || mapType == kMapTypeDeathmatchSecond) {
        spawnPlayer_ = pick(struct_.spawnsPlayerDeathmatch);
    } else if (mapType == kMapTypePlayerFirst || mapType == kMapTypePlayerSecond) {
        spawnPlayer_ = pick(struct_.spawnsPlayer);
    } else {
        spawnPlayer_ = nullptr;
    }

    // 0x102868F0: in multiplayer with map type 0 or 3 the deathmatch commanders' list first (taken
    // when its pick has an object); else, or without one, m_Spawns_Commander
    if (multiplayer && (mapType == kMapTypeDeathmatchFirst || mapType == kMapTypeDeathmatchSecond) &&
        !struct_.spawnsCommanderDeathmatch.empty()) {
        if (OBJ* deathmatchCommander = pick(struct_.spawnsCommanderDeathmatch)) {
            spawnCommander_ = deathmatchCommander;
            return;
        }
    }

    spawnCommander_ = pick(struct_.spawnsCommander);
}

void CheckPoint::update(f32) {
    // 0x10286F70
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    LevelManager* level = LevelManager::instance();
    if (!level || level->spawn(0) == object) return;

    PlayerManager* players = PlayerManager::instance();
    if (!players) return;

    // The ZDE modifiers the object has (OBJ_MdfCountGetByType 0x13)
    const i64 zones = ai.OBJ_MdfCountGetByType(object, kModifierZde);
    for (int i = 0; i < kCheckPointPlayerSlots; i++) {
        // 0x102DB660: a game player of state 0 with an actor
        Player* player = players->slot(i);
        if (!player || player->state != 0 || !player->actor) continue;

        // 0x1019A150: the actor's object position
        Gear::Vec3 position = player->actor->object->posGet();
        for (i64 k = 0; k < zones; k++) {
            MDF* zone = ai.OBJ_MDFGet(object, kModifierZde, k);
            if (!zone || ai.MDF_IsApply(zone) == 0) continue;
            if (ai.ZDE_OverlapBvPos(zone, &position) == 0) continue;

            // 0x1000B810: this object becomes the player spawn
            level->spawnSet(0, object);

            // Tools: ZD_CHECKPOINT_TRACE prints each checkpoint taken ("checkpoint t=<clock> at x,y,z")
            const bool trace = Gear::traceOn(Gear::Channel::Checkpoint);
            if (trace) {
                const Gear::Vec3 at = object->posGet();
                Gear::trace(Gear::Channel::Checkpoint, "checkpoint t=%.3f at %.3f,%.3f,%.3f\n", f64(ai.TIME_Get()),
                            at.x, at.y, at.z);
            }

            return;
        }
    }
}

namespace {
OutgameManager* g_instance = nullptr;  // DAT_10396B5C
}  // namespace

OutgameManager* OutgameManager::instance() { return g_instance; }

OutgameManager::OutgameManager(const reflx::View& values) {
    // 0x102EE250, reflected values from Mng_Outgame.reflx over
    // rabbids_OutgameManager.rflxi. Empty references remain empty.
    g_instance = this;
    fonts_ = values.keyField("m_Fonts").value_or(0);
    constexpr const char* transitionFields[] = {"m_transition_1_2", "m_transition_1_3", "m_transition_1_4",
                                                "m_transition_1_5", "m_transition_2_1", "m_transition_3_1",
                                                "m_transition_4_1", "m_transition_5_1"};

    for (size_t i = 0; i < transitions_.size(); ++i) transitions_[i] = values.keyField(transitionFields[i]).value_or(0);

    for (size_t i = 0; i < fixedCameras_.size(); ++i) {
        fixedCameras_[i] = values.keyElement("m_camfixe", i).value_or(0);
    }
    // The PC menu cine world still ships the multiplayer camera and both
    // transitions, but Mng_Outgame no longer references those three tracks.
    if (!transitions_[2]) transitions_[2] = 0x9CD01333;     // CineEVT_CAM01-04
    if (!transitions_[6]) transitions_[6] = 0x9CD0133E;     // CineEVT_CAM04-01
    if (!fixedCameras_[3]) fixedCameras_[3] = 0x9CD01356;   // CineEVT_CAM04
}

OutgameManager::~OutgameManager() {
    // The world tears down its scene EVE objects in object order; their
    // destructors stop their own tracks. A manager may outlive one of those
    // objects during a whole-world unload.
    currentEvent_ = nullptr;
    currentObject_ = nullptr;
    if (g_instance == this) g_instance = nullptr;
}

void OutgameManager::reset() {
    // 0x102EEAC0: stop the current EVE, reinitialise the sound helper and
    // request the first fixed camera on the next update.
    sounds_.init(object);
    if (currentEvent_) g_AIFunctionTable->EVE_StopAll(currentEvent_);
    currentEvent_ = nullptr;
    currentObject_ = nullptr;
    transitionPending_ = false;
    fixedPending_ = true;
    fixedIndex_ = 0;

    if (MDF* miniMap = g_AIFunctionTable->WOR_MDFGetByID(kModifierRenderParameters, kRenderParametersMiniMap)) {
        g_AIFunctionTable->MDF_ControlApplySet(miniMap, 0);
    }
}

void OutgameManager::init() {
    // 0x102EEC20: m_Fonts reference -> first visual -> its material ->
    // STR_MaterialSet. The engine reads that material's shipped FOD pages.
    if (!fonts_ || !g_ai_EngineInterface || !g_AIFunctionTable) return;
    OBJ* fonts = g_ai_EngineInterface->levelObjectGet(fonts_);
    MDF* visual = fonts ? g_AIFunctionTable->OBJ_MDFGet(fonts, kModifierVisual, 0) : nullptr;
    if (MAT* material = visual ? g_AIFunctionTable->VIS_MaterialGet(visual) : nullptr) {
        g_AIFunctionTable->STR_MaterialSet(material);
    }
}

void OutgameManager::eventStop() {
    // 0x102EEA30
    if (currentEvent_) {
        g_AIFunctionTable->EVE_ReinitAll(currentEvent_);
        g_AIFunctionTable->EVE_StopAll(currentEvent_);
        currentEvent_ = nullptr;
    }

    if (currentObject_) {
        currentObject_->controlApplySet(false);
        currentObject_ = nullptr;
    }

    transitionPending_ = false;
}

void OutgameManager::eventStart(u32 key) {
    eventStop();
    if (!key || !g_ai_EngineInterface) return;

    // The reflected object reference points into the loaded menu cine world.
    // LevelObjectGet takes it in if that scene object has not been taken yet.
    OBJ* target = g_ai_EngineInterface->levelObjectGet(key);
    if (!target) return;
    currentObject_ = target;
    currentObject_->controlApplySet(true);
    currentEvent_ = g_AIFunctionTable->OBJ_MDFGet(target, kModifierEve, 0);
    if (currentEvent_) g_AIFunctionTable->EVE_PlayAll(currentEvent_);
}

bool OutgameManager::transition(i32 which) {
    // 0x102EE8D0: transitions 0..3 move to fixed cameras 1..4;
    // transitions 4..7 return to the initial camera.
    if (which < 0 || which >= i32(transitions_.size())) return false;
    const u32 key = transitions_[size_t(which)];
    if (!key) {
        fixedPending_ = true;
        return false;
    }

    eventStart(key);
    fixedIndex_ = which < 4 ? which + 1 : 0;
    transitionPending_ = currentEvent_ != nullptr;
    fixedPending_ = true;

    return transitionPending_;
}

void OutgameManager::update(f32) {
    // 0x102EEB80: while the transition's first track runs, keep it. After
    // it ends, stop/reinit and launch the destination's fixed camera EVE.
    if (transitionPending_) {
        if (currentEvent_ && g_AIFunctionTable->EVE_IsTrackRunning(currentEvent_, 0)) return;
        eventStop();
    }

    if (fixedPending_) {
        fixedPending_ = false;
        eventStart(fixedCameras_[size_t(fixedIndex_)]);
    }
}

void OutgameManager::sound(i32 item) { sounds_.playItem(item, false, nullptr, 0, false, kHelperFlagsAll); }

ScoreManager::ScoreManager(const reflx::View& values) {
    // 0x102A83A0: the AI manager's +0x64 (the table at +0x64..+0x6C emptied)
    m_DeathDialogProba = values.f32Field("m_DeathDialogProba").value_or(0.0f);
    minScoreEvolved_ = values.u32Field("m_MinScoreToSpawnEvolvedZombi").value_or(0);
    minScoreSuper_ = values.u32Field("m_MinScoreToSpawnSuperZombi").value_or(0);
    for (size_t i = 0; i < m_ScoreIncreasePerEvents.size(); i++) {
        m_ScoreIncreasePerEvents[i] = values.keyElement("m_ScoreIncreasePerEvents", i).value_or(0);  // (packed u32s)
    }

    for (size_t i = 0, count = values.arraySize("m_DeathDialogs"); i < count; i++) {
        const reflx::View element = values.element("m_DeathDialogs", i);
        DeathDialog dialog;
        dialog.scoreToReach = element.u32Field("m_ScoreToReach").value_or(0);
        dialog.txdRank = element.i32Field("m_TxdRank").value_or(0);
        dialog.subCount = element.i32Field("m_TxdSubRankCount").value_or(0);
        deathDialogs_.push_back(dialog);
    }

    if (AIManager* manager = AIManager::instance()) manager->scoreSet(this);
}

ScoreManager::~ScoreManager() {
    if (AIManager* manager = AIManager::instance(); manager && manager->score() == this) manager->scoreSet(nullptr);
}

ScoreManager* ScoreManager::instance() {
    // 0x10024280
    const AIManager* manager = AIManager::instance();
    return manager ? manager->score() : nullptr;
}

void ScoreManager::award(i32 player, i32 event) {
    // 0x102A80E0
    if (event < 0 || i32(m_ScoreIncreasePerEvents.size()) <= event) return;
    awardPoints(player, m_ScoreIncreasePerEvents[size_t(event)]);
}

void ScoreManager::awardPoints(i32 player, u32 points) {
    // 0x102A8160 (the body of 0x102A80E0 with the points given: the objectives' rewards, the script)
    PlayerManager* players = PlayerManager::instance();
    Player* gamePlayer = players ? players->player(u32(player)) : nullptr;  // 0x102DBCF0, +0x10C8 + 8 × player
    if (!gamePlayer) return;  // ([I] the DLL reads and writes +0x458 of null)
    gamePlayer->score = gamePlayer->score + points;  // 0x1019A170, 0x1019A8D0

    // 0x102A81E0: threshold comes from PlayerManager +0x1020.
    if (gamePlayer->score >= players->scoreToBite()) {
        if (AchievementManager* achievements = AchievementManager::instance()) {
            achievements->award(kAchievementScoreToBite);
        }
    }
}

void ScoreManager::deathDialog() {
    // 0x102A8290: the random table's next value (DAT_10397CA0[DAT_10399CA0++ & 0x7FF]) below the
    // probability
    const f32 draw = g_zd_RandomTable.next();
    if (!(draw < m_DeathDialogProba)) return;

    // The players list's slot 0 (0x102DBCF0(0)) and its game player's score (0x1019A170: +0x458).
    // [I] Without a player the DLL reads +0x458 of null; 0 here
    const PlayerManager* players = PlayerManager::instance();
    const Player* player = players ? players->player(0) : nullptr;
    const u32 score = player ? player->score : 0;

    // The entry with the highest threshold not above the score (the last of equal ones)
    const DeathDialog* chosen = nullptr;
    u32 bestThreshold = 0;
    for (const DeathDialog& dialog : deathDialogs_) {
        if (dialog.scoreToReach <= score && bestThreshold <= dialog.scoreToReach) {
            chosen = &dialog;
            bestThreshold = dialog.scoreToReach;
        }
    }

    if (!chosen) return;

    // The generator's next (DAT_1035C010) modulo |the count| ([I] a count of 0 divides by zero in
    // the DLL: none in the data)
    const i32 count = std::abs(chosen->subCount);
    const i32 subRank = count ? i32(g_zd_Random.step()) % count : 0;
    if (DialogManager* dialogs = DialogManager::instance()) {
        dialogs->ownerPlay(object, 0, false, chosen->txdRank, subRank, kDeathDialogPriority);
    }
}

}  // namespace Rabbids
