#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Abi/AiModel.h"
#include "Rabbids/Flow/Cheats.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/UserInterface/Menus/DeveloperMenus.h"
#include "Gear/Types.h"
#include "Abi/Inspection.h"

// The session's root objects of the gamecode (header). Universe is the one AI model of the whole session: it owns the
// game flow, the loading manager and the save manager, and carries the developer cheat flags and a few options.
// BasicGlobal is the global AI of _global.obj (the font binding and the three developer menus). KeyByMission is the
// table of level states by mission progression that every state-loading object carries. The flow log is the tools'
// record of the flow's events (the original has none). MacromapState is the macro map's part of a player's save.
// Was: Universe.h (Universe), basic_global.h (BasicGlobal), key_by_mission.h (KeyByMission), flow_log.h (no class of
// its own), macromap_state.h (MacromapState).
// Specified in docs/gameplay/flow/campaign.md 1, docs/gameplay/flow/streaming.md 2, docs/gameplay/flow/macro_map.md 6
// and docs/debug_features.md.

namespace Rabbids {

class GameFlow;
class LoadingManager;
class SaveManager;

// rabbids::Universe (hash 0xCDD56B2C, 0x113C bytes; registration 0x1018F890, constructor 0x1018F370,
// vtable 0x103351E8): the one AI model of the whole session, which the engine makes at the boot
// from default.cfg's AI_UniverseData (rabbids_Universe.ai, the engine's AiNative/UniverseConfig.h) and applies
// first in every frame's object pass. It holds the game flow (+0x10CC), the loading manager (+0x58)
// and the save manager (+0xA4). docs/gameplay/flow/campaign.md 1.
class Universe final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::Universe";

    // 0x1018F370: the global DAT_10379E8C, the loading manager (0x101B1C70), the save manager
    // (0x101B9030), the game flow (0x1019B040); its values (m_LoadingCine, m_IntroCine,
    // m_MinimumSavingDisplayDuration, the loading manager's m_LoadingManager)
    explicit Universe(const reflx::View& values);
    ~Universe() override;

    // DAT_10379E8C
    static Universe* instance();

    // vt+0x14 (0x1018F740): the save manager's init (0x101BCE60), the game flow's (0x101A0870), and
    // the AI manager's +0x60 ([I] not loaded here: skipped)
    void init() override;

    // vt+0x1C (0x1018F770): the game flow (0x101A0D00), the loading manager (0x101B24C0) and the save
    // manager (0x101C0280), in that order
    void update(f32 dt) override;

    // 0x1018F7E0, the AI manager's reset (rabbids::AIManager vt+0x10, 0x10285070): the game flow's
    // direct start (0x1019CAC0), then +0x1090 m_ControlTweaks_DeadZonesPercentage (kept as |x|, at
    // least 1e-7) to io::Interface vt+0x28: the pad threshold of the interface (0xBB4D00)
    void managerReset();

    GameFlow& gameFlow() { return *gameFlow_; }         // +0x10CC
    LoadingManager& loading() { return *loading_; }     // +0x58
    SaveManager& saves() { return *saves_; }            // +0xA4
    const SaveManager& saves() const { return *saves_; }

    u32 loadingCine() const { return loadingCine_; }    // m_LoadingCine (CineEVT_BK_Loading.obj)
    u32 introCine() const { return introCine_; }        // m_IntroCine (CineEVT_INTRO.obj)
    f32 minimumSavingDisplayDuration() const { return minimumSavingDisplayDuration_; }  // +0x4C

    bool ammoUnlimited() const { return cheats_.ammoUnlimited; }  // +0x1070 m_CheatMode_AmmoUnlimited

    // The developer flags (+0x1068..+0x108C): all off in retail; the DLL's developer menus and
    // ZD_CHEATS / ZD_DEBUG_DISPLAYS set them (docs/debug_features.md)
    CheatModes& cheats() { return cheats_; }
    const CheatModes& cheats() const { return cheats_; }

    // +0x113A: the top menu's MAP LAUNCHER row and its action 4 (0x101ADC40, 0x101ADD70). 0x1018F370
    // clears it and no code sets it; ZD_MAP_LAUNCHER sets it ([I], docs/deviations.md T346)
    bool mapLauncher() const { return mapLauncher_; }

    // The level list the launcher shows (m_missionList, +0x40/+0x44: rabbids::mapLauncherParams
    // {m_wogKey, m_wogName}) in the data's order
    struct MapLauncherEntry {
        u32 wogKey = 0;
        std::string name;
    };

    const std::vector<MapLauncherEntry>& mapLauncherList() const { return mapLauncherList_; }

    // +0x1139 (0x1018F507: the boot environment's territory, bootEnvironment::Interface vt+0x18, is 2).
    // The PC's reports -1, read as 1 (docs/gameplay/gore.md 10), so this is false: Test_IsJapanVersion's
    // (0x10030DA0) answer
    bool japanVersion() const { return japanVersion_; }

