#include "Script/world_reinit.h"

#include "Script/ScriptNatives.h"
#include "Strings/StringSystem.h"

namespace LyN::Script {

void worldReinit() {
    // 0x618D10
    LyN::Strings::system().reset();  // 0x518BA0(&0xD94DA8)
    mainActorsClear();      // DAT_00DA7338..0xDA7344 = 0
}

}  // namespace LyN::Script
