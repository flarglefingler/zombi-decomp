#pragma once

// MissionManager (header): rabbids::MissionManager, the one object (Mng_Mission.obj in _kit_interne) that holds the
// missions and their objectives, as the level scripts' mission calls reach it (activate, validate, silence, reset, the
// tests). Also here: the save's capture
// records (SaveMission, SaveObjective) and the recap banner entry (DisplayEntry). The members are defined in
// MissionManager.cpp (the missions) and Mission.cpp (the banners and the debug tree).
// Specified by docs/gameplay/flow/scripts.md 5 (the missions) and docs/engine.md Direct starts (the tools' fixture).

#include <vector>

#include "Abi/AiModel.h"
#include "Rabbids/Flow/Missions/Mission.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::MissionManager (hash 0x2E5D4D94, 0x130 bytes; registration 0x102E9D50, constructor
// 0x102E5970, vtable 0x1034F4C0): the missions and their objectives (docs/gameplay/flow/scripts.md
// 5), one object, Mng_Mission.obj in _kit_interne. The level scripts give, validate and test them
// (sharedLib::TriggerExec's and TriggerTest's mission methods); its update chains an objective
// done to the next, a mission done to the next, and shows the changes on the HUD (the recap
// banners, Rabbids/Flow/Missions/Mission.cpp).
namespace Rabbids {

class Hud;
class MissionRecap;

class MissionManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::MissionManager";

    // 0x102E5970: the global DAT_1039602C; the values (0x102E9D50: m_missions +0x34,
    // m_ReminderDialogs +0x44, m_genericObjectives +0x54, m_displayTree +0x64, the
    // durations +0x68..+0x7C, m_nextObjectiveActivationDelay +0x80); +0xAC = 1, then 0x102E7340
    explicit MissionManager(const reflx::View& values);
    ~MissionManager() override;

    // DAT_1039602C
    static MissionManager* instance();

    // 0x102E6C80 / 0x102E6D20: a line of the mission texts' file (the players list's menus' text owner,
    // its file 2, the rank, sub-rank 0): a mission's name (m_OasisRank_Name), an objective's line
    // (m_OasisRank_Text)
    static std::string text(i32 rank);

    // vt+0x10 (0x102E9B00): the banners' clock (+0xB0), +0x128, +0xC8, the reminder's latch (+0xCA,
    // +0xCC) cleared, +0xAC = 1; then 0x102E7340: the generic objectives out of the active missions
    // (0x102E6810), every mission's and objective's flags cleared with their markers off, the active
    // list emptied, the HUD's recap reset (displayRecapEvent 0 1, hideAllRecapEvent 1) and both
    // display queues emptied
    void reset() override;

    // vt+0x14 (0x102E8A60): each mission's index (+0x38) and each objective's (+0x4C, +0x48 its
    // mission's), the HUD's recap reset, the display queues emptied, the sound helper (+0xD0) on the
    // object with its list (+0x114); then the save's restore (0x101BE270, [I] no saves)
    void init() override;

    // vt+0x1C (0x102E8B50): nothing unless the game flow is in play (GF+0x84: 0x20 set, 0x40 and
    // 0x18 clear); the Prepper's reminder after 15 frames of a continued game (+0xCA); the active
    // missions' objectives (0x102E80D0), a mission done out of the list (0x102E82C0) with its next
    // mission activated; then the banners (Mission.cpp)
    void update(f32 dt) override;

    // 0x102E6A50: the active missions' count (+0xC0); 0x102E6A20: the place in m_missions (+0x38) of
    // the active list's entry, -1 past it (the GamePad's mission recap reads them)
    u32 activeCount() const { return u32(active_.size()); }
    i32 activeIndexAt(u32 i) const { return i < active_.size() ? active_[i]->index : -1; }

    // The finds: 0x102E6B40 (by number), 0x102E6B80 (by index), 0x102E6BB0 (an objective by numbers)
    s_mission* mission(i32 enumID);
    s_mission* missionAt(u32 index);
    s_objective* objective(i32 missionID, i32 objectiveID);

