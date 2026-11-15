#include "motion/sound_play.h"

#include "motion/mtn/modifier.h"
#include "motion/physics.h"
#include "snd/slib/slib_ai.h"

namespace motion {

i32 soundPlay(const zd_SLIB_Sound* sound, u32 surface, zd_OBJ* object, Modifier& modifier) {
    // 0x72ED60
    Physics* physics = Physics::instance();
    snd::SlibAi* slib = physics ? physics->sound : nullptr;
    if (!slib || !sound) return 0;
    const i32 variable = slib->zd_SwitchVariableGet(sound);  // vt+0x38
    if (variable != -1) slib->zd_SwitchSet(modifier.handle(), variable, i32(surface));  // vt+0x4C

    // 0x72C2F0's flags: bits 1 and 2 set, 4 to 0x40 clear (0xC33040 maps them to SLib's 0x20, the kits' player's)
    const i32 h = slib->zd_Play(sound, 3, modifier.handle());  // vt+0x64
    if (object) slib->zd_InstanceOwnerSet(h, object, 1, 1, 0xFF);  // vt+0x90
    return h;
}

}  // namespace motion
