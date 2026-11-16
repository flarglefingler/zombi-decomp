#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Entity/entity_handle.h"

// The paf: the gamecode's damage message (0x58 bytes, constructor 0x10010500). Whoever hurts an
// object sends one to the object's rank-0 modifier (0x10010780): every listener registered for
// that modifier (the global list DAT_1035C364, records {modifier, instance, method},
// 0x100106E0) gets it at once. An actor listens on its puppet's rank-0 modifier with
// "Callback_Paf" (0x102553C0, 0x102529E0) and queues it for its next update (Rabbids/Entity/Actor.h).
// docs/gameplay/melee.md 5.2.
namespace Rabbids {

// A hit's body-part record (0x24 bytes, made by 0x10050600; the paf's +0x38 list): the flags
// (bit 0 set; bits 1-2 the hit body's kind, its body vt+0xC; from bit 3 the body part, the hit
// shape's vt+8), a position, the hit's normal, the surface's material and a count: 1 for the
// melee hits; for a bullet's, the order of the object along its ray (0x100576E0: 0 for the first
// object met), which its paf record keeps (+0x48).
struct DamageInfoBodyPart {
    u16 flags = 0;        // +0
    Gear::Vec3 position;  // +4
    Gear::Vec3 normal;    // +0x10
    u32 material = 0;     // +0x1C
    i32 count = 0;        // +0x20
    i32 kind() const { return (flags >> 1) & 3; }
    i32 part() const { return flags >> 3; }

    // 0x10050600's flags: 1 | kind << 1 | part << 3 (the u16 keeps the low bits)
    static u16 flagsOf(u8 kind, u8 part, bool one) {
        return u16(u16(one ? 1 : 0) | u16((u16(kind & 3) | u16(u16(part) << 2)) * 2));
    }
};

struct DamageInfo {
    MDF* target = nullptr;        // +0: the modifier it was sent to
    u32 type = 0;                    // +4: the projectile type (bits: 0x100 bullets, 0x8000 push, 0x100000 melee...)
    Gear::Vec3 dir;                  // +8: where it comes from, as a direction
    f32 damage = 0;                  // +0x14
    f32 impulse = 0;                 // +0x18
    Gear::Vec3 pos;                  // +0x1C: where it hit
    i32 weaponType = 0;              // +0x28: the sender's m_WeaponType (6 the bat, 9 the boots, -1 none)
    i32 f2C = 0;                     // +0x2C: (the player's receiver: the vomit screen instead of the hit screen)
    i32 f30 = 0;                     // +0x30: (type 0x400's object)
    EntityHandle sender;          // +0x34 (0x1025C820)
    std::vector<DamageInfoBodyPart> parts;  // +0x38
    OBJRef* f50 = nullptr;        // +0x50: an object reference (the zombie's receiver resolves it)
};

// A listener's method: its instance and the paf (the DLL's callback gets a descriptor
// {the 0x58 bytes, 0x58, the type id 0x1CA46, 0}).
using PafCallback = void (*)(ai::Model* instance, const DamageInfo& paf);

// 0x100106E0: `instance` (found through its AI modifier, ai::EngineInterface vt+0x2C) listens to
// the pafs sent to `target` with its method of that name. [I] The method is passed as a function
// (docs/deviations.md T11).
void pafListenerAdd(MDF* target, ai::Model* instance, PafCallback callback);

// 0x10010840: that listener's record taken out
void pafListenerRemove(MDF* target, ai::Model* instance, PafCallback callback);

// The library's start (0x1000ED60's end): the list registered with the engine's users for events
// 0x8000004 (LyNUserManagerInterface vt+0xC), so a modifier's destruction drops the records that
// name it (event 0x8000000: 0x10010BD0) and the world's reinit (event 4, 0x10010BC0) empties
// the list (docs/deviations.md T94)
void pafListenersRegister();

// [tools] How many records name this listener (the headless mine rows; a record added twice by a
// reset the list wasn't emptied before shows as 2)
size_t pafListenerCount(MDF* target, ai::Model* instance, PafCallback callback);

// 0x10010780: a paf built (0x10010500, which appends `part` to its records) and handed to every
// listener of `target`, in the order they registered.
void pafMessageSend(MDF* target, u32 type, Gear::Vec3 dir, f32 damage, f32 impulse, Entity* sender, Gear::Vec3 pos,
                    i32 weaponType, i32 f2C, i32 f30, const DamageInfoBodyPart& part, OBJRef* f50);

// Tools: every paf sent, as it was sent (the headless mode prints them), since the last take
std::vector<DamageInfo> pafsTake();

}  // namespace Rabbids