    // 0x102E6B00: the generic objective (m_genericObjectives, +0x58) of an enum; 0x102E6C50: the first
    // active mission (+0xBC) with m_HasGenericObjective_GetBackLostMissionItems (+0x26)
    s_objective* genericObjective(i32 enumID);
    s_mission* activeWithGenericObjective();

    // 0x102E68E0(type): the validation's sound (item 4); each active mission's objectives of that
    // generic type (+0x30) not validated made active and done (0x102E83F0) with the pad's flags 0x101;
    // for type 1 the mission's generic flag (+0x26) cleared and its active objectives not validated
    // started again (0x102E60A0(0)); whether any was found
    bool genericObjectiveDone(i32 type);

    // 0x102E7070: the mission activated (0x102E5FC0: unless validated, active, its banner queued, the
    // objective activated) and put in the active list (0x102E6190) even if it was validated; false
    // without the mission
    bool activate(i32 missionID, i32 objectiveID);

    // 0x102E71B0: the validation's sound (item 4); a plain objective (m_type 0) not yet validated is
    // validated and active (+0x38 = 0x101), the mission's completion's mask (0x102E7C00) when its
    // number is the mission's objective count, the pad's flags, each active player given the
    // objective's m_ScoreReward (0x10024280, 0x102A8160). False without the mission or the objective, or for an
    // objective of another type
    bool validate(i32 missionID, i32 objectiveID);

    // 0x102E8650: the mission and every objective validated, inactive, their markers off, out of the
    // active list; no banner
    bool missionSilence(i32 missionID);

    // 0x102E8740: the objective validated, inactive, its marker off; unless the mission was
    // validated, the mission validated (out of the active list) when all its objectives are, else
    // (re)marked active
    bool objectiveSilence(i32 missionID, i32 objectiveID);

    // 0x102E7560: a mission in the active list reset (0x102E74B0: its flags and its objectives'
    // cleared, their markers off) and out of it; false otherwise
    bool reset(i32 missionID);

    // The tests: 0x102E6E90, 0x102E6FB0, 0x102E6ED0, 0x102E6F40 (false without the mission or objective)
    bool missionActive(i32 id);
    bool missionValidated(i32 id);
    bool objectiveActive(i32 missionID, i32 objectiveID);
    bool objectiveValidated(i32 missionID, i32 objectiveID);

    // 0x102E6E20 (the macro map's screen, 0x10215B00): an active mission's (+0xBC) objective active with
    // that macro map level (m_MacroMapSector), but mission 0x12's of a type other than 0
    bool macroMapObjective(i32 level) const;

    struct SaveObjective {
        i32 id = 0;
        bool active = false;
        bool validated = false;
    };

    struct SaveMission {
        i32 id = 0;
        bool active = false;
        bool validated = false;
        std::vector<SaveObjective> objectives;
    };

    std::vector<SaveMission> saveCapture() const;  // 0x102E7850

    // 0x102E7850 does nothing while a restore runs (+0xC9): the activations the restore makes
    // capture the progress meanwhile (0x101BFC40), which would overwrite the record being read
    bool captureBlocked() const { return restoring_; }

    // 0x101BE270 -> 0x102E7600: the manager reset (0x102E7340), then each saved mission and objective
    // put back and, for an active objective of an active mission, activated again as a play would
    // (0x102E5FC0: the mission's and the objective's banners queued, the objective's voice line and
    // marker); nothing for an empty record list
    void saveRestore(const std::vector<SaveMission>& saved);

    // Ours (co-op, coop.md 12.42): a guest's missions are the host's. Its own progress (the update's missionStep) does not run; the
    // host's state (saveCapture's records, sent whenever they change) is followed here with the game's own steps, so its banners,
    // markers, voice lines and recap come as the host's did: a mission the host started started, an objective started or completed,
    // a mission completed; what this machine has that the host has not is put back without a show
    void coopFollow(const std::vector<SaveMission>& host);

