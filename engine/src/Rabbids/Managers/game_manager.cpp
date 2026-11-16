#include "Rabbids/Managers/game_manager.h"

#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/Gameplay/Interactive/interactive_template.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

GameManager::GameManager(const reflx::View& values) {
    weaponsRead(values);
    m_IngameMenuSoundBank = values.keyField("m_IngameMenuSoundBank").value_or(0);
    for (size_t i = 0, n = values.arraySize("m_EllipseList"); i < n; i++)
        m_EllipseList.push_back(values.keyElement("m_EllipseList", i).value_or(0));
    shortcutsRead(values);
    m_SkipRTCPromptDuration = values.f32Field("m_SkipRTCPromptDuration").value_or(0.0f);  // +0xDC
    m_LifePool = values.i32Field("m_LifePool").value_or(-1);  // +0x30
    m_MapType = values.i32Field("m_MapType").value_or(0);     // +0x34
}

GameManager::~GameManager() {
    if (AIManager* m = AIManager::instance(); m && m->game() == this) m->gameSet(nullptr);
}

void GameManager::init() {
    // 0x10289E20
    if (!hud_) hud_ = std::make_unique<Hud>(0, 4);
    if (AIManager* m = AIManager::instance()) m->gameSet(this);

    // 0x1028A130: m_IngameMenuSoundBank resolves to the kit-bearing object;
    // its sound helper at +0x470 is reinitialised on every world reset.
    OBJ* bank = m_IngameMenuSoundBank && g_ai_EngineInterface ? g_ai_EngineInterface->objectGet(m_IngameMenuSoundBank)
                                                              : nullptr;

    ingameMenuSounds_.init(bank);
}

void GameManager::worldInit() {
    // 0x10289080
    // The cinematics' background list emptied (0x10289E70) and the current one (+0x518) dropped
    if (PlayerManager* pm = PlayerManager::instance()) pm->cinematicReset();

    // 0x101B3320: the save manager's shortcuts (+0xD50) restored (0x101BE6B0 -> 0x101B3430), then the
    // two discovered
    if (const Universe* u = Universe::instance()) shortcutsRestore(u->saves().shortcuts());
    shortcutsCount();
    scannables_.clear();  // (+0x4F0, their handles let go, 0x10042030)
    markers_.clear();     // (+0x4E0)
}

GameManager* GameManager::instance() {
    const AIManager* m = AIManager::instance();
    return m ? m->game() : nullptr;
}

bool GameManager::hudGaugesShown() const {
    const PlayerManager* pm = PlayerManager::instance();
    return !pm || !pm->cinematicHidesHUD();  // 0x10288C10
}

bool GameManager::crosshairShown() const {
    const PlayerManager* pm = PlayerManager::instance();
    return !pm || !pm->cinematicHidesCrosshair();  // 0x10288BC0
}

bool GameManager::stickRead() const {
    const PlayerManager* pm = PlayerManager::instance();
    return !pm || !pm->cinematicLocksInputs();  // 0x10288D60
}

bool GameManager::allows2A() const {
    const PlayerManager* pm = PlayerManager::instance();
    return !pm || !pm->cinematicHidesPlayers();  // 0x10288CB0
}

bool GameManager::allows2C() const {
    const PlayerManager* pm = PlayerManager::instance();
    return !pm || !pm->cinematicHidesNPCs();  // 0x10288C60
}

Hud* gameHud() {
    const GameManager* g = GameManager::instance();
    return g ? g->hud() : nullptr;
}

void promptToHud(const InteractiveTemplate& t, bool show, const std::string& text) {
    Hud* hud = gameHud();
    i32 icon = -1;
    if (hud && t.user() && t.user()->controller)
        icon = Hud::icon(t.user()->controller->inputType(), t.primaryAction(), 0);
    if (hud) hud->activeTextSet(show, text, icon);
}

void GameManager::managerUpdate(f32) {
    // 0x10289910: the current cinematic's skip (PlayerManager::cinematicSkipUpdate)
    if (PlayerManager* pm = PlayerManager::instance()) pm->cinematicSkipUpdate(m_SkipRTCPromptDuration);
}

}  // namespace rabbids
