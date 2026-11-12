#include "rabbids/flow/universe.h"

#include <cmath>

#include "rabbids/flow/game_flow.h"
#include "rabbids/flow/loading_manager.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/interfaces.h"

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
    deadZonesPercentage_ = values.f32Field("m_ControlTweaks_DeadZonesPercentage").value_or(0.0f);
    ammoUnlimited_ = values.boolField("m_CheatMode_AmmoUnlimited").value_or(false);
    // +0x1139 (0x1018F507): bootEnvironment::Interface vt+0x18 == 2; on PC the territory is -1 (read
    // as 1), so japanVersion_ stays false. (The debug and cheat fields: not read here)
    gameFlow_ = std::make_unique<zd_GameFlow>();  // +0x10CC, 0x1019B040 (0x128 bytes)
}

Universe::~Universe() {
    if (g_universe == this) g_universe = nullptr;
}

Universe* Universe::instance() { return g_universe; }

void Universe::zd_Init() {
    // 0x1018F740
    saves_->init();      // 0x101BCE60
    gameFlow_->init();   // 0x101A0870
    // (DAT_1038D7B4 +0x60's +0x424 = 0, +0x41C = -1: [I] that manager isn't loaded here)
}

void Universe::zd_Update(f32 dt) {
    // 0x1018F770
    gameFlow_->update(dt);  // 0x101A0D00
    loading_->update();     // 0x101B24C0
    saves_->update();       // 0x101C0280
}

void Universe::managerReset() {
    // 0x1018F7E0
    gameFlow_->directStartCheck();  // 0x1019CAC0
    f32 zone = std::fabs(deadZonesPercentage_);
    if (zone - 1e-07f < 0.0f) zone = 1e-07f;
    deadZonesPercentage_ = zone;
    if (g_io_Interface) g_io_Interface->zd_PadDeadZoneSet(zone);  // vt+0x28
}

}  // namespace rabbids
