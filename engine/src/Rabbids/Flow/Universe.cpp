#include "Rabbids/Flow/Universe.h"

#include "Gear/Logging/DebugSwitches.h"
#include "Rabbids/UserInterface/Menus/Developer/debug_input.h"
#include "Rabbids/UserInterface/Menus/Developer/debug_text.h"
#include <cmath>

#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Loading/LoadingManager.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Library/Interfaces.h"

namespace rabbids {

namespace {
Universe* g_universe = nullptr;  // DAT_10379E8C
}

Universe::Universe(const reflx::View& values) {
    // 0x1018F370
    g_universe = this;
    loading_ = std::make_unique<LoadingManager>(values.structField("m_LoadingManager"));  // +0x58, 0x101B1C70
    saves_ = std::make_unique<SaveManager>(values.element("m_SaveManager", 0));          // +0xA4, 0x101B9030
    loadingCine_ = values.keyField("m_LoadingCine").value_or(0);
    introCine_ = values.keyField("m_IntroCine").value_or(0);
    minimumSavingDisplayDuration_ = values.f32Field("m_MinimumSavingDisplayDuration").value_or(0.0f);
    m_ControlTweaks_DeadZonesPercentage = values.f32Field("m_ControlTweaks_DeadZonesPercentage").value_or(0.0f);
    cheats_ = CheatModes::make(values);  // +0x1068..+0x108C
    mapLauncher_ = Gear::debugFeature(Gear::DebugFeature::Launcher);  // +0x113A

    // m_missionList (+0x3C..+0x44): the launcher's rows, a {m_wogKey, m_wogName} each
    for (size_t i = 0, n = values.arraySize("m_missionList"); i < n; ++i) {
        const reflx::View entry = values.element("m_missionList", i);
        mapLauncherList_.push_back(
            {entry.keyField("m_wogKey").value_or(0), entry.stringField("m_wogName").value_or("")});
    }

    // +0x1139 (0x1018F507): bootEnvironment::Interface vt+0x18 == 2; on PC the territory is -1 (read
    // as 1), so japanVersion_ stays false, unless the exe's /Region:JP sets it to 2 (0x5FEA10 -> vt+0x14):
    // ZD_REGION=JP
    japanVersion_ = Gear::debugRegion() == 2;
    gameFlow_ = std::make_unique<GameFlow>();  // +0x10CC, 0x1019B040 (0x128 bytes)
}

Universe::~Universe() {
    if (g_universe == this) g_universe = nullptr;
}

Universe* Universe::instance() { return g_universe; }

void Universe::init() {
    // 0x1018F740
    saves_->init();      // 0x101BCE60
    gameFlow_->init();   // 0x101A0870
    // (DAT_1038D7B4 +0x60's +0x424 = 0, +0x41C = -1: [I] that manager isn't loaded here)
}

void Universe::update(f32 dt) {
    // (The developer menus' text of the last frame goes, their buttons of this one are read: before
    // BasicGlobal's update, which the object pass runs after the Universe's)
    DebugText::beginFrame();
    if (DebugText::available()) DebugInput::frame();

    // 0x1018F770
    gameFlow_->update(dt);  // 0x101A0D00
    loading_->update();     // 0x101B24C0
    saves_->update();       // 0x101C0280
}

void Universe::managerReset() {
    // 0x1018F7E0
    gameFlow_->directStartCheck();  // 0x1019CAC0
    f32 zone = std::fabs(m_ControlTweaks_DeadZonesPercentage);
    if (zone - 1e-07f < 0.0f) zone = 1e-07f;
    m_ControlTweaks_DeadZonesPercentage = zone;
    if (g_io_Interface) g_io_Interface->padDeadZoneSet(zone);  // vt+0x28
}

}  // namespace rabbids
