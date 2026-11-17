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

// LevelManager (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   level_manager.cpp              (no class of its own)
//   check_point.cpp                (no class of its own)
//   outgame_manager.cpp            (no class of its own)
//   score_manager.cpp              (no class of its own)

namespace Rabbids {

namespace {

std::vector<u32> keys(const reflx::View& v, const char* name) {
    std::vector<u32> out;
    for (size_t i = 0, n = v.arraySize(name); i < n; i++) out.push_back(v.keyElement(name, i).value_or(0));
    return out;
}

// A list's pick: one draw of the generator (DAT_1035C010), its value modulo the count; the
// element's object (an empty slot's none)
OBJ* pick(const std::vector<u32>& list) {
    if (list.empty()) return nullptr;
    const i32 n = i32(list.size());
    const u32 key = list[size_t(i32(g_zd_Random.step()) % n)];
    return key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr;
}

}  // namespace

LevelManager_Struct::LevelManager_Struct(const reflx::View& v) {
    spawnsPlayer = keys(v, "m_Spawns_Player");
    spawnsCommander = keys(v, "m_Spawns_Commander");
    spawnsPlayerDeathmatch = keys(v, "m_Spawns_Player_Deathmatch");
    spawnsCommanderDeathmatch = keys(v, "m_Spawns_Commander_Deathmatch");
}

LevelManager::LevelManager(const reflx::View&) {}

LevelManager::~LevelManager() {
    if (AIManager* m = AIManager::instance(); m && m->level() == this) m->levelSet(nullptr);
}

void LevelManager::init() {
    // vt+0x0C (0x10286CA0)
    if (AIManager* m = AIManager::instance()) m->levelSet(this);
}

LevelManager* LevelManager::instance() {
    const AIManager* m = AIManager::instance();
    return m ? m->level() : nullptr;
}

void LevelManager::spawnSet(i32 type, OBJ* spawn) {
    // 0x10286AB0
    if (type == 1)
        spawnCommander_ = spawn;
    else
        spawnPlayer_ = spawn;
}

void LevelManager::structSet(const LevelManager_Struct& s) {
    // 0x10286B50: the lists copied (0x101E7DF0), the player's spawn (0x102869D0), the commander's
    // (0x102868F0), the copies freed (0x102431F0)
    struct_ = s;
    const GameFlow* flow = GameFlow::instance();
    const bool multiplayer = flow && (flow->flags() & GameFlow::kFlagMultiplayer);
    const i32 mapType = flow ? flow->mapType() : 4;

    // 0x102869D0: single player from m_Spawns_Player; in multiplayer by the map type (0, 3 the
    // deathmatch list; 1, 2 m_Spawns_Player; [I] another type: none)
    if (!multiplayer)
        spawnPlayer_ = pick(struct_.spawnsPlayer);
    else if (mapType == 0 || mapType == 3)
        spawnPlayer_ = pick(struct_.spawnsPlayerDeathmatch);
    else if (mapType == 1 || mapType == 2)
        spawnPlayer_ = pick(struct_.spawnsPlayer);
    else
        spawnPlayer_ = nullptr;

    // 0x102868F0: in multiplayer with map type 0 or 3 the deathmatch commanders' list first (taken
    // when its pick has an object); else, or without one, m_Spawns_Commander
    if (multiplayer && (mapType == 0 || mapType == 3) && !struct_.spawnsCommanderDeathmatch.empty())
        if (OBJ* o = pick(struct_.spawnsCommanderDeathmatch)) {
            spawnCommander_ = o;
            return;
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
    const i64 zones = ai.OBJ_MdfCountGetByType(object, 0x13);
    for (int i = 0; i < 4; i++) {
        // 0x102DB660: a game player of state 0 with an actor
        Player* player = players->slot(i);
        if (!player || player->state != 0 || !player->actor) continue;

        // 0x1019A150: the actor's object position
        Gear::Vec3 position = player->actor->object->posGet();
        for (i64 k = 0; k < zones; k++) {
            MDF* zone = ai.OBJ_MDFGet(object, 0x13, k);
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
constexpr i64 kEvents = 0xD;
}  // namespace

OutgameManager* OutgameManager::instance() { return g_instance; }

OutgameManager::OutgameManager(const reflx::View& values) {
    // 0x102EE250, reflected values from Mng_Outgame.reflx over
    // rabbids_OutgameManager.rflxi. Empty references remain empty.
    g_instance = this;
    fonts_ = values.keyField("m_Fonts").value_or(0);
    constexpr const char* names[] = {"m_transition_1_2", "m_transition_1_3", "m_transition_1_4", "m_transition_1_5",
                                     "m_transition_2_1", "m_transition_3_1", "m_transition_4_1", "m_transition_5_1"};
    for (size_t i = 0; i < transitions_.size(); ++i) transitions_[i] = values.keyField(names[i]).value_or(0);
    for (size_t i = 0; i < fixedCameras_.size(); ++i) fixedCameras_[i] = values.keyElement("m_camfixe", i).value_or(0);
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
    if (MDF* m = g_AIFunctionTable->WOR_MDFGetByID(0x28, 0x76)) g_AIFunctionTable->MDF_ControlApplySet(m, 0);
}

void OutgameManager::init() {
    // 0x102EEC20: m_Fonts reference -> first visual -> its material ->
    // STR_MaterialSet. The engine reads that material's shipped FOD pages.
    if (!fonts_ || !g_ai_EngineInterface || !g_AIFunctionTable) return;
    OBJ* fonts = g_ai_EngineInterface->levelObjectGet(fonts_);
    MDF* visual = fonts ? g_AIFunctionTable->OBJ_MDFGet(fonts, 3, 0) : nullptr;
    if (MAT* material = visual ? g_AIFunctionTable->VIS_MaterialGet(visual) : nullptr)
        g_AIFunctionTable->STR_MaterialSet(material);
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
    currentEvent_ = g_AIFunctionTable->OBJ_MDFGet(target, kEvents, 0);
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

void OutgameManager::sound(i32 item) { sounds_.playItem(item, false, nullptr, 0, false, i64(0xFFFFFFFFu)); }

ScoreManager::ScoreManager(const reflx::View& values) {
    // 0x102A83A0: the AI manager's +0x64 (the table at +0x64..+0x6C emptied)
    m_DeathDialogProba = values.f32Field("m_DeathDialogProba").value_or(0.0f);
    minScoreEvolved_ = values.u32Field("m_MinScoreToSpawnEvolvedZombi").value_or(0);
    minScoreSuper_ = values.u32Field("m_MinScoreToSpawnSuperZombi").value_or(0);
    for (size_t i = 0; i < m_ScoreIncreasePerEvents.size(); i++)
        m_ScoreIncreasePerEvents[i] = values.keyElement("m_ScoreIncreasePerEvents", i).value_or(0);  // (packed u32s)
    for (size_t i = 0, n = values.arraySize("m_DeathDialogs"); i < n; i++) {
        const reflx::View e = values.element("m_DeathDialogs", i);
        DeathDialog d;
        d.scoreToReach = e.u32Field("m_ScoreToReach").value_or(0);
        d.txdRank = e.i32Field("m_TxdRank").value_or(0);
        d.subCount = e.i32Field("m_TxdSubRankCount").value_or(0);
        deathDialogs_.push_back(d);
    }

    if (AIManager* m = AIManager::instance()) m->scoreSet(this);
}

ScoreManager::~ScoreManager() {
    if (AIManager* m = AIManager::instance(); m && m->score() == this) m->scoreSet(nullptr);
}

ScoreManager* ScoreManager::instance() {
    // 0x10024280
    const AIManager* m = AIManager::instance();
    return m ? m->score() : nullptr;
}

void ScoreManager::award(i32 player, i32 event) {
    // 0x102A80E0
    if (event < 0 || i32(m_ScoreIncreasePerEvents.size()) <= event) return;
    awardPoints(player, m_ScoreIncreasePerEvents[size_t(event)]);
}

void ScoreManager::awardPoints(i32 player, u32 points) {
    // 0x102A8160 (the body of 0x102A80E0 with the points given: the objectives' rewards, the script)
    PlayerManager* pm = PlayerManager::instance();
    Player* gp = pm ? pm->player(u32(player)) : nullptr;  // 0x102DBCF0, +0x10C8 + 8 × player
    if (!gp) return;  // ([I] the DLL reads and writes +0x458 of null)
    gp->score = gp->score + points;  // 0x1019A170, 0x1019A8D0

    // 0x102A81E0: threshold comes from PlayerManager +0x1020.
    if (gp->score >= pm->scoreToBite())
        if (AchievementManager* manager = AchievementManager::instance()) manager->award(16);
}

void ScoreManager::deathDialog() {
    // 0x102A8290: the random table's next value (DAT_10397CA0[DAT_10399CA0++ & 0x7FF]) below the
    // probability
    const f32 draw = g_zd_RandomTable.next();
    if (!(draw < m_DeathDialogProba)) return;

    // The players list's slot 0 (0x102DBCF0(0)) and its game player's score (0x1019A170: +0x458).
    // [I] Without a player the DLL reads +0x458 of null; 0 here
    const PlayerManager* pm = PlayerManager::instance();
    const Player* player = pm ? pm->player(0) : nullptr;
    const u32 score = player ? player->score : 0;

    // The entry with the highest threshold not above the score (the last of equal ones)
    const DeathDialog* pick = nullptr;
    u32 best = 0;
    for (const DeathDialog& d : deathDialogs_)
        if (d.scoreToReach <= score && best <= d.scoreToReach) {
            pick = &d;
            best = d.scoreToReach;
        }
    if (!pick) return;

    // The generator's next (DAT_1035C010) modulo |the count| ([I] a count of 0 divides by zero in
    // the DLL: none in the data)
    const i32 count = std::abs(pick->subCount);
    const i32 sub = count ? i32(g_zd_Random.step()) % count : 0;
    if (DialogManager* dm = DialogManager::instance()) dm->ownerPlay(object, 0, false, pick->txdRank, sub, 3);
}

}  // namespace Rabbids
