#include "Motion/sound_play.h"

#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/physics.h"
#include "Sound/SLib/SlibAI.h"

namespace LyN::Motion {

i32 soundPlay(const SLibSound* sound, u32 surface, OBJ* object, Modifier& modifier) {
    // 0x72ED60
    Physics* physics = Physics::instance();
    LyN::Sound::SlibAi* slib = physics ? physics->sound : nullptr;
    if (!slib || !sound) return 0;
    const i32 variable = slib->switchVariableGet(sound);  // vt+0x38
    if (variable != -1) slib->switchSet(modifier.handle(), variable, i32(surface));  // vt+0x4C

    // 0x72C2F0's flags: bits 1 and 2 set, 4 to 0x40 clear (0xC33040 maps them to SLib's 0x20, the kits' player's)
    const i32 h = slib->play(sound, 3, modifier.handle());  // vt+0x64
    if (object) slib->instanceOwnerSet(h, object, 1, 1, 0xFF);  // vt+0x90
    return h;
}

}  // namespace LyN::Motion
