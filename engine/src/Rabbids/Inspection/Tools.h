#pragma once

// Tools only, not in the original DLL: the gamecode's side of ZOMBI's headless mode and window, the class behind
// the rabbidsToolsGet export (Abi/Inspection.h; docs/deviations.md #7). The members are in files by concern:
// Inspection/*Inspection.cpp read the gamecode's state for the tools' tables and the viewer's title,
// TestSupport/*TestSupport.cpp are the fixtures the check scripts need (they set state).

#include <vector>

#include "Abi/Inspection.h"

namespace Rabbids {

class BunnyActor;
class Puppet;

}  // namespace Rabbids

namespace Rabbids::Inspection {

// A puppet's water fields (docs/gameplay/water.md 3)
WaterState waterState(const Puppet& puppet);

class Tools final : public RabbidsTools {
public:
    bool mountedWeaponGet(OBJ* object, MountedWeaponState* out) override;

    bool ladderGet(OBJ* object, LadderState* out) override;

    bool c4Get(OBJ* object, C4State* out) override;

    bool mineGet(OBJ* object, MineState* out) override;

    bool destructibleGet(OBJ* object, DestructibleState* out) override;

    bool explosionGet(OBJ* object, ExplosionState* out) override;

    void playerStartSet(const Gear::Mat4* start) override;

    void playerTeleport(const Gear::Mat4* to) override;

    bool playerSpawned() override;

    void aimSnapVector(const AimSnapCase& snapCase, f32 out[2]) override;

    PlayerObjects playerObjectsGet() override;

    SurvivorLook survivorLookGet() override;

    bool actionHeld(u32 action) override;

    PlayerState playerStateGet() override;

    i32 bulletsGet(BulletInfo* out, i32 max) override;

    i32 shotsGet(ShotInfo* out, i32 max) override;

    bool playerWeaponGive(u32 entityKey, i32 clip, i32 reserve) override;

    void playerSurfaceGet(i32* material, f32* noiseRadius) override;

    i32 stimuliGet(StimulusInfo* out, i32 max) override;

    void playerPafSend(u32 type, f32 damage, i32 f2C, f32 fromDegrees) override;

    // The living zombie nearest the player (its body), for the test switches
    const Puppet* nearestZombie() const;

    // ... and its actor
    const BunnyActor* nearestZombieActor() const;

    bool zombieReset(char* text, i32 size) override;

    i32 lootCallbacksGet(LootCallbackState* out, i32 max) override;

    bool gamerTagGet(char* text, i32 size) override;

    bool zombiePafSend(u32 type, f32 damage, i32 weaponType, i32 part) override;

    bool objectPafSend(OBJ* object, u32 type, f32 damage, i32 weaponType, i32 part) override;

    i32 scriptMethodCall(OBJ* object, const char* className, i32 rank, const char* method, u32 argument, u32 argument1,
                         OBJ* stockObject) override;

    i32 sequencerTriggersRun(OBJ* object, i32 index, bool execution) override;

    bool zombieOmniscientSet(OBJ* spawner) override;

    bool zombieSpawnerEvolvedSet(OBJ* spawner) override;

    bool zombieSpawnerRoamingRadiusSet(OBJ* spawner, f32 radius) override;

    bool zombieSpawnerItemAdd(OBJ* spawner, i32 type, i32 count) override;

    i32 pafsGet(PafInfo* out, i32 max) override;

    i32 doorsGet(DoorState* out, i32 max) override;

    void localSecondSet(i32 second) override;

    void criticalRollForce(bool on) override;

    i32 flowStateGet() override;

    bool debugMenuOpen() override;

    void debugMenuKey(i32 button) override;

    bool debugMenuActive() override;

    i32 debugTextGet(DebugTextLineReport* out, i32 max) override;

    i32 developerRowsGet(DeveloperRowReport* out, i32 max) override;

    bool developerRowPress(const char* group, const char* word, const char* value, char* answer,
                           i32 answerSize) override;

    void saveServiceStart() override;

    void saveServiceStep() override;

    bool saveServiceReady() override;

    bool saveContinue(u32 slot) override;

    bool saveDifficultyGet(bool* easy, bool* survivor) override;

    void testChickenSet(bool on) override;

    void testSurvivalSet(bool on) override;

    void testSequenceDone(i32 map, u32 sequencerKey, u32 index) override;

    void testActivatorDone(i32 map, u32 eventKey) override;

    void testMissionPlayerTake() override;

    bool testAreaChange(u32 state, i32 mapId) override;
    void coopFrame(f32 dt) override;

    bool bedUse(u32 objectKey) override;

    i32 playerZombieLootTake() override;

    void torchFull() override;

    i32 flowEventsGet(FlowEvent* out, i32 max) override;

    bool missionAct(i32 action, i32 mission, i32 objective) override;

    bool subtitlesShow(bool show) override;

    void inventoryStateSet(const InventoryStateInfo* state) override;

    bool profileSelect(bool rebirth) override;

    bool inventoryItemGive(i32 type, i32 count, i32 countMax) override;

    bool drcLevelSet(i32 level) override;

    PlayerScore playerScoreGet() override;

    DrcInfo drcGet() override;

    WorkbenchInfo workbenchGet(u32 benchKey) override;

    MacroMapInfo macroMapGet() override;

    CctvInfo cctvGet() override;

    bool shortcutDiscover(i32 shortcutId) override;

    WeatherInfo weatherGet() override;

    bool weatherSet(i32 target) override;

    InventoryInfo inventoryGet() override;

    i32 goreEventsGet(GoreEvent* out, i32 max) override;

    i32 matAnimChannelSet(i32 target, i32 channel, bool on) override;

    bool matAnimChannelGet(f32 out[3]) override;

    i32 zombiesGet(ZombieState* out, i32 max) override;

    bool zombieInspect(OBJ* object, ZombieState* out) override;

    i32 playerZombiesGet(ZombieState* out, i32 max) override;

    static void zombieFill(ZombieState& state, const BunnyActor* actor);

    i32 lootsGet(LootState* out, i32 max, bool* looting, i32* lootCount, i32 (*entries)[3]) override;

    i32 ressourcesGet(RessourceState* out, i32 max, i32* areas, i32 maxAreas, i32* scanned, bool* dealt,
                      i32* place) override;

    i32 pickupsGet(PickupState* out, i32 max) override;

    i32 commodesGet(CommodeState* out, i32 max) override;

    // matAnimChannelSet's target: a puppet whose Shape_Manager's channel was switched, or the weapon's
    // levels its helper matched (the object, the instance and the level)
    Puppet* matAnimPuppet_ = nullptr;
    i32 matAnimChannel_ = 0;
    struct MatAnimLevel {
        OBJ* object = nullptr;
        i64 inst = 0, level = 0;
    };
    std::vector<MatAnimLevel> matAnimLevels_;
};

}  // namespace Rabbids::Inspection
