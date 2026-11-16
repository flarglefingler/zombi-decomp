// rabbids::PlayableActor's reset (vt+0x10, 0x100E7C70) and the weapon state it clears through
// vt+0x218 (0x100E66E0): the actor's state set to what a fresh one holds. The engine calls it at
// the modifier's init and at every WOR_Reinit (AiNative/AiNativeModifier.cpp). Also the frame a corpse's loot
// action keeps (0x100F6900) and puts the actor back at (0x100DB340's end, 0x100E0770).
// docs/player.md, Reset.

#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Audio/Sound/sound_kit_player.h"

namespace rabbids {

void PlayableActor::weaponsReset() {
    // 0x100E66E0 (vt+0x218)
    weaponList_.clear();         // +0xDBC (the count; the list's storage stays)
    weaponListIndex_ = -1;       // +0xDC4
    weaponInUse_ = nullptr;      // +0xDE0
    blankShotBeforeForced_ = 0;  // +0xDE4
    weaponDisabled_ = 0;         // +0xDE8: the reasons the weapon can't be used
    reloadAimLock_ = false;      // +0xDEC
    frontKick_ = nullptr;        // +0xE18 (the boots; 0x100E2BD0 makes them again)

    // +0xE1C = -1 (the boots' slot in the inventory, written by 0x100E2BD0 and the constructor)
    kickOut_ = false;            // +0xE20
    emptyClip_ = false;          // +0xDEF
    reloadRequestTimer_ = 0;     // +0xDF0
    reloadRequested_ = false;    // +0xDF4
}

u8 PlayableActor::serializerMask(u32 kind) {
    // 0x1009FB80 (its low byte is the mask: the other bytes of the dword it returns are the kind's own)
    switch (kind) {
        case 0:
            return 0x00;
        case 1:
            return 0x01;
        case 2:
            return 0x03;
        case 3:
            return 0x07;
        case 4:
            return 0x0F;
        case 5:
            return 0x1F;
        case 6:
            return 0x3F;
        case 7:
            return 0x7F;
        case 8:
            return 0xFE;
        default:
            return 0xFF;
    }
}

void PlayableActor::lookSet(f32 yaw, f32 pitch) {
    // 0x100EFA70's end (and 0x100F1A53 for the front kick's pitch): each value behind its serializer, whose byte
    // mask (+0x87C, +0x890) the write makes from the kind (+0x878, +0x88C) when it's still the constructors' 0xFF.
    // The mask is read by the network's serializer only (0x1015B203), which PC doesn't run
    if (yawMask_ == 0xFF) yawMask_ = serializerMask(yawKind_);
    yaw_ = yaw;
    if (pitchMask_ == 0xFF) pitchMask_ = serializerMask(pitchKind_);
    pitch_ = pitch;
}

void PlayableActor::reset() {
    // 0x100E7C70. (The byte before +0x864, +0x860, is the "unset" mark of the DLL's lazily made vector, 0xFF until
    // the first reset makes it from the mask 0x1009FB80 answers: not kept, nothing reads it but this function.
    // +0x880 and +0x894 are written behind their serializers, whose masks the write makes: lookSet)
    moveVelocity_ = {};  // +0x864
    if (pitchMask_ == 0xFF) pitchMask_ = serializerMask(pitchKind_);  // +0x890
    pitch_ = 0;                                                       // +0x894
    if (yawMask_ == 0xFF) yawMask_ = serializerMask(yawKind_);        // +0x87C
    yaw_ = 0;                                                         // +0x880
    weaponsReset();      // vt+0x218

    // The HUD's timers and the hit marks (the copies the hit indicators made are let go, not
    // destroyed: the reset only empties the lists, +0xD5C and +0xD6C)
    hitIndicators_.clear();
    hitIndicatorCopies_.clear();
    hitScreenTimer_ = 0;  // +0xD74
    vomitTimer_ = 0;      // +0xD78
    vomiting_ = false;    // +0x32C
    healthShown_ = 0;     // +0xDA0

    // +0xC0C: the camera shakes' list emptied
    shakes_.clear();
    landingMaterial_ = -1;  // +0xC5C

    // The heartbeat's list stopped with a puppet (0x1025C080), its item forgotten
    if (puppet_) soundListStop(heartbeat_);
    heartbeat_.item = -1;  // +0xD3C

    // The references let go (a count down in the DLL; the objects are the world's): the water
    // screen's and the spit screen's copies, the grabber and the puncher
    waterScreenTime_ = 0;       // +0xF7C
    waterScreenFx_ = nullptr;   // +0xF78
    spitScreenFx_ = nullptr;    // +0xF74
    grabber_ = nullptr;         // +0xE50
    puncher_ = nullptr;         // +0xE54

    // +0xE4E (a byte, 1) and +0xE4F: the DLL's constructor sets the word the same; nothing reads +0xE4E
    held_ = false;              // +0xE4F
    grabLevel_ = 0;             // +0xE5C
    interactionsAllowed_ = true;  // +0xF60
    survivorAppearanceBound_ = false;  // +0x100C: the DNA copied again at the next SetupPuppets

    // +0xCC8..+0xCD4 (0, -1, 0, -1): the DLL's constructor sets the same and no code reads them.
    // The torch
    flashLight_ = nullptr;  // +0xE68 (the reference let go; 0x100E72C0 makes the torch)
    flashLightRef_ = nullptr;
    for (MDF*& l : highLights_) l = nullptr;  // +0xE88..+0xE90
    lowLights_[0] = nullptr;                    // +0xE94 (the other two stay: the DLL clears four words)
    highBeam_ = false;                          // +0xEA0
    togglePending_ = false;                     // +0xEA1
    curveTime_ = 0;                             // +0xEBC
    battery_ = 99.0f;                           // +0xEC0
    timeSinceOff_ = m_flashLight_BatterieTimeout;            // +0xEC8 = +0xA6C m_flashLight_BatterieTimeout
    blinkTime_ = 0;                             // +0xEC4
    for (f32& b : highBase_) b = 0;             // +0xE70..+0xE78
    fadeIn_ = false;                            // +0xEAD
    fadeOut_ = false;                           // +0xEAE
    drainWhileOff_ = false;                     // +0xECD
    overrideMatrix_ = false;                    // +0xECE
    blinkMode_ = cinematicMode_ = jammerMode_ = -1;  // +0xEB0, +0xEB4, +0xEB8
    savedMatrix_ = core::Mat4::identity();      // +0xED0

    // The ammunition gauge
    ammoRatio_ = -1.0f;   // +0xE00
    ammoLow_ = false;     // +0xE08
    ammoGamePad_ = false;  // +0xE09
    weaponReEquipped_ = false;  // +0xE0A
    // +0x102C (the versus modes' marks, a list count) and +0xF94 (the versus target): not kept

    // The landing and the stamina
    // +0xCA1 (the death flag the game flow's +0xF4 off sets, 0x100DD790): not kept
    inAir_ = false;             // +0xC68
    airTime_ = 0;               // +0xC6C
    landingReactions_ = true;   // +0xC70
    staminaLow_ = false;        // +0xC30
    stamina_ = 1.0f;            // +0xC34
    wallBumped_ = false;        // +0xC50
    if (puppet_) soundListStop(breath_);
    breath_.item = -1;          // +0xC48
    staminaRumbleQueued_ = false;  // +0xC51
    refillDelay_ = 0;           // +0xC54

    // +0xC58 = 1 (the stamina 0x100E09F0 left: written there, read nowhere here)
    aiming_ = false;            // +0xCAD

    // +0xDED: a byte cleared (no reader in the DLL's player code)
    if (puppet_) soundListStop(anxiousSounds_);
    anxiousSounds_.item = -1;   // +0xCC0
    anxious_ = false;           // +0xCC4
    forcedMove_.reset();        // +0x1010

    // 0x10256AC0: the Actor's reset (and the Entity's, 0x1025CE00, which it calls)
    Entity::reset();
    actorReset();

    // The sound helper on the AI manager's +0x64 object (+0xCE8, 0x10039B30 / 0x10039B10): the
    // actor's own, which nothing here plays through.
    ladderMove_ = {};  // +0xC74
    ladderLook_ = {};  // +0xC80
    interactionFrame_ = core::Mat4::identity();  // +0xBC8
    interactionFrameFrames_ = 0;                 // +0xC08

    // +0xE2C..+0xE38: the versus scoreboard's four counters (0x100E1160), not kept
    currentTemplate_ = nullptr;  // +0xE40
    currentTemplateLife_.reset();
    interaction_.release();      // +0xE44: out of its record's holders, the null record's instead
    bloodOn_ = false;            // +0xF88
    weatherWeaponOn_ = false;    // +0xF89
    bloodChannel_ = 0;           // +0xF90
    weatherWeaponState_ = 0;     // +0xF8C
    bloodCount_ = 0;             // +0xF84
    for (SpoolableAction& s : m_SpoolableActions) s.timer = 0;  // +0xB80, +0xB88, +0xB90
}

void PlayableActor::interactionFrameUpdate() {
    // 0x100DB340's end: while +0xC08 counts down (a frame at a time), once the first-person
    // puppet's DYN (modifier type 0x15) has its flag 0x10000000 set (the iterations ran out, as
    // the doors' unstick reads it) the actor is placed at the kept frame: its position (row 3),
    // its sight (row 1) and up (row 2), the puppet not moved fully or still, the look not reset,
    // cut (0x1025C8C0(.., 0, 0, 0, 1)); the count then 0
    if (interactionFrameFrames_ == 0) return;
    interactionFrameFrames_--;
    if (!puppet_) return;
    Puppet* first = puppet_->puppetOfKind(1);  // vt+0x94(1)
    if (!first) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MDF* dyn = ai.OBJ_MDFGet(first->object, 0x15, 0);
    if (!dyn || !(ai.DYN_FlagsGet(dyn) & 0x10000000)) return;
    const f32* m = interactionFrame_.m;
    placeAt({m[12], m[13], m[14]}, {m[4], m[5], m[6]}, {m[8], m[9], m[10]}, false, false, false, true);
    interactionFrameFrames_ = 0;
}

}  // namespace rabbids
