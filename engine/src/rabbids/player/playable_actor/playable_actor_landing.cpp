// rabbids::PlayableActor's landing (the part of vt+0x48, 0x100DB340, that times the air and plays
// the landing) and the fall's reference height its base keeps (rabbids::Entity 0x10253210):
// docs/player.md, Other movement sounds.

#include "rabbids/managers/gmat_manager.h"
#include "rabbids/puppet/human_puppet.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/playable_actor/playable_actor.h"

namespace rabbids {

namespace {
constexpr core::Vec3 kDown{-0.0f, -0.0f, -1.0f};  // DAT_1035C0E8 with its signs flipped
constexpr i32 kMaterialSwitch = 4;                // the Material switch variable
constexpr i32 kLandingShake = 0xC;                // 0x100DB575: the camera kit's landing action
constexpr i32 kLandingShakeChannel = 2;
constexpr f32 kShakeActionDuration = -2.0f;       // 0x100E31B0: the action's own length
}  // namespace

void PlayableActor::landing(f32 dt) {
    // 0x100DB340. On the ground is the actor's puppet's (vt+0x94(0) -> vt+0x164, 0x10274000 for both
    // persons: its ground timer is positive): the third person's while it's swapped in (the kneel, a
    // loot, the scope), which stands on the ground, so coming back to the first person is no
    // landing. A change: leaving the ground starts the air time; touching it casts the
    // GMatManager's ray down from the actor's object (0.5 m up to 1 m down, the puppet ignored) and,
    // after more than 0.25 s in the air, with the landing reactions on (+0xC70): the camera's
    // shake (0x100E31B0(0xC, 2, −2, 0): action 0xC of the camera's kit on channel 2, for that
    // action's length), sound global 10 (0xA0) the fall's height
    // (the reference +0x304 less the object's height, at least 0), and item 5 (Land_SWITCH) on the
    // surface. Otherwise the air time counts, up to 3600 s.
    // A get-up out of a bed (behaviour 0x23, action 500) keeps the feet sphere and gravity off, so the puppet
    // reports no ground for its length and this plays at its end: docs/player.md, The wake's landing
    // (known-bugs.md #243, `wake_landing`; +0xC70 is cleared only by the vault and the ladder).
    const Puppet* first = puppet_ ? puppet()->puppetOfKind(0) : nullptr;
    const bool onGround = first && first->onGround();
    i32 m = -1;

    // 0x100DB340: before the ground transition, the actor's current position updates the
    // engine's applied-sector list (ABI 1788, 0x6C9820 -> 0x602340).
    const core::Vec3 actorPos = object->zd_PosGet();
    applySectorCount_ =
        u32(g_AIFunctionTable->ViD_SectoUpdateApply(&actorPos, 8, 0, applySectors_.data(), applySectorCount_));
    if (onGround == inAir_) {
        if (!onGround) {
            inAir_ = true;
            airTime_ = 0;
        } else {
            zd_OBJ* hitObject = nullptr;
            const core::Vec3 pos = object->zd_PosGet();
            const GMatManager* gmat = GMatManager::instance();

            m = gmat ? i32(gmat->groundRay(pos, kDown, first->object, &hitObject, nullptr)) : 0;
            if (inAir_ && 0.25f < airTime_) {
                if (landingReactions_) {
                    shakeAdd(kLandingShake, kLandingShakeChannel, kShakeActionDuration, false);  // 0x100E31B0
                    f32 h = fallReference_ - object->zd_PosGet().z;
                    if (h < 0.0f) h = 0.0f;
                    g_AIFunctionTable->SND_InstanceParamSet(-1, 0xA0, h);
                    zd_SoundInstanceList list{{0}, 0};  // 0x1000D3F0
                    playSound(5, list, kMaterialSwitch, m, 0);  // vt+0x98
                }

                landingReactions_ = true;
            }

            inAir_ = false;
            airTime_ = 0;
        }
    } else {
        f32 t = airTime_ + dt;
        if (3600.0f - t < 0.0f) t = 3600.0f;
        airTime_ = t;
    }

    landingMaterial_ = m;  // +0xC5C
}

}  // namespace rabbids
