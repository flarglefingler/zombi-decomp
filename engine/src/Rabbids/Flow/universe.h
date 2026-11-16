#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Abi/ai_model.h"
#include "Rabbids/Flow/cheat_modes.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::Universe (hash 0xCDD56B2C, 0x113C bytes; registration 0x1018F890, constructor 0x1018F370,
// vtable 0x103351E8): the one AI model of the whole session, which the engine makes at the boot
// from default.cfg's AI_UniverseData (rabbids_Universe.ai, the engine's AiNative/universe.h) and applies
// first in every frame's object pass. It holds the game flow (+0x10CC), the loading manager (+0x58)
// and the save manager (+0xA4). docs/gameplay/flow/campaign.md 1.
namespace rabbids {

class GameFlow;
class LoadingManager;
class SaveManager;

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

    GameFlow& gameFlow() { return *gameFlow_; }      // +0x10CC
    LoadingManager& loading() { return *loading_; }     // +0x58
    SaveManager& saves() { return *saves_; }            // +0xA4
    const SaveManager& saves() const { return *saves_; }

    u32 loadingCine() const { return loadingCine_; }    // m_LoadingCine (CineEVT_BK_Loading.obj)
    u32 introCine() const { return introCine_; }        // m_IntroCine (CineEVT_INTRO.obj)
    f32 minimumSavingDisplayDuration() const { return minimumSavingDisplayDuration_; }  // +0x4C

    // +0x10D5, an option of the block at +0x10D0 (its constructor 0x1018E0D0 sets it; the options'
    // reset 0x1018E490, category 4, to "the audio language is the text one's", 0 for the Japanese
    // version; the options menu's item 7 toggles it, 0x101A9BF0): the dialogues' subtitles hidden
    // (0x102988A0). [I] No profile or options menu here: the constructor's 1, English voices with English
    // texts; the tools' --subtitles clears it as the menu would
    bool ammoUnlimited() const { return cheats_.ammoUnlimited; } // +0x1070 m_CheatMode_AmmoUnlimited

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
    bool subtitlesOff() const { return subtitlesOff_; }
    void subtitlesOffSet(bool off) { subtitlesOff_ = off; }

private:
    std::unique_ptr<LoadingManager> loading_;
    std::unique_ptr<SaveManager> saves_;
    std::unique_ptr<GameFlow> gameFlow_;
    u32 loadingCine_ = 0, introCine_ = 0;
    f32 minimumSavingDisplayDuration_ = 0;
    f32 m_ControlTweaks_DeadZonesPercentage = 0;  // +0x1090 m_ControlTweaks_DeadZonesPercentage
    CheatModes cheats_;
    bool mapLauncher_ = false;
    std::vector<MapLauncherEntry> mapLauncherList_;
    bool japanVersion_ = false;  // +0x1139
    bool subtitlesOff_ = true;  // +0x10D5
};

}  // namespace rabbids
