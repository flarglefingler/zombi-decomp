#pragma once

#include "abi/handles.h"
#include "gear/math.h"
#include "gear/types.h"

// What the minimap's sonar finds (0x1C bytes, no vtable or RTTI, so zd_; constructor 0x101F0F30,
// reset 0x101F12E0): a sonar-visible thing's entry, embedded in what it marks (a
// rabbids::SonarActorMdl's +0x30, the zombie actor's +0xEB8), which the players list keeps by its
// address while it's registered (the PlayerManager's +0x1154, 0x101F0F60). The sonar
// (rabbids::MiniMap, 0x101ECBE0) reads the object, the position and the flags of each, and the
// byte its owner keeps past it (+0x20: [I] none of the mirrored owners sets it).
// docs/gameplay/minimap.md 4.
namespace rabbids {

class PlayerManager;

struct zd_SonarActor {
    zd_OBJRef* object = nullptr;  // +0x00: what it marks (a reference)

    // +0x04: detectable now (the owner's update: the zombie's while alive and its puppet not in
    // mode 6, 0x1009AFF0; a SonarActorMdl's always once registered, 0x101F1490)
    bool detectable = false;
    core::Vec3 position{};        // +0x08: where its object was at its owner's last update
    i32 cycle = 0;                // +0x14: the sonar cycle (the minimap's +0x1EC) that last found it
    bool registered = false;      // +0x18: in the players list's
    bool ownerFlag = false;       // +0x20 (the owner's): found without a sonar running

    // [I] The players list it was put on: an entry that goes while still listed (its object no longer
    // resolving when it's taken out by object, 0x101F1150, or another players list being the one at
    // hand) leaves it by its address, where the DLL's list keeps a stale address (docs/deviations.md T220)
    mutable PlayerManager* listedIn = nullptr;

    zd_SonarActor() = default;
    zd_SonarActor(const zd_SonarActor& o)
        : object(o.object), detectable(o.detectable), position(o.position), cycle(o.cycle), registered(o.registered),
          ownerFlag(o.ownerFlag) {}
    zd_SonarActor& operator=(const zd_SonarActor&) = delete;
    ~zd_SonarActor();

    // 0x101F10D0: the reference to `owner` taken, then (with the players list) added to it unless
    // it's there already (0x101F0F60: an entry of the same object), registered
    void registerAs(zd_OBJ* owner);

    // 0x101F12C0: (with the players list) out of it (0x101F1150: the first entry of the same
    // object), not registered
    void unregister();

    // 0x101F12E0: the reference released, every field back to the constructor's
    void reset();
};

}  // namespace rabbids