    // +0xB4: the DRC manager's application 21 (+0x2A0, AIManager +0x5C: the mission recap), taken at the
    // first update with one (0x102E8B50) and kept (only the constructor clears it), which the validation
    // (0x10023F50) needs
    bool hasPlayer() const { return player_; }

    // tools (the direct-start fixture, docs/engine.md Direct starts): +0xB4 as the session's first
    // play frame leaves it; the update takes it there (0x102E8B50) and only the constructor clears
    // it (0x102E5970: the kit's Mng_Mission.obj, made once), so every arrival after a level's play
    // holds it
    void testPlayerTake();

    // One recap banner waiting or showing (0x24 bytes; 0x102E7A60, 0x102E7B90)
    struct DisplayEntry {
        i32 kind = -1;            // +0x00: 0 a mission's, 1 an objective's
        i32 phase = -1;           // +0x04: 1 activated, 0 validated, 2 going off
        i32 missionIndex = 0;     // +0x08
        i32 objectiveIndex = -1;  // +0x0C
        bool validated = false;   // +0x10: phase 0 seen
        bool skip = false;        // +0x11: superseded (its time jumps to 999)
        f32 time = 0;             // +0x14
        f32 duration = 0;         // +0x18
        bool send = true;         // +0x1C: the HUD's events due
        bool line = true;         // +0x1D: the mission's line sent with an objective's
        f32 delay = 0;            // +0x20: before it starts
    };

    // 0x102E8FC0(hide) (also 0x102E7340's end, with 1): the HUD's recap reset (0x1012ECC0(0, 1),
    // 0x1012F530(hide)) and both queues emptied; rabbids::SynchroLoading's trigger passes 0
    void recapReset(u8 hide = 1);

private:
    // The data members, in the object's order (offsets of the original's 0x130 bytes)

    // m_ReminderDialogs (+0x44, rabbids::ReminderDialogByMission): its m_Dialogs (+0x48 data, +0x4C
    // count), rabbids::ReminderDialogByMission::Entry, 0x14 bytes
    struct ReminderEntry {
        i32 mission = 0;    // +0x00 m_FromMission (an EnumRef)
        i32 objective = 0;  // +0x08 m_FromObjective (an EnumRef)
        i32 txdRank = -1;   // +0x10 m_Dialog.m_TxdRank (−1: no line)
    };

    // 0x102E7340: the generic objectives out of the missions (0x102E6810), every mission's and
    // objective's flags cleared with their markers off, the active list emptied, the HUD's recap
    // reset and both display queues emptied (reset's and the restore's first step)
    void stateReset();
    void missionStart(s_mission& missionData, i32 objectiveID);  // 0x102E5FC0
    void objectiveStart(s_objective& objectiveData, f32 delay);  // 0x102E60A0
    void activeAdd(s_mission* missionData);                      // 0x102E6190
    void activeRemove(const s_mission* missionData);
    bool missionStep(s_mission& missionData);                    // 0x102E80D0
    bool objectiveDone(const s_objective& objectiveData) const;  // 0x102E8240
    void objectiveComplete(s_objective& objectiveData);          // 0x102E83F0
    void missionComplete(s_mission& missionData);                // 0x102E82C0
    void completionMask(const s_mission& missionData);           // 0x102E7C00
    bool genericObjectivesRemove();                              // 0x102E6810

    // 0x102E7600's end: with the save's lost mission items (0x101BCE00), the generic objective of type
    // 1 (0x102E68A0) added to the active mission that has an item objective (m_type 1) active or
    // validated (the last such one but mission 0x12, which stands only alone; else the first active),
    // its index and mission's set, the mission's generic flag (+0x26) set, the objective started
    void genericObjectiveAdd();
    void objectiveReset(s_objective& objectiveData);  // 0x102E74F0

    // The objective's marker (m_MiniMapObjective: its rabbids::MiniMap_Objective's AI modifier,
    // 0x1001AFB0) applied or not
    void markerApply(const s_objective& objectiveData, bool apply) const;

    // 0x102E7310: an item of the manager's sound kit (0x10039F00 on the helper +0xD0, list +0x114)
    void sound(i32 item);