    // +0x10D5, an option of the block at +0x10D0 (its constructor 0x1018E0D0 sets it; the options'
    // reset 0x1018E490, category 4, to "the audio language is the text one's", 0 for the Japanese
    // version; the options menu's item 7 toggles it, 0x101A9BF0): the dialogues' subtitles hidden
    // (0x102988A0). [I] No profile or options menu here: the constructor's 1, English voices with English
    // texts; the tools' --subtitles clears it as the menu would
    bool subtitlesOff() const { return subtitlesOff_; }
    void subtitlesOffSet(bool off) { subtitlesOff_ = off; }

private:
    std::unique_ptr<LoadingManager> loading_;
    std::unique_ptr<SaveManager> saves_;
    std::unique_ptr<GameFlow> gameFlow_;
    u32 loadingCine_ = 0;
    u32 introCine_ = 0;
    f32 minimumSavingDisplayDuration_ = 0;
    f32 m_ControlTweaks_DeadZonesPercentage = 0;  // +0x1090 m_ControlTweaks_DeadZonesPercentage
    CheatModes cheats_;
    bool mapLauncher_ = false;
    std::vector<MapLauncherEntry> mapLauncherList_;
    bool japanVersion_ = false;  // +0x1139
    bool subtitlesOff_ = true;  // +0x10D5
};

// _global.obj's AI, class 0x86A54A12, vtable 0x10335128.
// The font binding is mirrored; the developer menus (+0x38, +0x3C, +0x40, Rabbids/UserInterface/Menus/Developer)
// are made as the constructor makes them and only show with ZD_DEBUG=menu.
class BasicGlobal final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::BasicGlobal";
    explicit BasicGlobal(const reflx::View& values);
    ~BasicGlobal() override;
    static BasicGlobal* instance(); // DAT_10379DEC
    void reset() override;

    // vt+0x1C (0x1018DE90): the three developer menus' update
    void update(f32 dt) override;
    DeveloperMenus& menus() { return menus_; }

    // +0x4C: set while the game flow's state 0x16 (the developer pause) holds the world
    void pausedSet(bool on) { paused_ = on; }
    bool paused() const { return paused_; }

private:
    u32 m_Fonts = 0;  // m_Fonts, +0x28
    DeveloperMenus menus_;  // +0x38, +0x3C, +0x40
    bool paused_ = false;   // +0x4C
};

// rabbids::KeyByMission: a table of level states by mission progression, which every object that
// loads a state carries (docs/gameplay/flow/streaming.md 2): its m_Keys, each a
// rabbids::KeyByMission::Entry (0x14 bytes: m_FromMission +0 and m_FromObjective +8, data::EnumRef
// values; m_Key +0x10, the state).
struct KeyByMission {
    struct Entry {
        i32 fromMission = 0;    // +0
        i32 fromObjective = 0;  // +8
        u32 key = 0;            // +0x10
    };

    KeyByMission() = default;
    explicit KeyByMission(const reflx::View& values);

    // 0x101B1B70: the last entry whose mission is active (or, unless `activeOnly`, validated) and whose
    // objective (0: any) is too; entry 0 with no mission always counts. -1 for none (or without the
    // mission manager)
    i32 pick(bool activeOnly) const;

    // 0x101B1F40: the state of the pick (any progression), else entry 0's, else none (0)
    u32 key() const;

    std::vector<Entry> keys;  // m_Keys (+4 data, +8 count)
};

// A data::EnumRef field's value (m_value; its m_enumKey isn't read)
i32 enumValue(const reflx::View& values, const char* fieldName);

// Tools only (docs/deviations.md #7): the game flow's states and events, the sequences' completions
// and the missions' changes as the gamecode makes them, which ZOMBI --headless --flow, --seq and --missions
// print (Abi/Inspection.h, RabbidsTools::flowEventsGet). The original has no such record.
void flowLogAdd(const FlowEvent& event);

// A minimap's event (FlowEvent::kMinimap)
inline void minimapLog(i32 a, OBJ* object = nullptr, i32 b = 0, i32 c = 0) {
    FlowEvent event;
    event.kind = FlowEvent::kMinimap;
    event.a = a;
    event.b = b;
    event.c = c;
    event.object = object;
    flowLogAdd(event);
}

// A scanner's event (FlowEvent::kScanner)
inline void scannerLog(i32 a, OBJ* object = nullptr, i32 b = 0, i32 c = 0) {
    FlowEvent event;
    event.kind = FlowEvent::kScanner;
    event.a = a;
    event.b = b;
    event.c = c;
    event.object = object;
    flowLogAdd(event);
}

// The events since the last call
std::vector<FlowEvent> flowLogTake();

// rabbids_save::MacromapState (hash 0xB7E778EB, 0x74 bytes, registration 0x101B6AF0): the player's
// macromapState (rabbids_save::Player), the save manager's +0xCC8, which the GamePad's macro map
// fills at the snapshot (0x101BFD50 -> 0x101BFC00 -> 0x10214E90) and reads back at the player's
// state's load (0x101BE380 -> 0x101BE220 -> 0x10214A30). Every field is a u32 (type 6); the arrays
// hold 0 or 1 (docs/gameplay/flow/macro_map.md 6)
struct MacromapState {
    std::vector<u32> visibleLevelParts;  // +0x00: each level's visited flag (20)
    std::vector<u32> visibleShelter;     // +0x10: each level's shelter (20)
    std::vector<u32> visibleSewer;       // +0x20: each level's manhole (20)
    std::vector<u32> visibleLinks;       // +0x30: each link open (10)
    std::vector<u32> visibleNames;       // +0x40: each region's name shown (10)
    std::vector<u32> visiblePins;        // +0x50: each level's pin (20)
    i32 zombiePlayerLevel = 0;           // +0x60: the zombie's place (the map's +0x7B8)
    i32 objectiveLevel = 0;              // +0x64: the objective's place (+0x7BC)
    i32 missionItemsLevel = 0;           // +0x68: the objectives' highlight (+0x7C0)
    i32 currentShelter = 0;              // +0x6C: the shelter (+0x7B4)
    i32 currentLevel = 0;                // +0x70: the current place (+0x7B0; written, never read back)
};

}  // namespace Rabbids
