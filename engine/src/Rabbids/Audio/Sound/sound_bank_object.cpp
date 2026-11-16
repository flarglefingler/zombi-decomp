#include "Rabbids/Audio/Sound/sound_bank_object.h"

#include "Rabbids/Managers/characters_cycling_manager.h"

namespace rabbids {

void SoundBankObject::init() {
    // 0x102BDD50: through the game's managers (DAT_1038D7B4 +0x8C, the characters manager; [I]
    // found as the one in the world), 0x102BD710 sets its +0xF4
    if (CharactersCyclingManager* m = CharactersCyclingManager::instance()) m->setSoundBankObject(this);
}

}  // namespace rabbids
