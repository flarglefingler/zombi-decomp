#include "rabbids/characters_cycling_manager.h"

#include "rabbids/tuning.h"

namespace rabbids {

namespace {
CharactersCyclingManager* g_instance = nullptr;
}

CharactersCyclingManager::CharactersCyclingManager(const reflx::View& manager) {
    fixedPartFirst_ = Tuning(manager, kClassName).key("m_PlayerPuppetFixedPartFirst");
}

CharactersCyclingManager::~CharactersCyclingManager() {
    if (g_instance == this) g_instance = nullptr;
}

void CharactersCyclingManager::zd_Init() { g_instance = this; }

CharactersCyclingManager* CharactersCyclingManager::instance() { return g_instance; }

}  // namespace rabbids
