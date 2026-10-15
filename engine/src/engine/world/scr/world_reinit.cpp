#include "scr/world_reinit.h"

#include "scr/native_host.h"
#include "str/system.h"

namespace scr {

void zd_WorldReinit() {
    // 0x618D10
    str::system().reset();  // 0x518BA0(&0xD94DA8)
    mainActorsClear();      // DAT_00DA7338..0xDA7344 = 0
}

}  // namespace scr