    // The inventory's count of an item type (0x101F6E30), for the item objectives and mission 18's
    // letters; 0 without the inventory's application
    i32 itemCount(i32 type) const;

    // 0x102E6FF0: an activation's banner stays up past its time (no backpack yet: the DRC manager
    // and neither the multiplayer bit nor its backpack, 0x102AC010)
    static bool bannerHeld();

    // --- the banners (Rabbids/Flow/Missions/Mission.cpp) ---
    // 0x102E7A60: a banner queued: an objective's (kind 1) on the objectives' queue unless its mission
    // has the generic objective and it isn't the generic one, a validation superseding the same
    // objective's activations; a mission's (kind 0) on the missions' queue, a validation superseding
    // the first activation of the same mission, +0xAC set when it's the only activation
    void entryAdd(i32 kind, i32 phase, i32 missionIndex, i32 objectiveIndex, f32 delay);

    // 0x102E5FC0's and 0x102E82C0's mission banners
    void missionEntryAdd(i32 phase, i32 missionIndex);

    // 0x102E7E50: one banner's frame; true when it's over
    bool entryStep(DisplayEntry& entry, f32 dt, Hud* hud, bool merged);

    // 0x102E8B50's end: once GF+0x84 bit 0 has been set for more than a second, the recap shown or
    // hidden (displayRecapEvent, sounds 1 / 2) and the first banner of one queue at a time stepped
    void displayUpdate(f32 dt);

    // 0x102E55C0 (`activeOnly`, its third argument, 1 from the reminder): the last entry whose
    // mission is active (or, without `activeOnly`, validated) and has no objective or an active one
    // (or, without `activeOnly`, a validated one); entry 0 without a mission is the default; −1 none
    i32 reminderPick(bool activeOnly);

    // 0x102E72C0: the picked entry's line (not −1) from file 0 of this object's text modifier,
    // sub-entry 0, priority 2 (DialogManager 0x10298830)
    void reminderPlay();

    // 0x102E61F0 with everything shown: the missions and their objectives as engine text (Mission.cpp)
    void treeDisplay();

    // The recap's +0x13C := 0x101 (its list to remake, its description to send again)
    void recapChanged();
    MissionRecap* recapApplication() const;  // 0x102AABF0(21)

    bool restoring_ = false;                       // +0xC9: a save restore runs (0x102E7600)
    std::vector<s_mission> m_missions;             // +0x34 m_missions
    std::vector<ReminderEntry> reminders_;         // +0x44 m_ReminderDialogs
    std::vector<s_objective> m_genericObjectives;  // +0x54 m_genericObjectives
    bool m_displayTree = false;                    // +0x64 m_displayTree (0 in the data and the class defaults)
    f32 missionActivationDuration_ = 0;            // +0x68
    f32 missionValidationDuration_ = 0;            // +0x6C
    f32 missionDeactivationDuration_ = 0;          // +0x70
    f32 objectiveActivationDuration_ = 0;          // +0x74
    f32 objectiveValidationDuration_ = 0;          // +0x78
    f32 objectiveDeactivationDuration_ = 0;        // +0x7C
    f32 nextObjectiveActivationDelay_ = 0;         // +0x80
    std::vector<DisplayEntry> missionEntries_;     // +0x8C (data +0x90, count +0x94)
    std::vector<DisplayEntry> objectiveEntries_;   // +0x9C (data +0xA0, count +0xA4)
    bool showMissions_ = true;                     // +0xAC: the missions' queue steps (else the objectives')
    f32 bannerClock_ = 0;                          // +0xB0
    bool player_ = false;                          // +0xB4 taken
    std::vector<s_mission*> active_;               // +0xBC (data), +0xC0 (count)
    bool reminderDone_ = false;                    // +0xCA
    u32 reminderFrames_ = 0;                       // +0xCC
    SoundKitPlayer sounds_;                        // +0xD0
    SoundInstanceList soundList_;                  // +0x114
    u32 recapFlags_ = 0;                           // +0x128: bit 0 the recap shown
};

}  // namespace Rabbids
