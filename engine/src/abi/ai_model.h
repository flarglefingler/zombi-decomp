#pragma once

#include "abi/handles.h"

namespace FIRe {
class Localizer;
}

// ai::Model (the DLL's name for it, string 0x10319CB0): the base of every gamecode class an
// object's AI modifier instantiates (rabbids::AIRoot and everything under it). The engine's AI
// modifier creates the instance through the class registrator (abi/reflx.h), fills in the
// object and the modifier it belongs to, initialises it once the object is complete, then calls
// its update every frame when the object pass reaches the modifier. Slots are the original's
// (rabbids::HumanPuppetFPS's vtable 0x10322AF8).
namespace ai {

class Model {
public:
    virtual ~Model() = default;

    // vt+0x10: the object's (re)init (0x632250) runs its modifiers' vt+0x1C; the AI modifier's
    // (0x7032B0) applies the instance's values again (0x704790, 0x7043D0), then calls this and arms
    // vt+0x18 (flag 0x10000000). rabbids::InteractiveTemplate: 0x10161D40 (CrouchArea 0x10179BB0);
    // PlayableActor: 0x100E7C70 (docs/player.md, Reset).
    virtual void zd_Reset() {}

    // vt+0x14 (HumanPuppetFPS: 0x1007B560): once the object has all its modifiers.
    virtual void zd_Init() {}

    // vt+0x18 (PlayableActor: 0x100E7280, HumanPuppetFPS: 0x1007B520): once, on the modifier's
    // first apply, before the update (0x702FA0 while the modifier's flag 0x10000000 is set).
    virtual void zd_Start() {}

    // vt+0x1C (0x10251910, rabbids::AIRoot's): the frame's update with TIME's dt; it calls
    // vt+0x48, +0x4C and +0x50 with it.
    virtual void zd_Update(f32 dt) {}

    // vt+0x3C: the instance's FIRe localizer (abi/fire.h), which the FIRe localizer's lookup asks its AI
    // instance for (0x708280); rabbids::FireLocalizer's (0x1024F4C0) is its +0x30, the others' none
    virtual FIRe::Localizer* zd_FireLocalizerGet() { return nullptr; }

    // Set by the engine before zd_Init: the object (+0x1C in the original) and this instance's
    // AI modifier on it (+0x20).
    zd_OBJ* object = nullptr;
    zd_MDF* modifier = nullptr;
};

}  // namespace ai
