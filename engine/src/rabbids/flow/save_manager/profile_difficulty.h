#pragma once

#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/universe.h"

// The difficulty the profile holds, as the gamecode reads it. The DLL has two one-line readers on the
// universe's save manager (U+0xA4): 0x101BD080 returns the byte at SM+0xAFD (the profile's easyMode,
// "Chicken", written by 0x101BE870) and 0x101BD280 the byte at SM+0xAFE (survivorMode, the Survival
// slot). They are the only code that touches those bytes (the DLL has no other access to the two
// offsets); the zombies' health, punch and helmet values (rabbids::BunnyActor 0x100967E0, 0x10096730,
// 0x10260200...) and the player's stamina (rabbids::PlayableActor 0x100E09F0...) choose their numbers
// by them: Easy first, then Survivor, else Normal.
//
// Without a universe (a tool that runs no session) neither is set: Normal.
namespace rabbids {

inline bool zd_ProfileEasy() {
    const Universe* universe = Universe::instance();
    return universe && universe->saves().casual();  // 0x101BD080
}

inline bool zd_ProfileSurvivor() {
    const Universe* universe = Universe::instance();
    return universe && universe->saves().survivorMode();  // 0x101BD280
}

}  // namespace rabbids
