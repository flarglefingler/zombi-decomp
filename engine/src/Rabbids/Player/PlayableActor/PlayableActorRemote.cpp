// A remote player's body (PlayableActor.h, remoteBodySetup). Ours: the DLL's SetupPuppets (0x100E47B0, PlayableActorPuppets.cpp)
// makes the actor's puppet of the kind its camera's views want; a remote player has no camera, and its body is always
// the third person's, so this makes that one, with the pieces of the set-up that put it in the world.
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include <algorithm>
#include <cmath>

#include "Gear/Logging/Trace.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/DRCApplication.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"

namespace Rabbids {

namespace {
// The blood shown on another machine's player's body (coop.md 12.55): the headshot blood's channel (PlayableActorHealth.cpp's
// kBloodGroup), its clock parameter, and every region of the outfit
constexpr i32 kRemoteBloodChannel = 0xE;
constexpr i32 kRemoteBloodClockParam = 0x1C;
constexpr u32 kRemoteBloodRegions = 0x7F;
// [I] The longest the blood stays shown without its owner's off (the arms' layer fades by its material's own clock)
constexpr f32 kRemoteBloodHoldSeconds = 12.0f;
constexpr i32 kGenericFinishHim = 0x1000003;  // the finishing blow's generic action (PlayerFinishHim.cpp's kFinishHim)
constexpr i64 kMashingKitClass =
    0x16;  // the mashing application's sound kit's MDF class (APPMashing.cpp's kSoundKitClass)
constexpr u8 kSoundStopped =
    2;  // remoteSoundPlay's kind: its owner's stop of the item's sound (CoopLink::entitySoundStopOut)

// [I] Where the layer's clock has it fully on (measured on a body: its opacity rises from 0 at the clock's 0, 0.6 at 0.15 s, to 1 at
// 2.5 s, then fades)
constexpr f32 kRemoteBloodFullClock = 2.5f;

// `again`: its owner's blood came again while this body's shows (another blow): the layer is held at its fullest, not started over
// from its clock's 0, where it is all but clear (coop.md 12.67)
void remoteBloodShow(HumanPuppet* body, bool on, bool again = false) {
    for (HumanPuppet* shown = body; shown; shown = shown->other()) {
        if (Shape_Manager* shapes = instanceOf<Shape_Manager>(shown->object)) {
            shapes->channelSet(kRemoteBloodChannel, on, kRemoteBloodRegions);
            if (!on) continue;
            if (!again) {
                shapes->channelFloatSet(kRemoteBloodChannel, kRemoteBloodClockParam, 0.0f);
            } else if (shapes->channelFloatGet(kRemoteBloodChannel, kRemoteBloodClockParam) > kRemoteBloodFullClock) {
                shapes->channelFloatSet(kRemoteBloodChannel, kRemoteBloodClockParam, kRemoteBloodFullClock);
            }
        }
    }
}
constexpr i32 kActionDeath = 2;  // the kit's death (the generic 0x100000's action): the body falls and lies
constexpr i32 kActionStand =
    283;  // a standing idle of the third-person kit (found by playing each action on a remote body and reading its
// bones: the head 1.63 m up all along, the arms at the sides; 2, 5 and 11 are deaths, 140 to 160 and
// the other movements are blend trees that stay in the bind pose without the weights the first-person
// puppet gives them)
constexpr i32 kKindThirdPerson = 2;  // the puppet kinds (PlayableActorPuppets.cpp): 1 first person, 2 third
constexpr u32 kFourViewsMask = 0xF;  // the views' bits that matter
constexpr f32 kTorchSide =
    0.15f;  // the torch in metres from the head: to the right, ahead and down (ours: a held torch)
constexpr f32 kTorchAhead = 0.2f;
constexpr f32 kTorchDown = -0.15f;
constexpr u32 kLeftLegBone = 0x060DF401;  // the legs' upper bones (ZombieHitReactions.cpp's table)
constexpr u32 kRightLegBone = 0x863D09FC;
constexpr u32 kSpine2Bone = 0x1630ABF4;
constexpr u32 kHeadBone = 0x07C159A2;  // the skeleton's bones (HumanPuppetThirdIK.cpp)
constexpr u32 kNeckBone = 0x8023796D;
constexpr i32 kVoiceKitRank = 1;  // the puppet's sound kits: 0 the effects, 1 the voice (docs/player.md)
// The falloff another player's body is heard with (coop.md 12.44): the survivor's sets are made for the listener, so its sounds
// take a zombie's, the game's own for the same kind of sound: its steps and its body's sounds the walk's footsteps
// (Zmb_Bsc_Sfx_Fs_Wlk_Concrete: full to 1.5 m, gone by 15), its voice a zombie's voice (Zmb_Bsc_M1_Vox_Hit_Door_LightGrowl:
// full to 4 m, gone by 30)
// The backpack's kneel (BehaviourBackpack, 0x100FADD0): its third person's search clips (BackPack_Search_Start, _Search, _Search_End),
// the bag's bone in them and the outfit's worn backpack part (PlayerInteraction.cpp)
constexpr i32 kActionBagSearchStart = 0x14A;
constexpr i32 kActionBagSearchEnd = 0x14C;
constexpr u32 kSearchBagBone = 0x9BD6CFAB;
constexpr u32 kWornBackpackPart = 8;
constexpr i32 kPumpShotgun = 2;
constexpr i32 kDoubleBarrel = 0x0F;
constexpr i32 kBenelliM4 = 0x10;
constexpr i32 kLeeEnfield = 0x11;
constexpr i32 kRemington770 = 0x12;
constexpr i32 kWeaponTypeCricketBat = 6;  // its shoulders raised while it holds it (coop.md 12.46)
constexpr u32 kBodyFalloffSet = 0xC2D01670;
constexpr u32 kVoiceFalloffSet = 0xDDD0097D;
constexpr i32 kActionPush = 46;  // the arms' shove, with or without a weapon (212 crouched): the first person's clip
constexpr i32 kActionPushCrouched = 212;
constexpr f32 kShoveSeconds = 0.9f;  // a shove is over by then: the empty-handed kit's clip never ends on its own
constexpr i32 kActionTakeOut =
    30;  // the third-person weapon kits' actions, the first person's numbers (docs/after-finishing/coop.md 12.14)
constexpr i32 kActionShoot = 40;  // RightShoot
constexpr i32 kActionReload = 34;  // Reload
constexpr i32 kActionReloadFromAim = 64;  // Reload from the aim's end
constexpr i32 kActionReloadEnd = 36;  // a one-by-one reload's end (ReloadCancel), 84 the expert's
constexpr i32 kActionReloadEndExpert = 84;
constexpr f32 kRemoteReloadSpeedScale = 1024.0f;  // a reload's speed in its event, in 1024ths (coop.md 12.60)
constexpr i64 kReloadSpeedSoundGlobal =
    0xA5;  // the sound global the reload's speed goes to (Weapon_Entity::reloadEnter, 0x10056E20)
constexpr f32 kRemoteFaceLookSpeed = 0.3f;  // m/s: a body moving faster faces its look (coop.md 12.59)
constexpr i32 kActionReloadRound =
    35;  // a one-by-one reload's next round, 83 the expert's (PlayableActor::reloadRoundEnded)
constexpr i32 kActionReloadRoundExpert = 83;
constexpr i32 kActionStandToCrouch =
    52;  // Weapon_*_StandToCrouch: the weapon lowered at the crouch-in (its kit's, at 1.5)
constexpr f32 kStandToCrouchSpeed = 1.5f;
constexpr i32 kActionWeaponWait = 39;  // Weapon_Wait: its owner's idle (holds the weapon at the chest)
constexpr i32 kActionIronSightWait = 42;  // IronSight_Wait: the aim
constexpr i32 kActionReloadShotgun = 72;  // the double-barrelled shotgun's reloads
constexpr i32 kActionReloadShotgunFromAim = 76;
// Four clips per sequence: open, right shell, left shell, close.
// The aimed and expert sequences have separate bases (WeaponEntityReload.cpp).
int barrelStage(i32 action) {
    for (i32 base : {kActionReloadShotgun, kActionReloadShotgunFromAim, 85, 89})
        if (action >= base && action < base + 4) return action - base;
    return -1;
}
constexpr i32 kWeaponPuppetReload = 3;  // Weapon_Puppet's actions: 1 Shoot, 3 Reload
constexpr i32 kWeaponPuppetShoot = 1;
constexpr i32 kWeaponPuppetWait = 0;  // Weapon_Puppet's 0 Wait, the ready state's (0x10053F50)
constexpr i32 kRemoteAnxiousItem =
    4;  // the anxious voice's item, ONO_ISANXIOUS (PlayableActor::anxiousVoice, 0x100DB340)
constexpr i32 kFirstPersonPuppetKind = 1;
constexpr i32 kThirdPersonPuppetKind = 2;  // the puppet kinds (PlayableActorPuppets.cpp): 1 first person, 2 third
constexpr i32 kWeaponPuppetReloadEnd = 4;  // Weapon_Puppet's 4 ReloadEnd (the pump shotgun's, WeaponEntityReload.cpp)
constexpr u32 kLeftFootBone = 0x58988870;
constexpr u32 kRightFootBone = 0x9B14362C;
constexpr u32 kPadBone = 0x9820BF06;  // the third-person puppet's bone the scanner's model hangs on (RightProp1)
constexpr i32 kActionWeaponTakeIn = 49;  // PlayableActorWeapons.cpp, Weapon_TakeIn
constexpr i32 kActionScannerTakeOut = 350;
constexpr i32 kActionScannerLoop = 351;
constexpr i32 kActionScannerTakeIn = 352;
constexpr f32 kBlueLightAlongZ = 0.03f;  // m (APPAim::blueLightPlace)
constexpr i32 kActionScannerLast = 357;  // the scanner's actions: 350 to 357
constexpr i32 kActionNeutralToAim =
    47;  // the arms' raise of the aim and its release (the firearms' 10.3: right mouse, release)
constexpr i32 kActionAimToNeutral = 48;
constexpr u32 kRightHandBone = 0x75F94D30;
constexpr u32 kLeftHandBone = 0xB675F36C;
constexpr u32 kRightArmBone =
    0x6BB3F727;  // the upper arms and the forearms (HumanPuppetThirdRemote.cpp's kRightArm...)
constexpr u32 kLeftArmBone = 0xEB830ADA;
constexpr u32 kRightForeArmBone = 0x7257A1AA;
constexpr u32 kLeftForeArmBone = 0x89B93A80;
// Deep water's (BehaviourDeepWater, PlayerTraversal.cpp): the bag's actions of the first person's kit, its bone and the ground speed
// over which it is held walking
constexpr i32 kActionLiftTakeOut = 120;  // Backpack_Lift_TakeOut
constexpr i32 kActionLiftWait = 121;  // Backpack_Lift_Wait
constexpr i32 kActionLiftMove = 122;  // Backpack_Lift_Move
constexpr i32 kActionLiftTakeIn = 123;  // Backpack_Lift_TakeIn
constexpr u32 kBagBone = 0x9820BF06;  // RightProp1
constexpr f32 kBagWalkingSpeed = 0.05f;
constexpr i64 kActionKitComponent = 0xF;  // the action kit's component type (HumanPuppetFPS::kitMerge)
constexpr i64 kKitMergeEverySlot = 0;
constexpr i32 kWeaponActionsFirst = 20;  // the weapons' kits' actions (their merge into the survivor's kit)
constexpr i32 kWeaponActionsLast = 100;
enum : i32 { kBagNone = 0, kBagTakeOut = 1, kBagHeld = 2, kBagTakeIn = 3 };

// Keep the projected beam. The owner's short-range hand and specular fills
// are unshadowed omnis and bleed through walls on a remote copy.
void remoteBeamOnly(OBJ* object) {
    if (!object) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    constexpr i64 kLightComponent = 9, kOmni = 0, kDisable = 3;
    for (i64 i = 0; MDF* light = ai.OBJ_MDFGet(object, kLightComponent, i); ++i)
        if (ai.LIG_TypeGet(light) == kOmni) ai.MDF_Seti(light, kDisable, 0, 1);
}
// The four linked shells are separate objects, outside Puppet::depthRangeSet.
// Only change the remote gun's copies, never the first-person template.
void remoteShellsWorldDepth(Weapon_Puppet& gun) {
    constexpr i64 kVisual = 3;
    constexpr u32 kDepthRange = 0x100;
    const auto& ai = *g_AIFunctionTable;
    int visuals = 0, ranged = 0;
    for (int i = 0; i < 4; ++i) {
        OBJ* shell = gun.cartridge(i);
        if (!shell) continue;
        const i64 count = ai.OBJ_MdfCountGetByType(shell, kVisual);
        for (i64 rank = 0; rank < count; ++rank) {
            MDF* visual = ai.OBJ_MDFGet(shell, kVisual, rank);
            if (!visual) continue;
            ai.VIS_DrawMaskSet(visual, 0, kDepthRange);
            ++visuals;
            if (ai.VIS_DrawMaskGet(visual) & kDepthRange) ++ranged;
        }
    }
    Gear::trace(Gear::Channel::Coop, "coop shell visuals=%d firstPerson=%d\n", visuals, ranged);
}

}  // namespace

void PlayableActor::remoteBodySetup(i32 family, i32 outfit, const Shape_Manager::SpawnData& look) {
    survivorAppearanceSet(family, outfit, look);
    survivorAppearanceBound_ = true;
    if (remoteBagLink_ != -1) remoteBagShow(false);
    remoteBagState_ = kBagNone;
    remoteBagKit_ = false;
    remoteScannerSet(false);  // (its pad was on the old puppet)
    remoteScanner_ = false;
    if (weaponInUse_)
        weaponInUse_
            ->disarmed();  // (a body made again has the new puppet empty-handed: its owner's weapon is set again)
    weaponInUse_ = nullptr;
    remoteWeaponType_ = 0;
    remoteWeaponAsked_ = 0;

    bool created = false;
    HumanPuppet* body = puppetOfContext(kKindThirdPerson, &created);
    if (!body) return;

    puppetSet(body);
    remoteFalloffSet(body->object);
    remoteBeamOnly(flashLight_);
    remoteBackpackShown_ = -2;  // (the new puppet wears none yet)
    remoteSearchBag_ = false;  // (nor holds one)
    remoteSearchBagLink_ = -1;
    if (auto* third = dynamic_cast<HumanPuppetThird*>(body)) third->remoteAimSet(true);
    body->kindSet(kKindThirdPerson);
    body->otherSet(nullptr);
    body->setActor(this);
    body->controlSet(true, true);

    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object)) {
        if (created) {
            shapes->spawnDataForce(survivorLook_);  // (the owner's look as it is: nothing is rolled again here)
            shapes->puppetSetup(nullptr, body->object, kKindThirdPerson, false);
            survivorLook_ = shapes->spawnDataGet();
        }
    }

    puppetChanged(nullptr);

    // What hits the body is heard (the zombies' pafs to its puppet go to CoopLink): the listener, once, whether the actor
    // was active for puppetChanged or not
    deactivated();
    activated();
    viewportSet(kFourViewsMask, kFourViewsMask);
    puppetPlace(false, false, true);
}

void PlayableActor::remoteWeaponSet(i32 type) {
    HumanPuppet* body = puppet();
    if (!body || type == remoteWeaponAsked_) return;

    remoteWeaponAsked_ = type;
    if (weaponInUse_) weaponInUse_->disarmed();
    body->weaponSet(nullptr);
    weaponInUse_ = nullptr;
    remoteWeaponType_ = 0;

    if (type > 0) {
        // The remote body's own inventory object (the actor's spawn makes the local player's: 0x100E2BD0's start), without the
        // game player's application, which belongs to the local player's
        if (!inventory_) {
            OBJ* model = m_BackPack_Inventory_Template ? g_ai_EngineInterface->objectGet(m_BackPack_Inventory_Template)
                                                       : nullptr;
            if (model) {
                inventoryObject_ = g_AIFunctionTable->OBJ_Duplicate(model);
                inventory_ = instanceOf<Inventory>(inventoryObject_);
                remoteInventoryRef_ = inventoryObject_ ? g_AIFunctionTable->OBJ_ObjRefGet(inventoryObject_) : nullptr;
            }
        }

        const i32 index = inventory_ ? inventory_->itemInstance(type, false) : -1;
        Weapon_Entity* weapon = index >= 0 ? inventory_->weaponOf(index) : nullptr;
        if (weapon) {
            weaponInUse_ = weapon;
            remoteWeaponType_ = type;
            weapon->armedBy(this);
            body->weaponSet(weapon);
            if (type == kDoubleBarrel)
                if (auto* gun = dynamic_cast<Weapon_Puppet*>(weapon->puppet())) remoteShellsWorldDepth(*gun);
        }
    }

    body->kitMergeRequest(true);
}

void PlayableActor::remoteScannerStop() {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    soundListStop(remoteScannerLoop_);
    if (remoteScannerLight_) {
        if (OBJ* light = ai.SCR_ObjRefResolve(remoteScannerLight_)) ai.OBJ_DestroyRequest(light);
        remoteScannerLight_ = nullptr;
    }
}

void PlayableActor::remoteScannerSet(bool on) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    HumanPuppet* body = puppet();
    if (!body) return;

    if (on) {
        if (remoteScannerLink_ != -1) return;

        DRCManager* drc = DRCManager::instance();
        APPAim* application = drc ? dynamic_cast<APPAim*>(drc->applicationAt(DRCManager::kAim)) : nullptr;
        OBJ* model = application ? application->scannerObject() : nullptr;
        MDF* table = body->table();
        if (!model || !table) return;

        OBJ* copy = ai.OBJ_Duplicate(model);
        if (!copy) return;

        remoteScannerRef_ = ai.OBJ_ObjRefGet(copy);
        if (auto* third = dynamic_cast<HumanPuppetThird*>(body)) third->remotePadSet(remoteScannerRef_);
        if (OBJ* light = application->blueLight())
            if (OBJ* lightCopy = ai.OBJ_Duplicate(light)) {
                remoteBeamOnly(lightCopy);
                remoteScannerLight_ = ai.OBJ_ObjRefGet(lightCopy);
                ai.OBJ_ControlRenderSet(lightCopy, 1);
            }
        application->remoteLoopStart(remoteScannerLoop_, copy);
        remoteScannerLink_ = i32(ai.TBL_LinkCreate(table, i64(kPadBone), copy));
        const Gear::Mat4 identity;
        ai.TBL_LinkOffsetSet(table, remoteScannerLink_, &identity);
        copy->controlRenderSet(true);
        return;
    }

    if (auto* third = dynamic_cast<HumanPuppetThird*>(body)) third->remotePadSet(nullptr);
    if (remoteScannerLink_ != -1) {
        MDF* table = body->table();
        if (table && ai.TBL_LinkExists(table, remoteScannerLink_) != 0) ai.TBL_LinkDestroy(table, remoteScannerLink_);
        remoteScannerLink_ = -1;
    }

    remoteScannerStop();
    if (remoteScannerRef_) {
        if (OBJ* copy = ai.SCR_ObjRefResolve(remoteScannerRef_)) ai.OBJ_DestroyRequest(copy);
        remoteScannerRef_ = nullptr;
    }
}

void PlayableActor::remoteWeaponRelease() {
    // Called as the body goes, or as its level ends (teardown: then the objects may be gone already, so the inventory is used only
    // while its reference still resolves)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (remoteScannerLight_) {
        if (OBJ* light = ai.SCR_ObjRefResolve(remoteScannerLight_)) ai.OBJ_DestroyRequest(light);
        remoteScannerLight_ = nullptr;
    }
    if (remoteScannerRef_) {  // (its pad's copy: the link goes with the puppet)
        if (OBJ* copy = ai.SCR_ObjRefResolve(remoteScannerRef_)) ai.OBJ_DestroyRequest(copy);
        remoteScannerRef_ = nullptr;
        remoteScannerLink_ = -1;
    }

    const bool inventoryAlive = remoteInventoryRef_ && ai.SCR_ObjRefResolve(remoteInventoryRef_) != nullptr;
    if (!inventoryAlive) {
        weaponInUse_ = nullptr;
        remoteWeaponType_ = 0;
        remoteWeaponAsked_ = 0;
        inventory_ = nullptr;
        inventoryObject_ = nullptr;
        remoteInventoryRef_ = nullptr;
        return;
    }

    remoteWeaponSet(0);
    for (i32 i = 0; i < inventory_->itemCount(); i++)
        if (OBJ* pickup = inventory_->itemObject(i)) ai.OBJ_DestroyRequest(pickup);

    ai.OBJ_DestroyRequest(inventoryObject_);
    inventory_ = nullptr;
    inventoryObject_ = nullptr;
    remoteInventoryRef_ = nullptr;
}

bool PlayableActor::soundShared(const SoundInstanceList* list) const {
    return !list || (list != &heartbeat_ && list != &breath_ && list != &anxiousSounds_);
}

void PlayableActor::remoteSoundPlay(u8 kind, i32 item, i32 switchVariable, i32 switchValue, i32 kitRank) {
    HumanPuppet* body = puppet();
    if (!body) return;

    // Its owner stopped a sound of the item (the crouched breath it holds while walking in a crouch area, BehaviourWalk's): the one
    // played here stops with it (coop.md 12.67)
    if (kind == kSoundStopped) {
        const auto last = remoteSoundLast_.find(item);
        if (last == remoteSoundLast_.end()) return;
        if (last->second > 0 && g_AIFunctionTable->SND_InstanceIsPlaying(last->second) != 0)
            g_AIFunctionTable->SND_InstanceStop(last->second);
        Gear::trace(Gear::Channel::Coop, "coop body sound stopped item=%d instance=%d\n", item, last->second);
        remoteSoundLast_.erase(last);
        return;
    }

    // Its voice (the kit of rank 1) is its owner's survivor's, from that survivor's bank, not the local one's that its puppet copied
    if (kitRank == kVoiceKitRank && player_)
        if (MDF* voice = CoopLink::remoteVoiceKit(u32(player_->index))) {
            if (switchVariable >= 0 && switchValue >= 0) g_slib_ai->switchSet(voice, switchVariable, switchValue);
            const i32 instance = soundKitItemPlay(voice, 0, item, body->object, true);
            if (instance) g_slib_ai->instanceFalloffSet(instance, kVoiceFalloffSet);
            remoteSoundLast_[item] = instance;
            Gear::trace(Gear::Channel::Coop, "coop body voice item=%d instance=%d\n", item, instance);
            return;
        }

    if (kind == 1) {
        body->playItem(item, kitRank);
        return;
    }

    SoundInstanceList
        list;  // (a sound of its own that nobody stops: a one-shot, as its owner's lists of this kind are)
    const i32 instance = body->playSound(item, list, switchVariable, switchValue, kitRank);
    if (instance > 0 && kitRank == kVoiceKitRank) g_slib_ai->instanceFalloffSet(instance, kVoiceFalloffSet);
    remoteSoundLast_[item] = instance;
}

void PlayableActor::remoteSignalSound(bool start, bool held, i32 item, i32 rank, u32 bank) {
    // Ours (co-op, coop.md 12.56): its voice's (the kit of rank 1) from its owner's survivor's bank, as remoteSoundPlay's; the others by
    // its puppet
    HumanPuppet* body = puppet();
    if (!body) return;

    MDF* voice = rank == kVoiceKitRank && player_ ? CoopLink::remoteVoiceKit(u32(player_->index)) : nullptr;
    if (!voice) {
        body->signalSoundMirror(start, held, item, rank, bank);
        return;
    }

    size_t found = remoteVoiceSignals_.size();
    for (size_t k = 0; k < remoteVoiceSignals_.size(); k++)
        if (remoteVoiceSignals_[k].item == item) found = k;
    if (!start) {
        if (found == remoteVoiceSignals_.size()) return;
        soundListStop(remoteVoiceSignals_[found]);
        remoteVoiceSignals_.erase(remoteVoiceSignals_.begin() + i64(found));
        return;
    }
    if (held && found != remoteVoiceSignals_.size()) {
        if (soundListPlaying(remoteVoiceSignals_[found])) return;
        soundListStop(remoteVoiceSignals_[found]);
        remoteVoiceSignals_.erase(remoteVoiceSignals_.begin() + i64(found));
    }

    const i32 instance = soundKitItemPlay(voice, bank, item, body->object, true);
    if (instance) g_slib_ai->instanceFalloffSet(instance, kVoiceFalloffSet);
    if (held && instance) remoteVoiceSignals_.push_back({{instance}, item});
}

void PlayableActor::remoteVoiceLoop(SoundInstanceList& list, i32 item) {
    // Ours (co-op, coop.md 12.56): as its owner's breathe (0x100E0D60) and anxiousVoice (0x100DB340) keep theirs: the item not
    // restarted while it plays, started again when it ended, stopped when it is no longer wanted
    if (item < 0) {
        if (list.item != -1) soundListStop(list);
        list.instances.clear();
        return;
    }
    if (list.item == item && soundListPlaying(list)) return;

    soundListStop(list);
    list.instances.clear();
    list.item = item;
    HumanPuppet* body = puppet();
    if (!body) return;

    if (MDF* voice = player_ ? CoopLink::remoteVoiceKit(u32(player_->index)) : nullptr) {
        const i32 instance = soundKitItemPlay(voice, 0, item, body->object, true);
        if (instance) {
            g_slib_ai->instanceFalloffSet(instance, kVoiceFalloffSet);
            list.instances.push_back(instance);
        }
        return;
    }
    body->playSound(item, list, -1, -1, kVoiceKitRank);
}

void PlayableActor::remoteSearchBagShow(bool on) {
    // Ours (co-op): what the owner's BehaviourBackpack does on its puppet (0x100FADD0's search start): the puppet's copy of the
    // backpack shown and linked to the bag's bone, the outfit's worn part off; and back at its end (bagRelease, 0x100F8E00's: hidden and
    // unlinked), the worn part shown again as the puppets' set-up does when the first person comes back (backpackShow, 0x100E35F0)
    if (on == remoteSearchBag_) return;
    HumanPuppet* body = puppet();
    OBJ* bag = body ? body->backpackObject() : nullptr;
    if (!bag) return;
    remoteSearchBag_ = on;
    if (on) {
        g_AIFunctionTable->OBJ_ControlRenderSet(bag, 1);
        if (remoteSearchBagLink_ == -1) remoteSearchBagLink_ = body->boneLink(bag, kSearchBagBone, nullptr);
        if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object))
            shapes->partsShow(kWornBackpackPart, false);
    } else {
        g_AIFunctionTable->OBJ_ControlRenderSet(bag, 0);
        if (remoteSearchBagLink_ != -1) body->boneUnlink(remoteSearchBagLink_);
        remoteSearchBagLink_ = -1;
        backpackShow();
    }
    Gear::trace(Gear::Channel::Coop, "coop body bag in hands=%d\n", on ? 1 : 0);
}

void PlayableActor::remoteFalloffSet(OBJ* object) {
    // Ours (co-op): the body's sounds heard by distance, the object's previous one's let go (a body made again, its end)
    if (object == remoteFalloffObject_) return;
    if (remoteFalloffObject_) g_slib_ai->objectFalloffSet(remoteFalloffObject_, 0);
    remoteFalloffObject_ = object;
    if (object) g_slib_ai->objectFalloffSet(object, kBodyFalloffSet);
}

bool PlayableActor::remoteBody() const { return player_ && player_->remote; }

i32 PlayableActor::weaponTypeShown() const {
    // What its owner holds, for the others: the weapon in use, not the front kick's boots (no weapon in the hand)
    if (!weaponInUse_ || weaponInUse_ == frontKick_ || kickOut_ || scannerRaised_)
        return 0;  // (the scanner puts it away)
    // ... nor in deep water: the bag is held over the head instead (BehaviourDeepWater lowers it, coop.md 12.23)
    if (deepWaterShown()) return 0;
    // ... nor in a crouch area: its entry lowers it (BehaviourCrouchIn's 52 Weapon_StandToCrouch, 0x100F70D0) and its exit, past the
    // area, raises it again (BehaviourCrouched::exit, 0x100F92D0: the area cleared, then 30 Weapon_TakeOut): the first person shows
    // none in between (coop.md 12.62)
    if (inCrouchArea() || isRunning(kBehaviourSlide) || isRunning(kBehaviourObstacle) || isRunning(kBehaviourLadder)) return 0;
    // ... and so does an action of the third person (the first person's arms and weapon are not shown then: coop.md 12.23)
    if (const HumanPuppet* body = puppet(); body && body->kind() == kThirdPersonPuppetKind) return 0;

    return weaponInUse_->weaponType();
}

f32 PlayableActor::crouchDropShown() const {
    // The walk-in and weapon lowering precede action 349. Duck and stand within that clip.
    if (isRunning(kBehaviourSlide)) {
        const auto* body = puppet();
        if (!body || body->actions().action() != RemoteBodyShown::kSlideUnder) return 0.0f;
        const f32 t = body->actions().nodeRatio(-1);
        const f32 blend = std::clamp(std::min(t, 1.0f - t) / 0.22f, 0.0f, 1.0f);
        return 0.80f * blend * blend * (3.0f - 2.0f * blend);
    }
    // The first person's crouch (a crouch area's: docs/player.md, Crouch), whichever of the survivor's puppets is in use
    HumanPuppet* body = const_cast<HumanPuppet*>(puppet());
    if (!body) return 0.0f;
    const auto* first = dynamic_cast<const HumanPuppetFPS*>(body->puppetOfKind(0));
    return first ? std::max(0.0f, -first->crouchHipsZ()) : 0.0f;
}

bool PlayableActor::runningShown() const {
    // The first person's gait (HumanPuppetFPS::setGait, 1 the run), whichever of the survivor's puppets is in use
    HumanPuppet* body = const_cast<HumanPuppet*>(puppet());
    if (!body) return false;
    const auto* first = dynamic_cast<const HumanPuppet*>(body->puppetOfKind(0));
    return first && first->gait() == 1;
}

bool PlayableActor::deepWaterShown() const {
    // BehaviourDeepWater sets the flag on the puppet of kind 0 it entered with (0x102722B0): either of the survivor's puppets
    HumanPuppet* body = const_cast<HumanPuppet*>(puppet());
    if (!body) return false;
    if (body->deepWaterFlag()) return true;
    Puppet* other = body->puppetOfKind(kThirdPersonPuppetKind);
    if (other && other->deepWaterFlag()) return true;
    other = body->puppetOfKind(0);
    return other && other->deepWaterFlag();
}

void PlayableActor::remoteBagShow(bool on) {
    // The body's own copy of the backpack (HumanPuppet::backpackObject, m_BackpackTemplate's) shown and linked to RightProp1, as
    // BehaviourDeepWater does on its owner's puppet (0x10105900), hidden and unlinked as its exit does (0x100FA660)
    auto* body = puppet();
    OBJ* bag = body ? body->backpackObject() : nullptr;
    if (!bag) return;
    if (on) {
        // [I] The bag's clips are the first person's kit's only (HumanFPSActionKit, which the first person's fixed part holds: the third
        // person's kit has nothing at 120 to 123), merged into the body's kit as a weapon's first-person-numbered clips are (kitMerge),
        // once: outside the weapons' 20 to 100, so no weapon's merge undoes it
        if (!remoteBagKit_) {
            remoteBagKit_ = true;
            if (OBJ* fixedPart = puppetFixedPart(1))
                if (MDF* source = g_AIFunctionTable->OBJ_MDFGet(fixedPart, kActionKitComponent, 0))
                    if (MDF* kit = body->actions().kit())
                        g_AIFunctionTable->ACT_KitMerge(kit, source, kKitMergeEverySlot, kActionLiftTakeOut,
                                                        kActionLiftTakeIn);
        }
        g_AIFunctionTable->OBJ_ControlRenderSet(bag, 1);
        if (remoteBagLink_ == -1) remoteBagLink_ = body->boneLink(bag, kBagBone, nullptr);
        if (remoteBagLink_ != -1) {
            if (auto* shapes = instanceOf<Shape_Manager>(body->object))
                shapes->partsShow(kWornBackpackPart, false);
        } else {
            g_AIFunctionTable->OBJ_ControlRenderSet(bag, 0);
        }
    } else {
        g_AIFunctionTable->OBJ_ControlRenderSet(bag, 0);
        if (remoteBagLink_ != -1) body->boneUnlink(remoteBagLink_);
        remoteBagLink_ = -1;
        backpackShow();
    }
}

void PlayableActor::remoteBodyAnimate(const RemoteBodyShown& shown) {
    // The standing action, and the walk over it by the body's velocity (HumanPuppetThird::remoteStride: the data has no walk
    // for this body, docs/after-finishing/coop.md 12.13)
    const bool dead = shown.dead;
    HumanPuppet* body = puppet();
    if (!body) return;
    // Only the local FPS puppet normally probes the water. Use the replica's
    // interpolated feet so its surface effects follow the body on this machine.
    if (body->object && g_physics_Interface) {
        const bool wasWet = body->inWater();
        body->waterRay();
        if (wasWet != body->inWater())
            Gear::trace(Gear::Channel::Coop, "coop body water contact=%d ripple=%d depth=%.3f\n",
                        int(body->inWater()), int(body->rippleHeld()), body->waterDepth());
    }
    // its owner's blood off at the latest kRemoteBloodHoldSeconds after it came (coop.md 12.55)
    if (remoteBloodTime_ >= 0.0f) {
        remoteBloodTime_ += g_AIFunctionTable->TIME_GetDT();
        if (remoteBloodTime_ > kRemoteBloodHoldSeconds) {
            remoteBloodShow(body, false);
            remoteBloodTime_ = -1.0f;
        }
    }
    remoteVoiceLoop(remoteBreath_, dead ? -1 : remoteBreathItem_);
    remoteVoiceLoop(remoteAnxious_, dead ? -1 : remoteAnxiousItem_);
    if (auto* third = dynamic_cast<HumanPuppetThird*>(body)) {
        third->remoteMoveSet(dead ? Gear::Vec3{} : shown.velocity);
        third->remoteWholeClipSet(false);  // (on below while a finishing blow plays)
        // (moving, it faces its look; standing, the lower body can step in place)
        const f32 moving = std::sqrt(shown.velocity.x * shown.velocity.x + shown.velocity.y * shown.velocity.y);
        const bool canStep = !dead && !shown.scanning && !shown.mounted && !shown.deepWater &&
                             shown.thirdAction == -1 && shown.grabAction < 0 && shown.crouchDrop == 0.0f &&
                             std::abs(shown.velocity.z) < 0.3f;
        third->remoteViewSet(!dead && (shown.scanning || shown.thirdAction == RemoteBodyShown::kScopedAim));
        third->remoteFaceLookSet(!dead && !shown.scanning && moving > kRemoteFaceLookSpeed, canStep);
        third->remoteCrouchSet(dead ? 0.0f : shown.crouchDrop);
        third->remoteRunSet(shown.running && !dead);
        third->remoteShouldersRaiseSet(!dead && shown.weapon == kWeaponTypeCricketBat);
        third->remoteMeleeReadySet(!dead && shown.aiming && weaponInUse_ && weaponInUse_->handToHand());
    }

    // The worn backpack: the party's (coop.md 12.40), as the owner's own puppet wears it (backpackShow, 0x100E35F0), shown again
    // when it changes (the local player's is shown by the inventory's pick-up of one, APPQuestItems)
    const DRCManager* drc = DRCManager::instance();
    const APPQuestItems* quest = drc ? drc->questItems() : nullptr;
    const i32 backpack = quest ? quest->backpack() : -1;
    if (backpack != remoteBackpackShown_) {
        remoteBackpackShown_ = backpack;
        backpackShow();
    }
    // ... and in its hands while its owner searches it (coop.md 12.47)
    remoteSearchBagShow(!dead && shown.thirdAction >= kActionBagSearchStart &&
                        shown.thirdAction <= kActionBagSearchEnd);

    // The torch as its owner has it (the actor's own update of it follows the body's head)
    flashLightRemoteSet(shown.torchOn && !dead);
    if (flashLightHighBeam() != shown.highBeam) flashLightSetBeam(shown.highBeam);

    // The death: its health goes to 0 (so the zombies take it for a corpse), and the kit's death plays once; the owner's rebirth
    // (alive again) gives the health back and the body its idle
    if (remoteLife_ <= 0.0f && health() > 0.0f) remoteLife_ = health();
    if (dead) {
        if (auto* falling = dynamic_cast<HumanPuppetThird*>(body)) {
            falling->remoteMaskSet(false);
            falling->remoteOwnClipSet(false);
        }
        remoteWeaponSet(0);  // (it falls without it: the dead survivor's death action has no weapon's)
        if (remoteBagState_ != kBagNone) {
            remoteBagShow(false);
            remoteBagState_ = kBagNone;
        }
        if (remoteScanner_) {
            remoteScannerSet(false);
            remoteScanner_ = false;
        }
        if (health() > 0.0f) healthSet(0.0f, false, false);
        if (body->actions().action() != kActionDeath) body->playAction(kActionDeath, false, false, 0);

        return;
    }

    if (health() <= 0.0f && remoteLife_ > 0.0f) healthSet(remoteLife_, false, false);

    // Its owner's health while it lives (coop.md 12.72): the zombies' choice between the punch and the grab rolls on the target's
    // health (punchChosen, 0x10255200(0) in the punch curve), so a body left at its full health would be punched for ever
    if (shown.health > 0.0f && shown.health != health()) healthSet(shown.health, false, false);

    // Leave look independent from the feet, including while stepping in place.
    const Gear::Vec3& sight = shown.sight;
    const f32 pitch = shown.pitch;
    const f32 flat = std::sqrt(sight.x * sight.x + sight.y * sight.y);
    const Gear::Vec3 flatLook = flat > 1e-4f ? Gear::Vec3{sight.x / flat, sight.y / flat, 0.0f} : Gear::Vec3{0, 1, 0};
    // While its owner scans it looks through the pad (the scanner's sight, BodyExtra::scanAim, and its pitch), and its body keeps its own
    // yaw (BodyExtra::facing), as the game's does: behaviour 0x47 (0x10102830) keeps the body's sight in its command and turns the body
    // only with the turn clips (354..357) past 1.3 rad, which come through its owner's third-person action; the scanner's clips carry
    // custom flag 0x20, so the aiming IK (HumanPuppetThird::aimingIk, 0x1007FBA0) turns and bends the spine, the shoulders and the head
    // toward the look within 1.2 rad of the body's sight, the legs staying (coop.md 12.35)
    Gear::Vec3 direction = flatLook;
    Gear::Vec3 bodyFacing = direction;
    if (shown.scanning || shown.thirdAction == RemoteBodyShown::kScopedAim) {
        direction = Gear::Vec3{std::cos(shown.scanAim), std::sin(shown.scanAim), 0.0f};
        // The feet start their turn beyond the IK cone. Carry just the excess
        // with the body so the hands can still reach the camera ray at high pitch.
        // Fold back toward neutral when the camera passes behind the feet.
        // Clamping the signed angle directly would flip the pose at +/- pi.
        const f32 gap = std::asin(std::clamp(std::sin(shown.scanAim - shown.facing), -1.0f, 1.0f));
        const f32 limit = std::acos(std::cos(1.2f) / std::max(std::cos(1.2f), std::cos(pitch)));
        const f32 facing = shown.scanAim - std::clamp(gap, -limit, limit);
        bodyFacing = Gear::Vec3{std::cos(facing), std::sin(facing), 0.0f};
        const Gear::Vec3 up{0.0f, 0.0f, 1.0f};
        body->object->sightBankingSet(&bodyFacing, &up);
    } else {
        // Ours (co-op, coop.md 12.23): in an action of the third person (a bar removed, a loot, a vault...) the owner's body is placed and
        // turned by the interaction (its waypoint and its sight), not by its look: the body takes its owner's facing as it is, not after
        // the steering's 0.8 rad
        if (shown.thirdAction >= 0) {
            bodyFacing = Gear::Vec3{std::cos(shown.facing), std::sin(shown.facing), 0.0f};
            direction = bodyFacing;
            const Gear::Vec3 up{0.0f, 0.0f, 1.0f};
            body->object->sightBankingSet(&bodyFacing, &up);
        }
    }
    body->targetMutable().dir = bodyFacing;
    body->targetMutable().look =
        Gear::Vec3{direction.x * std::cos(pitch), direction.y * std::cos(pitch), std::sin(pitch)};
    body->targetMutable().up = Gear::Vec3{0, 0, 1};

    // The torch: at the body's head a little to the side and ahead, aimed where its owner looks, with its up the world's (the actor's
    // own placement follows the head bone's axes, which put a third person's torch on the ground)
    if (body->skeleton() && flashLight_) {
        Gear::Vec3 head{};
        g_AIFunctionTable->SKL_GlobalTranslationGet(body->skeleton(), kHeadBone, &head);
        const Gear::Vec3 look = body->target().look;
        const Gear::Vec3 right{look.y * 1.0f - look.z * 0.0f, -look.x, 0.0f};  // look x up, the world's up
        const f32 rightLength = std::sqrt(right.x * right.x + right.y * right.y);
        const Gear::Vec3 side =
            rightLength > 1e-4f ? Gear::Vec3{right.x / rightLength, right.y / rightLength, 0.0f} : Gear::Vec3{1, 0, 0};
        const Gear::Vec3 up{side.y * look.z, -side.x * look.z, side.x * look.y - side.y * look.x};  // side x look
        Gear::Mat4 torch = Gear::Mat4::identity();
        torch.m[0] = side.x, torch.m[1] = side.y, torch.m[2] = 0.0f;
        torch.m[4] = look.x, torch.m[5] = look.y, torch.m[6] = look.z;
        torch.m[8] = up.x, torch.m[9] = up.y, torch.m[10] = up.z;
        torch.m[12] = head.x + side.x * kTorchSide + look.x * kTorchAhead;
        torch.m[13] = head.y + side.y * kTorchSide + look.y * kTorchAhead;
        torch.m[14] = head.z + kTorchDown;
        savedMatrix_ = torch;
        overrideMatrix_ = true;
    }

    // The standing idle comes first: its pose is what a weapon's or the scanner's clip is masked with (HumanPuppetThird::remoteArmsBegin)
    auto* third = dynamic_cast<HumanPuppetThird*>(body);
    if (third && !third->idleKnown()) {
        if (body->actions().action() != kActionStand || body->actions().notPlaying(kActionStand))
            body->playAction(kActionStand, true, false, 0);
        return;
    }

    // (out of a grab: the body's own clip back in the slot its first person's took, before a third person's action plays)
    if (shown.grabAction < 0 && remoteGrabAction_ != -1) {
        remoteGrabAction_ = -1;
        remoteClipRestore();
        Gear::trace(Gear::Channel::Coop, "coop body grab action=-1\n");
    }

    // Release can arrive as Weapon_TakeOut while the owner is still in third person.
    // Finish the pad clip locally before letting that action replace it. Grabs and
    // other full-body interactions still take priority.
    if (remoteScanner_ && (!shown.scanning || remoteBusyAction_ == kActionScannerTakeIn)) {
        const bool releasing = !shown.scanning && shown.grabAction < 0 && !shown.deepWater && !shown.mounted &&
                               (shown.thirdAction < 0 || shown.thirdAction == kActionTakeOut ||
                                shown.thirdAction == kActionScannerTakeIn);
        if (third && releasing && body->hasAction(kActionScannerTakeIn, false)) {
            if (remoteBusyAction_ != kActionScannerTakeIn) {
                remoteScannerStop();
                body->playAction(kActionScannerTakeIn, false, true, 0);
                remoteBusyAction_ = kActionScannerTakeIn;
                remoteBusyTime_ = 0.0f;
            } else {
                remoteBusyTime_ += g_AIFunctionTable->TIME_GetDT();
            }
            if (remoteBusyTime_ < body->actionDuration(kActionScannerTakeIn) + 0.25f &&
                (remoteBusyTime_ == 0 || body->actions().pending(kActionScannerTakeIn) ||
                 !body->actions().notPlaying(kActionScannerTakeIn))) {
                third->remoteOwnClipSet(true);
                third->remoteMaskSet(false);
                third->strideArmsSet(false);
                Gear::trace(Gear::Channel::Coop, "coop body pad away action=%d linked=%d ratio=%.3f\n",
                            body->actions().action(), int(remoteScannerLink_ != -1),
                            double(body->actions().nodeRatio(kActionScannerTakeIn)));
                return;
            }
        }
        remoteScannerSet(false);
        remoteScanner_ = false;
        remoteBusyAction_ = remoteThirdAction_ = -1;
    }

    // Take traversal poses from the FPS kit. The replicated position already carries the obstacle's root motion.
    const bool vault = third && !shown.scanning && RemoteBodyShown::vaultAction(shown.thirdAction);
    const bool ladder = third && !shown.scanning && shown.clipPhase >= 0 && RemoteBodyShown::ladderAction(shown.thirdAction);
    const bool bed = third && !shown.scanning && shown.thirdAction == RemoteBodyShown::kBedAction;
    const bool wake = bed && shown.clipPhase >= 0;
    const bool useFirstPerson = vault || ladder || wake;
    if ((RemoteBodyShown::vaultAction(remoteClipSwapped_) || RemoteBodyShown::ladderAction(remoteClipSwapped_) ||
         remoteClipSwapped_ == RemoteBodyShown::kBedAction) &&
        (!useFirstPerson || remoteClipSwapped_ != shown.thirdAction)) {
        remoteClipRestore();
        // A switch between the two bed clips keeps the same action number.
        if (remoteThirdAction_ == shown.thirdAction) remoteThirdAction_ = -1;
    }
    if (useFirstPerson && remoteClipSwapped_ != shown.thirdAction) {
        remoteClipRestore();
        if (remoteWeaponAsked_ != 0) remoteWeaponSet(0);
        if (remoteKitSlotMerge(kFirstPersonPuppetKind, shown.thirdAction)) {
            remoteClipSwapped_ = shown.thirdAction;
            if (wake) remoteThirdAction_ = -1;  // restart slot 500 with the get-up kit
            if (ladder && (shown.thirdAction == 311 || shown.thirdAction == 312))
                remoteKitSlotMerge(kFirstPersonPuppetKind, shown.thirdAction == 311 ? 314 : 313);
        }
    }
    // Whatever puts its owner in the third person (the backpack's kneel, a loot, a grab...) is an action of the third-person
    // puppet, which this body plays too, as the game's own clip (no mask, no look-at, no arm placement of ours) from its start: the action
    // its owner is playing, once each time it changes, until the owner is in the first person again
    if (third) third->remoteOwnClipSet(shown.thirdAction >= 0 || shown.scanning);
    // (the scanner is the third person's too, and has its own handling below: its pad, its light, its lean and its weapon)
    if (shown.thirdAction >= 0 && !shown.scanning && third && (!useFirstPerson || remoteClipSwapped_ == shown.thirdAction) &&
        body->hasAction(shown.thirdAction, false)) {
        third->remoteMaskSet(false);
        third->strideArmsSet(false);
        if (remoteWeaponAsked_ != 0)
            remoteWeaponSet(0);  // (put away: its owner shows none in the third person, weaponTypeShown)
        if (useFirstPerson || bed || shown.mounted) third->remoteWholeClipSet(true, ladder ? shown.clipPhase : -1.0f);
        if (vault && remoteThirdAction_ != shown.thirdAction) third->remoteVaultStart(body->object->posGet());
        if (vault && Gear::traceOn(Gear::Channel::Coop)) remoteWholeClipTrace("vault");
        if (shown.thirdAction != remoteThirdAction_) {
            remoteThirdAction_ = shown.thirdAction;
            remoteBusyAction_ = -1;
            body->playAction(shown.thirdAction, false, true, 0);
            if (bed) Gear::trace(Gear::Channel::Coop, "coop body bed %s\n", wake ? "wake" : "sleep");
            Gear::trace(Gear::Channel::Coop, "coop body third-person action=%d\n", shown.thirdAction);
        }
        if (ladder || wake) {
            body->actions().speedSet(shown.thirdAction, 0.0f);
            body->actions().ratioSet(std::min(shown.clipPhase, 0.9999f));
        }
        // (for the check: the body's facing against its owner's, and the weapon shown, every tenth frame)
        if (remoteThirdTraceClock_++ % 10 == 0) {
            const Gear::Vec3 facing = body->object->sightGet();
            Gear::trace(Gear::Channel::Coop, "coop body third-person facing=%.3f owner=%.3f weapon=%d\n",
                        double(std::atan2(facing.y, facing.x)), double(shown.facing), remoteWeaponType_);
        }

        return;
    }
    // Ours (coop.md 12.72, [I]): in a zombie's grab its owner's first person plays the grab's paired action (the struggle, the kick, the
    // throw-off): the body plays it whole, as the finishing blow (none of ours on it, its lower foot on the floor), the weapon away
    if (shown.grabAction >= 0 && !shown.scanning && third) {
        // (the first person's clip in the body's kit for that number, as the bag's are merged: the third person's kit has its own clips
        // by some of these numbers, which are other clips; put back when the grab's action changes. Not one of the weapons' 20 to 100,
        // which are the held weapon's)
        if (shown.grabAction != remoteGrabAction_) {
            remoteClipRestore();
            if (shown.grabAction < kWeaponActionsFirst || shown.grabAction > kWeaponActionsLast)
                if (remoteKitSlotMerge(kFirstPersonPuppetKind, shown.grabAction)) remoteClipSwapped_ = shown.grabAction;
        }
        const bool has = body->hasAction(shown.grabAction, false);
        if (shown.grabAction != remoteGrabAction_) {
            remoteGrabAction_ = shown.grabAction;
            remoteBusyAction_ = -1;
            if (has) body->playAction(shown.grabAction, false, true, 0);
            Gear::trace(Gear::Channel::Coop, "coop body grab action=%d has=%d\n", shown.grabAction, has ? 1 : 0);
        }
        if (has) {
            third->remoteMaskSet(false);
            third->strideArmsSet(false);
            third->remoteWholeClipSet(true);
            if (remoteWeaponAsked_ != 0) remoteWeaponSet(0);
            remoteWholeClipTrace("grab");
            return;
        }
    }

    // (the scanner's block below keeps its own: the owner's clip is played once each time it changes, not again every frame)
    if (!shown.scanning) {
        if (remoteThirdAction_ != -1) Gear::trace(Gear::Channel::Coop, "coop body third-person action=-1\n");
        remoteThirdAction_ = -1;
    }

    // (the arms swing with the legs only with nothing in the hands: set before the scanner's early return)
    if (third) third->strideArmsSet(shown.weapon <= 0 && !shown.scanning);

    // Keep the current weapon attached until the owner finishes lowering it. A repeated pose
    // must not restart the clip. If the owner cancels, normal weapon selection resumes below.
    const bool traversalLower = shown.thirdAction == RemoteBodyShown::kLowerForTraversal;
    const bool ladderLower = shown.thirdAction == RemoteBodyShown::kLowerForLadder;
    const bool scannerLower = shown.thirdAction == RemoteBodyShown::kLowerForScanner;
    // The lowering snapshot may be brief or missed entirely. Keep the gun and
    // its kit until the remote holster has actually played.
    if (!remoteScanner_ && (ladderLower || traversalLower || scannerLower || (shown.scanning && remoteWeaponType_ > 0))) {
        const bool lowering = remoteWeaponType_ > 0 && body->hasAction(kActionWeaponTakeIn, false);
        const bool start = lowering && remoteBusyAction_ != kActionWeaponTakeIn;
        if (start) {
            body->playAction(kActionWeaponTakeIn, true, false, 0);
            body->actions().speedSet(kActionWeaponTakeIn, ladderLower ? 1.3f : traversalLower ? 1.5f : 1.0f);
            remoteBusyAction_ = kActionWeaponTakeIn;
            remoteBusyTime_ = 0.0f;
        }
        if (lowering && !start) remoteBusyTime_ += g_AIFunctionTable->TIME_GetDT();
        const bool playing = lowering && remoteBusyTime_ < body->actionDuration(kActionWeaponTakeIn) + 0.25f &&
                             (body->actions().pending(kActionWeaponTakeIn) || !body->actions().notPlaying(kActionWeaponTakeIn));
        if (!shown.scanning || start || playing) {
            if (third) {
                third->remoteOwnClipSet(false);
                third->remoteViewSet(false);
                third->strideArmsSet(false);
                using Grip = HumanPuppetThird::SupportGrip;
                third->remoteMaskSet(remoteWeaponType_ > 0, false, traversalLower || ladderLower ? Grip::None : Grip::Draw);
            }
            if (lowering && Gear::traceOn(Gear::Channel::Coop)) {
                OBJ* gun = weaponInUse_ && weaponInUse_->puppet() ? weaponInUse_->puppet()->object : nullptr;
                const f32 height = gun ? gun->posGet().z - body->object->posGet().z : 0;
                Gear::trace(Gear::Channel::Coop, "coop body holster action=%d weapon=%d ratio=%.3f height=%.3f\n",
                            body->actions().action(), remoteWeaponType_, double(body->actions().nodeRatio(kActionWeaponTakeIn)),
                            double(height));
            }
            return;
        }
    }

    if (shown.scanning && !remoteScanner_) {
        if (remoteWeaponAsked_ != 0) remoteWeaponSet(0);
        remoteScanner_ = true;
        remoteScannerSet(true);
        remoteBusyAction_ = -1;
        if (body->hasAction(kActionScannerTakeOut, false)) {
            body->playAction(kActionScannerTakeOut, false, true, 0);
            remoteThirdAction_ = kActionScannerTakeOut;
        }
    }

    // The pad's blue light at the pad (3 cm along its Z, as the application places its own: APPAim::blueLightPlace), and the loop's lean
    // toward where its owner looks (the loop is a tree: Puppet::actionVariableSet, BehaviourScanner::loopLean)
    if (remoteScanner_ && remoteScannerRef_ && remoteScannerLight_) {
        OBJ* pad = g_AIFunctionTable->SCR_ObjRefResolve(remoteScannerRef_);
        OBJ* light = g_AIFunctionTable->SCR_ObjRefResolve(remoteScannerLight_);
        if (pad && light) {
            Gear::Mat4 matrix;
            pad->matrixGetM44(&matrix);
            const Gear::Vec3 z = pad->bankingGet();
            matrix.m[12] += z.x * kBlueLightAlongZ;
            matrix.m[13] += z.y * kBlueLightAlongZ;
            matrix.m[14] += z.z * kBlueLightAlongZ;
            light->matrixSetM44(&matrix);
            // The third-person prop bone tilts with the wrists. Aim along the replicated
            // scanner sight instead, keeping the light at the prop's offset.
            const Gear::Vec3 look = body->target().look;
            const Gear::Vec3 up{-direction.x * std::sin(pitch), -direction.y * std::sin(pitch), std::cos(pitch)};
            light->sightBankingSet(&look, &up);
        }
    }
    // The scanner's actions are the game's own, as its owner's third-person puppet plays them (the scanner is the third person's: the take-out
    // 350, the loop 351, the turns 354 to 357 that BehaviourScanner::raisedTurns plays past 1.3 rad, the take-in 352), each played once when its
    // owner's changes; the loop leans toward the look as loopLean does, from the angle between the body (turned as the owner's) and the look.
    // The body's own look-at, arm placement, arm swing, spine lean and hips' sway are off (HumanPuppetThird::remoteOwnClipSet), and the
    // weapon is put away while the pad is out (the game lowers it), taken out again after
    if (remoteScanner_ && third) {
        third->remoteMaskSet(false);
        if (remoteWeaponAsked_ != 0) remoteWeaponSet(0);
        const Gear::Vec3 face = bodyFacing;
        const f32 angle =
            std::atan2(face.x * direction.y - face.y * direction.x, face.x * direction.x + face.y * direction.y);
        const bool owners = shown.thirdAction >= kActionScannerTakeOut && shown.thirdAction <= kActionScannerLast &&
                            body->hasAction(shown.thirdAction, false);
        if (owners && shown.thirdAction != remoteThirdAction_) {
            remoteThirdAction_ = shown.thirdAction;
            body->playAction(shown.thirdAction, false, true, 0);
        } else if (!owners && body->actions().action() != kActionScannerLoop &&
                   !body->actions().pending(kActionScannerTakeOut) &&
                   body->actions().notPlaying(kActionScannerTakeOut)) {
            body->playAction(kActionScannerLoop, false, false, 0);  // (its owner's action not heard yet: the loop)
        }

        // (the loop's lean is the first person's tree, BehaviourScanner::loopLean sets its variables on the puppet of kind 0: the third
        // person's loop takes none, and weighted as the first person's it held the pad still with the left hand off it)

        // The pad and the hands: each hand's distance to the pad (the left hand holds it from the other side)
        f32 leftPad = -1.0f, rightPad = -1.0f;
        if (remoteScannerRef_ && body->skeleton())
            if (OBJ* pad = g_AIFunctionTable->SCR_ObjRefResolve(remoteScannerRef_)) {
                const Gear::Vec3 at = pad->posGet();
                Gear::Vec3 left{}, right{};
                g_AIFunctionTable->SKL_GlobalTranslationGet(body->skeleton(), kLeftHandBone, &left);
                g_AIFunctionTable->SKL_GlobalTranslationGet(body->skeleton(), kRightHandBone, &right);
                auto distance = [&](const Gear::Vec3& hand) {
                    return std::sqrt((hand.x - at.x) * (hand.x - at.x) + (hand.y - at.y) * (hand.y - at.y) +
                                     (hand.z - at.z) * (hand.z - at.z));
                };
                leftPad = distance(left);
                rightPad = distance(right);
            }
        // (the pad's place against the body, the look shown, and the clip's clock: scanner_live reads them)
        Gear::Vec3 padAt = body->object->posGet();
        if (OBJ* pad = remoteScannerRef_ ? g_AIFunctionTable->SCR_ObjRefResolve(remoteScannerRef_) : nullptr)
            padAt = pad->posGet();
        const Gear::Vec3 bodyAt = body->object->posGet();
        Gear::trace(
            Gear::Channel::Coop,
            "coop body scan angle=%.2f action=%d owner=%d leftpad=%.3f rightpad=%.3f yaw=%.2f owneryaw=%.2f weapon=%d "
            "pad=%.4f,%.4f,%.4f lookyaw=%.3f ratio=%.3f\n",
            double(angle), body->actions().action(), shown.thirdAction, double(leftPad), double(rightPad),
            double(std::atan2(body->object->sightGet().y, body->object->sightGet().x)), double(shown.facing),
            remoteWeaponType_, double(padAt.x - bodyAt.x), double(padAt.y - bodyAt.y), double(padAt.z - bodyAt.z),
            double(std::atan2(direction.y, direction.x)), double(body->actions().nodeRatio(body->actions().action())));

        return;
    }


    // Deep water: the bag over its head as its owner's BehaviourDeepWater plays it (0x10105900): the weapon away, the lift's take-out
    // (120) with the body's backpack shown on RightProp1, then held, still (121) or, faster than 0.05 m/s, walking (122), and the
    // take-in (123) as soon as the owner starts lowering the bag, the bag hidden after. The clips are the first person's: their arms over the body's
    // own legs and spine, as a weapon's are
    if (third && (shown.deepWater || remoteBagState_ != kBagNone)) {
        if (remoteWeaponAsked_ != 0) remoteWeaponSet(0);
        remoteBusyAction_ = -1;
        remoteAimEdge_ = false;
        third->remoteMaskSet(true, false, HumanPuppetThird::SupportGrip::Independent);
        third->strideArmsSet(false);
        auto over = [&](i32 action) { return !body->actions().pending(action) && body->actions().notPlaying(action); };
        auto play = [&](i32 action) {
            if (body->hasAction(action, false)) body->playAction(action, true, false, 0);
        };
        const i32 before = remoteBagState_;
        switch (remoteBagState_) {
            case kBagNone:
                remoteBagShow(true);
                play(kActionLiftTakeOut);
                remoteBagState_ = kBagTakeOut;
                break;
            case kBagTakeOut:
                if (!shown.deepWater) {
                    play(kActionLiftTakeIn);
                    remoteBagState_ = kBagTakeIn;
                } else if (body->actions().action() != kActionLiftTakeOut || over(kActionLiftTakeOut))
                    remoteBagState_ = kBagHeld;
                break;
            case kBagHeld: {
                if (!shown.deepWater) {
                    play(kActionLiftTakeIn);
                    remoteBagState_ = kBagTakeIn;
                    break;
                }
                const f32 speed = std::sqrt(shown.velocity.x * shown.velocity.x + shown.velocity.y * shown.velocity.y);
                const i32 wanted = speed > kBagWalkingSpeed ? kActionLiftMove : kActionLiftWait;
                if (body->actions().action() != wanted || over(wanted)) play(wanted);
                break;
            }
            case kBagTakeIn:
                if (shown.deepWater) {  // (back in before the bag was put away)
                    play(kActionLiftTakeOut);
                    remoteBagState_ = kBagTakeOut;
                } else if (body->actions().action() != kActionLiftTakeIn || over(kActionLiftTakeIn)) {
                    remoteBagShow(false);
                    remoteBagState_ = kBagNone;
                }
                break;
            default:
                break;
        }
        // (for the check: the bag's height over the head bone, every tenth frame and at each change)
        if (remoteBagState_ != before || remoteThirdTraceClock_++ % 10 == 0) {
            f32 above = -9.0f;
            if (OBJ* bag = body->backpackObject(); bag && body->skeleton() && remoteBagLink_ != -1) {
                Gear::Vec3 head{};
                g_AIFunctionTable->SKL_GlobalTranslationGet(body->skeleton(), kHeadBone, &head);
                above = bag->posGet().z - head.z;
            }
            Gear::trace(Gear::Channel::Coop,
                        "coop body deep water state=%d action=%d has=%d bag=%d above=%.3f weapon=%d\n", remoteBagState_,
                        body->actions().action(), int(body->hasAction(kActionLiftWait, false)),
                        int(remoteBagLink_ != -1), double(above), remoteWeaponType_);
        }
        if (remoteBagState_ != kBagNone) return;
        third->remoteMaskSet(false);
    }

    // The weapon in its hand, as its owner holds it: it comes out with the kit's take-out (30) when it was empty-handed or another
    remoteAimingNow_ = shown.aiming;
    const bool shoving = remoteBusyAction_ == kActionPush || remoteBusyAction_ == kActionPushCrouched;
    if (shown.weapon != remoteWeaponAsked_) {
        const bool drawn = shown.weapon > 0;
        remoteWeaponSet(shown.weapon);
        remoteBusyAction_ = -1;
        if (drawn && remoteWeaponType_ == shown.weapon && body->hasAction(kActionTakeOut, false)) {
            body->playAction(kActionTakeOut, true, false, 0);
            remoteBusyAction_ = kActionTakeOut;
        }
    }

    // Crouching with the weapon in hand: its kit's StandToCrouch, as its owner's CrouchIn plays it (0x100F70D0, docs/player.md, Crouch)
    const bool crouched = shown.crouchDrop > 0.0f;
    if (crouched != remoteCrouchEdge_) {
        remoteCrouchEdge_ = crouched;
        if (crouched && remoteWeaponType_ > 0 && remoteBusyAction_ == -1 &&
            body->hasAction(kActionStandToCrouch, false)) {
            body->playAction(kActionStandToCrouch, true, false, 0);
            body->actions().speedSet(kActionStandToCrouch, kStandToCrouchSpeed);
            remoteBusyAction_ = kActionStandToCrouch;
            remoteBusyTime_ = 0.0f;
        }
        Gear::trace(Gear::Channel::Coop, "coop body crouch=%d weapon=%d action=%d\n", crouched ? 1 : 0,
                    remoteWeaponType_, body->actions().action());
    }

    // The weapon is drawn with the world: the first person's weapon has the depth range (draw mask bit 0x100: squeezed in front of
    // everything so it never meets a wall), which the same weapon's puppet of this body carries too
    if (weaponInUse_ && weaponInUse_->hasDepthRange())
        if (Puppet* weaponPuppet = weaponInUse_->puppet()) weaponPuppet->depthRangeSet(false, false);

    // Only the clip's arms are the body's while it holds a weapon or the pad
    // (and while it reloads, as aimed: the arms on the look, not at the clip's chest, coop.md 12.59)
    const bool reloading = remoteBusyAction_ == kActionReload || remoteBusyAction_ == kActionReloadFromAim ||
                           (remoteWeaponType_ == kDoubleBarrel && barrelStage(remoteBusyAction_) >= 0) ||
                           remoteBusyAction_ == kActionReloadRound || remoteBusyAction_ == kActionReloadRoundExpert ||
                           remoteBusyAction_ == kActionReloadEnd || remoteBusyAction_ == kActionReloadEndExpert;
    if (third) {
        using Grip = HumanPuppetThird::SupportGrip;
        Grip grip = Grip::None;
        if (!shoving && remoteWeaponType_ > 0 && weaponInUse_ && weaponInUse_->handToHand()) {
            grip = Grip::Melee;
        } else if (!shoving && remoteWeaponType_ > 0 && remoteWeaponType_ < kRemoteThrowableTypeFirst && weaponInUse_) {
            const i32 action = body->actions().action();
            if (remoteBusyAction_ == kActionTakeOut) {
                grip = Grip::Draw;
            } else if (reloading) {
                if (remoteWeaponType_ == kDoubleBarrel)
                    grip = Grip::BarrelReload;
                else if (remoteWeaponType_ == kBenelliM4)
                    grip = Grip::BenelliReload;
                else if (remoteWeaponType_ == kPumpShotgun &&
                         (action == kActionReloadEnd || action == kActionReloadEndExpert))
                    grip = Grip::PumpEnd;
                else
                    grip = Grip::Reload;
            } else if (shown.aiming || action == kActionShoot || action == kActionWeaponWait || action == kActionAimToNeutral ||
                     action == kActionIronSightWait) {
                if (shown.thirdAction == RemoteBodyShown::kScopedAim && shown.aiming)
                    grip = remoteWeaponType_ == kRemington770 ? Grip::ScopedRifle : Grip::ScopedBow;
                else if (remoteWeaponType_ == kDoubleBarrel)
                    grip = Grip::DoubleBarrel;
                else if (remoteWeaponType_ == kPumpShotgun)
                    grip = Grip::Pump;
                else if (remoteWeaponType_ == kBenelliM4 ||
                         remoteWeaponType_ == kLeeEnfield || remoteWeaponType_ == kRemington770)
                    grip = Grip::LongStock;
                else
                    grip = Grip::Hold;
            }
        }
        // Keep the shoulders anchored through idle, ready, release and mine placement.
        if (!shoving && remoteWeaponType_ >= kRemoteThrowableTypeFirst) grip = Grip::Independent;
        third->remoteMaskSet(remoteWeaponType_ > 0 || shoving, shown.aiming || shoving || reloading, grip);
    }
    // Ours (coop.md 12.72, [I]): its owner's finishing blow is the whole body's (the stomp is the legs'; the bat's swing bends the back):
    // the clip as it is, none of the body's own gait, look, arms or shoulders on it
    const bool finishing = remoteBusyAction_ != -1 && remoteBusyAction_ == remoteFinishAction_;
    if (third) third->remoteWholeClipSet(finishing);
    if (!finishing && remoteFinishAction_ != -1) {
        remoteFinishAction_ = -1;
        if (remoteGrabAction_ == -1) remoteClipRestore();
    }
    if (finishing) remoteWholeClipTrace("finishing");

    // What it plays: an event's action (a shot, a reload, the take-out) to its end, else the aim, the weapon's wait or the standing
    // action
    if (remoteBusyAction_ != -1) {
        remoteBusyTime_ += g_AIFunctionTable->TIME_GetDT();
        // Hold the last frame between reliable shell events. Bound the wait if interrupted.
        if (remoteWeaponType_ == kDoubleBarrel && barrelStage(remoteBusyAction_) >= 0 &&
            barrelStage(remoteBusyAction_) < 3 && remoteBusyTime_ < body->actionDuration(remoteBusyAction_) + 0.5f)
            return;
        if ((remoteWeaponType_ == kPumpShotgun || remoteWeaponType_ == kBenelliM4) && reloading &&
            remoteBusyAction_ != kActionReloadEnd &&
            remoteBusyAction_ != kActionReloadEndExpert &&
            remoteBusyTime_ < body->actionDuration(remoteBusyAction_) / remoteShellSpeed_ + 0.35f)
            return;
        const bool shoveOver = shoving && remoteBusyTime_ > kShoveSeconds;
        if (!shoveOver && body->actions().action() == remoteBusyAction_ &&
            !body->actions().notPlaying(remoteBusyAction_))
            return;

        if (remoteWeaponType_ == kDoubleBarrel && barrelStage(remoteBusyAction_) >= 0 && weaponInUse_)
            if (auto* gun = dynamic_cast<Weapon_Puppet*>(weaponInUse_->puppet())) gun->cartridgesRender(false);
        remoteBusyAction_ = -1;
    }

    // The weapon is held (the kit's wait, 39) until its owner aims: the raise (47) when the right mouse goes down, the aim's wait (42)
    // for as long as it is held, the release (48) and the wait again (the firearms' 10.3)
    const bool aimingWeapon = remoteWeaponType_ > 0 && shown.aiming;
    if (remoteWeaponType_ > 0 && aimingWeapon != remoteAimEdge_) {
        remoteAimEdge_ = aimingWeapon;
        const i32 transition = aimingWeapon ? kActionNeutralToAim : kActionAimToNeutral;
        if (body->hasAction(transition, false)) {
            body->playAction(transition, true, false, 0);
            remoteBusyAction_ = transition;
            remoteBusyTime_ = 0.0f;
            Gear::trace(Gear::Channel::Coop, "coop body aim transition=%d weapon=%d\n", transition, remoteWeaponType_);

            return;
        }
    }

    i32 idle = kActionStand;
    if (remoteWeaponType_ > 0) {
        const i32 wanted = aimingWeapon ? kActionIronSightWait : kActionWeaponWait;
        if (body->hasAction(wanted, false))
            idle = wanted;
        else if (body->hasAction(kActionIronSightWait, false))
            idle = kActionIronSightWait;
    }
    if (idle == kActionWeaponWait) {
        // (the wait is a tree of the breathless wait, item 0, and the normal one, item 1: the normal one, as at full stamina)
        body->actionVariableSet(kActionWeaponWait, 0, 0.0f);
        body->actionVariableSet(kActionWeaponWait, 1, 1.0f);
    }

    // (played once: a tree such as the wait answers "not playing" while it loops, and playing it again every frame held its first frame)
    if (body->actions().action() != idle) body->playAction(idle, true, false, 0);
    // the standing idle at the remote body's own speed (T533; PuppetActions::speedSet, 0x102735D0: only while it is the action asked for)
    body->actions().speedSet(kActionStand, HumanPuppetThird::kRemoteIdleSpeed);
}

void PlayableActor::remoteShotShow(i32 attack) {
    // A gun's shot as the weapon makes it (Weapon_Entity::shoot: its sound, its puppet's shoot action and flash, the casing, the
    // bullet toward the hits the aim's rays find and the noise that zombies hear), from this body's head along its owner's look. Not
    // a hand-to-hand weapon's swing (its hits are its owner's machine's: the guest sends them, as a guest's blow on a zombie is), and
    // never the hit itself: a bullet of a remote body does no damage here (Effect_Base: the owner's machine applied it)
    Weapon_Entity* weapon = weaponInUse_;
    HumanPuppet* body = puppet();
    if (!weapon || !body || !body->skeleton() || weapon->handToHand()) return;

    Gear::Vec3 head{};
    g_AIFunctionTable->SKL_GlobalTranslationGet(body->skeleton(), kHeadBone, &head);
    const Gear::Vec3 look = body->target().look;
    const f32 flat = std::sqrt(look.x * look.x + look.y * look.y);
    const Gear::Vec3 side = flat > 1e-4f ? Gear::Vec3{look.y / flat, -look.x / flat, 0.0f} : Gear::Vec3{1, 0, 0};
    const Gear::Vec3 up{side.y * look.z - 0.0f, -side.x * look.z, side.x * look.y - side.y * look.x};
    Gear::Mat4 aim = Gear::Mat4::identity();
    aim.m[0] = side.x, aim.m[1] = side.y, aim.m[2] = side.z;
    aim.m[4] = look.x, aim.m[5] = look.y, aim.m[6] = look.z;
    aim.m[8] = up.x, aim.m[9] = up.y, aim.m[10] = up.z;
    aim.m[12] = head.x, aim.m[13] = head.y, aim.m[14] = head.z;
    weapon->aimMatrixSet(aim);

    // (a round is always there: the owner's machine counts them)
    if (weapon->clipCapacity() != -1) weapon->clipSet(weapon->clipCapacity());
    weapon->movingSet(false);
    WeaponHits hits;
    weapon->pressHits(attack, hits);
    weapon->matrixUpdate();
    const Gear::Mat4& matrix = weapon->matrix();
    weapon->shoot(attack, {matrix.m[12], matrix.m[13], matrix.m[14]}, {matrix.m[4], matrix.m[5], matrix.m[6]});
    // its impacts where its owner's rays found them, sent ahead of the shot (coop.md 12.58); its own rays' only when none came
    std::vector<WeaponPafRecord> sent;
    if (CoopLink::shotImpactsTake(*this, sent))
        weapon->pafRecordsSet(std::move(sent));
    else
        weapon->pafRecordsFrom(hits);
}

void PlayableActor::remoteBodyEvent(RemoteBodyEvent event, i32 argument) {
    // What its owner did with the weapon in its hand, shown (docs/after-finishing/coop.md 12.14): the arms' action of the kit
    // that the weapon's own third-person kit merged (the first person's numbers), the weapon puppet's own action (the gun's
    // slide, magazine; its sounds and flash come with its actions) and, for a gun's shot, the weapon's shot itself
    HumanPuppet* body = puppet();
    Weapon_Entity* weapon = weaponInUse_;
    if (!body || health() <= 0.0f) return;

    // A shove: the arms' push (46, in the weapon kits' set; 212 crouched), with or without the weapon in the hands
    if (event == RemoteBodyEvent::Push) {
        if (body->hasAction(argument, false)) {
            body->playAction(argument, true, false, 0);
            remoteBusyAction_ = argument;
            remoteBusyTime_ = 0.0f;
            if (auto* third = dynamic_cast<HumanPuppetThird*>(body)) third->shoveRestart();
        }

        return;
    }

    // Ours (coop.md 12.67, [I]): its owner's finishing blow, the melee kit's FinishHim (BehaviourFinishHim's generic 0x1000003): the
    // action its first person played, which the body's merged weapon kit has by the same number, else the body's own generic
    if (event == RemoteBodyEvent::Finish) {
        // (with no weapon in its hands the body's kit holds the third person's own clip by that number, not the first person's stomp: the
        // first person's merged in for the blow, put back after it)
        remoteClipRestore();
        if (remoteWeaponType_ <= 0 && remoteKitSlotMerge(kFirstPersonPuppetKind, argument))
            remoteClipSwapped_ = argument;
        const i32 action = body->hasAction(argument, false) ? argument : body->genericLookup(kGenericFinishHim);
        const bool played = action >= 0 && body->hasAction(action, false);
        if (played) {
            body->playAction(action, true, false, 0);
            remoteBusyAction_ = action;
            remoteBusyTime_ = 0.0f;
            remoteFinishAction_ = action;
        } else {
            remoteClipRestore();
        }
        Gear::trace(Gear::Channel::Coop, "coop body finish action=%d played=%d\n", action, played ? 1 : 0);
        return;
    }

    // Ours (coop.md 12.67): a rise of its owner's mashing (such as a manhole's cover): the mashing kit's item
    // its owner heard (APPMashing's SND_Play at its actor, 0x1022FB10), here at the body, from this machine's mashing application's kit
    if (event == RemoteBodyEvent::Mash) {
        // (the kit the application's ready takes, 0x1022F4E0: its object's MDF of class 0x16)
        const DRCManager* drc = DRCManager::instance();
        const DRCApplication* mashing = drc ? drc->applicationAt(DRCManager::kMashingApplication) : nullptr;
        MDF* kit =
            mashing && mashing->object ? g_AIFunctionTable->OBJ_MDFGet(mashing->object, kMashingKitClass, 0) : nullptr;
        if (kit && argument >= 0) g_AIFunctionTable->SND_Play(kit, argument, body->object, 0);
        Gear::trace(Gear::Channel::Coop, "coop body mash item=%d kit=%d\n", argument, kit ? 1 : 0);
        return;
    }

    // Ours (coop.md 12.55, [I]): its owner's close headshot's blood (PlayableActor::headshotBlood on its arms) shown on the whole body
    // (the blood channel, 0xE, in every region of its outfit), and taken off when its owner's goes off
    if (event == RemoteBodyEvent::Blood) {
        remoteBloodShow(body, argument != 0, argument != 0 && remoteBloodTime_ >= 0.0f);
        remoteBloodTime_ = argument != 0 ? 0.0f : -1.0f;
        Gear::trace(Gear::Channel::Coop, "coop body blood on=%d\n", argument != 0 ? 1 : 0);
        return;
    }

    // Ours (coop.md 12.56): its owner's breath and anxious voice, kept playing by remoteBodyAnimate
    if (event == RemoteBodyEvent::Breath) {
        remoteBreathItem_ = argument;
        return;
    }
    if (event == RemoteBodyEvent::Anxious) {
        remoteAnxiousItem_ = argument != 0 ? kRemoteAnxiousItem : -1;
        return;
    }

    if (!weapon) return;
    if (event == RemoteBodyEvent::DryClick) {
        weapon->dryClick();
        return;
    }

    if (weapon->weaponType() == kDoubleBarrel &&
        (event == RemoteBodyEvent::Reload || event == RemoteBodyEvent::ReloadRound)) {
        const bool opening = event == RemoteBodyEvent::Reload;
        const i32 arms = opening ? argument & 0xff : argument;
        const int stage = barrelStage(arms);
        if (stage < 0 || opening != (stage == 0)) return;
        const i32 gunAction = (arms >= 85 ? 14 : 9) + stage;
        const f32 speed = opening ? std::clamp(f32(argument >> 9) / kRemoteReloadSpeedScale, 0.1f, 4.0f) : 1.0f;
        if (auto* gun = dynamic_cast<Weapon_Puppet*>(weapon->puppet())) {
            if (opening) {
                if (!gun->cartridgesMade()) gun->cartridges(2);
                remoteShellsWorldDepth(*gun);
                gun->cartridges((argument & 0x100) ? 1 : 0);
                g_AIFunctionTable->SND_InstanceParamSet(-1, kReloadSpeedSoundGlobal, speed);
            } else if (stage == 1) {
                gun->cartridgesShow(true, true);
            } else {
                gun->cartridgesShownSet(stage == 2);
            }
            if (gun->hasAction(gunAction, false)) {
                gun->playAction(gunAction, true, false, 0);
                gun->actions().speedSet(gunAction, speed);
            }
        }
        if (body->hasAction(arms, false)) {
            body->playAction(arms, true, false, 0);
            body->actions().speedSet(arms, speed);
            Gear::trace(Gear::Channel::Coop, "coop double-barrel stage=%d arms=%d gun=%d\n", stage, arms, gunAction);
            remoteBusyAction_ = arms;
            remoteBusyTime_ = 0.0f;
        }
        return;
    }

    // Ours (coop.md 12.56): its owner's reload cancelled (PlayableActor::reloadCancel, 0x100E5990): the arms' cancel action it played
    // (36, 84 the expert's) and the weapon puppet back to its wait (action 0, the ready state's, 0x10053F50)
    if (event == RemoteBodyEvent::ReloadCancel) {
        // Some kits omit 36/84 or leave them empty. Release the old reload
        // either way so the next pose can select aim or idle without waiting
        // for the interrupted clip. Shell loaders can still play their close.
        remoteBusyAction_ = -1;
        remoteBusyTime_ = 0.0f;
        if ((argument == kActionReloadEnd || argument == kActionReloadEndExpert) && body->hasAction(argument, true)) {
            body->playAction(argument, true, false, 0);
            remoteBusyAction_ = argument;
        }
        if (Puppet* weaponPuppet = weapon->puppet()) {
            if (weapon->weaponType() == kDoubleBarrel)
                if (auto* gun = dynamic_cast<Weapon_Puppet*>(weaponPuppet)) gun->cartridgesRender(false);
            if (weaponPuppet->hasAction(kWeaponPuppetWait, false))
                weaponPuppet->playAction(kWeaponPuppetWait, true, false, 0);
        }
        Gear::trace(Gear::Channel::Coop, "coop body reload cancel action=%d\n", argument);
        return;
    }

    // A one-by-one reload's next round or its end (the pump shotgun's shells, docs/after-finishing/coop.md 12.23): the arms' action its
    // owner played (35 / 83 a round, 36 / 84 the end: PlayableActor::reloadRoundEnded, 0x100E5F50), and the weapon puppet's reload
    // again for a round, its end for the end
    if (event == RemoteBodyEvent::ReloadRound) {
        if (body->hasAction(argument, false)) {
            body->playAction(argument, true, false, 0);
            body->actions().speedSet(argument, remoteShellSpeed_);
            remoteBusyAction_ = argument;
            remoteBusyTime_ = 0.0f;
        }
        const bool end = argument == kActionReloadEnd || argument == kActionReloadEndExpert;
        if (Puppet* weaponPuppet = weapon->puppet()) {
            const i32 own = end ? kWeaponPuppetReloadEnd : kWeaponPuppetReload;
            if (weaponPuppet->hasAction(own, false)) {
                weaponPuppet->playAction(own, true, false, 0);
                weaponPuppet->actions().speedSet(own, remoteShellSpeed_);
            }
        }
        Gear::trace(Gear::Channel::Coop, "coop body reload round action=%d end=%d\n", argument, end ? 1 : 0);

        return;
    }

    const bool aiming = event == RemoteBodyEvent::Reload ? (argument & 1) != 0 : remoteAimingNow_;
    // a reload's speed (its owner's handling modifiers' ratio, in 1024ths; 1 from an older event): its arms and weapon puppet at it, and
    // the sound global the weapon's reload sets from it (Weapon_Entity::reloadEnter, 0x10056E20: 0xA5), which the reload sounds' pitch
    // follows (coop.md 12.60)
    const i32 speedCode = event == RemoteBodyEvent::Reload ? (argument >> 1) : 0;
    const f32 reloadSpeed = speedCode > 0 ? f32(speedCode) / kRemoteReloadSpeedScale : 1.0f;
    i32 action = -1;
    switch (event) {
        case RemoteBodyEvent::Shot:
            if (weapon->handToHand() || weapon->weaponType() >= kRemoteThrowableTypeFirst) {
                action = argument;  // the owner's blow or throw: the action it played
                if (Puppet* weaponPuppet =
                        weapon->puppet())  // (the weapon's own swing: the bat's and the boots' action 1)
                    if (weaponPuppet->hasAction(kWeaponPuppetShoot, false))
                        weaponPuppet->playAction(kWeaponPuppetShoot, false, false, 0);
            } else {
                action = weapon->shootAction(argument);
                if (action == -1) action = kActionShoot;
            }
            break;

        case RemoteBodyEvent::Reload:
            remoteShellSpeed_ = reloadSpeed;
            remoteBusyTime_ = 0.0f;
            action = aiming ? kActionReloadFromAim : kActionReload;
            if (Puppet* weaponPuppet = weapon->puppet())
                if (weaponPuppet->hasAction(kWeaponPuppetReload, false)) {
                    weaponPuppet->playAction(kWeaponPuppetReload, true, false, 0);
                    weaponPuppet->actions().speedSet(kWeaponPuppetReload, reloadSpeed);
                }
            g_AIFunctionTable->SND_InstanceParamSet(-1, kReloadSpeedSoundGlobal, reloadSpeed);
            break;
    }

    if (event == RemoteBodyEvent::Shot && !weapon->handToHand() && weapon->weaponType() < kRemoteThrowableTypeFirst) {
        remoteShotShow(argument);
        if (auto* third = dynamic_cast<HumanPuppetThird*>(body)) {
            const i32 type = weapon->weaponType();
            const bool shotgun = type == kPumpShotgun || type == kDoubleBarrel || type == kBenelliM4;
            const bool rifle = type == kLeeEnfield || type == kRemington770;
            third->remoteShotKick(shotgun ? 8.4f : rifle ? 6.8f : 4.1f);
        }
    }

    if (action != -1 && body->hasAction(action, false)) {
        body->playAction(action, true, false, 0);
        if (event == RemoteBodyEvent::Reload) body->actions().speedSet(action, reloadSpeed);
        remoteBusyAction_ = action;
    }
}

void PlayableActor::remoteBodyStrideTrace() const {
    // For the walk's check (docs/after-finishing/coop.md 12.13): the body's speed, the stride's weight and phase, where it stands and its
    // shins' sights in its own space, traced often enough (every 6 frames) for a cycle of 36 frames at a walk's speed
    const auto* third = dynamic_cast<const HumanPuppetThird*>(puppet());
    if (!third || !third->skeleton()) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    {
        // The idle's life (the chest's and the head's places in the body's space, against its feet): for the check that the body breathes
        // with a weapon in its hands as without
        Gear::Vec3 chest{}, head{}, at = third->object->posGet();
        ai.SKL_GlobalTranslationGet(third->skeleton(), kSpine2Bone, &chest);
        ai.SKL_GlobalTranslationGet(third->skeleton(), kHeadBone, &head);
        // and the standing idle's clock against its span (T533): the played clip's (its node's ratio of the action's length) or, under a
        // weapon's arms, the sampled one's
        f32 clock = third->idleClock();
        f32 span = third->idleSpan();
        if (third->actions().action() == kActionStand) {
            MDF* kit = third->actions().kit();
            span = kit ? ai.ACT_ActionDurationGet(kit, kActionStand, -1) : 0.0f;
            clock = kit ? ai.ACT_NodeRatioGet(kit, 0, third->actions().node()) * span : 0.0f;
        }
        Gear::trace(
            Gear::Channel::Coop,
            "coop body idle action=%d weapon=%d chest=%.4f,%.4f,%.4f head=%.4f,%.4f,%.4f clock=%.4f span=%.4f crouch=%.3f\n",
            third->actions().action(), remoteWeaponType_, double(chest.x - at.x), double(chest.y - at.y),
            double(chest.z - at.z), double(head.x - at.x), double(head.y - at.y), double(head.z - at.z), double(clock),
            double(span), double(third->crouchShare()));
    }
    Gear::Vec3 shins[2]{};
    ai.SKL_GlobalSightGet(third->skeleton(), kLeftLegBone, &shins[0]);
    ai.SKL_GlobalSightGet(third->skeleton(), kRightLegBone, &shins[1]);
    for (Gear::Vec3& shin : shins) {
        const Gear::Vec3 global = shin;
        ai.OBJ_VecGlobalToLocal(third->object, &global, &shin);
    }
    const Gear::Vec3& velocity = third->strideVelocity();
    const Gear::Vec3 feet = object->posGet();
    Gear::Vec3 foot[2]{};
    ai.SKL_GlobalTranslationGet(third->skeleton(), kLeftFootBone, &foot[0]);
    ai.SKL_GlobalTranslationGet(third->skeleton(), kRightFootBone, &foot[1]);
    Gear::trace(
        Gear::Channel::Coop,
        "coop body stride speed=%.2f blend=%.2f phase=%.2f at=%.2f,%.2f left=%.2f,%.2f,%.2f right=%.2f,%.2f,%.2f "
        "feet=%.3f,%.3f,%.3f,%.3f,%.3f,%.3f stance=%d%d steps=%u run=%.2f sprint=%.2f recoil=%.2f\n",
        double(std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y)), double(third->strideBlend()),
        double(third->stridePhase()), double(feet.x), double(feet.y), double(shins[0].x), double(shins[0].y),
        double(shins[0].z), double(shins[1].x), double(shins[1].y), double(shins[1].z), double(foot[0].x),
        double(foot[0].y), double(foot[0].z), double(foot[1].x), double(foot[1].y), double(foot[1].z),
        third->strideFootStance(0) ? 1 : 0, third->strideFootStance(1) ? 1 : 0, third->strideSteps(),
        double(third->strideRun()), double(third->strideSprint()), double(third->recoilDegrees()));
}

void PlayableActor::remoteBodyArmsTrace() const {
    // For the aimed arms' check (docs/after-finishing/coop.md 12.21, item D), each frame its owner aims: the weapon's forward and the
    // look, then the shoulder joints, the elbows and the hands (right then left) in metres from the feet, and the body's facing
    const HumanPuppet* body = puppet();
    if (!body || !body->skeleton() || !weaponInUse_ || !weaponInUse_->puppet() || !remoteAimingNow_) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const Gear::Vec3 feet = object->posGet();
    auto from = [&](u32 bone) {
        Gear::Vec3 at{};
        ai.SKL_GlobalTranslationGet(body->skeleton(), bone, &at);
        return Gear::Vec3{at.x - feet.x, at.y - feet.y, at.z - feet.z};
    };
    const Gear::Vec3 points = weaponInUse_->puppet()->object->sightGet();
    const Gear::Vec3 look = body->target().look;
    const Gear::Vec3 facing = body->object->sightGet();
    const auto chest = from(kSpine2Bone);
    const Gear::Vec3 at[6] = {from(kRightArmBone),    from(kLeftArmBone),   from(kRightForeArmBone),
                              from(kLeftForeArmBone), from(kRightHandBone), from(kLeftHandBone)};
    Gear::trace(Gear::Channel::Coop,
                "coop body arms points=%.3f,%.3f,%.3f look=%.3f,%.3f,%.3f shoulders=%.3f,%.3f,%.3f,%.3f,%.3f,%.3f "
                "elbows=%.3f,%.3f,%.3f,%.3f,%.3f,%.3f hands=%.3f,%.3f,%.3f,%.3f,%.3f,%.3f facing=%.3f,%.3f,%.3f chest=%.3f,%.3f,%.3f\n",
                double(points.x), double(points.y), double(points.z), double(look.x), double(look.y), double(look.z),
                double(at[0].x), double(at[0].y), double(at[0].z), double(at[1].x), double(at[1].y), double(at[1].z),
                double(at[2].x), double(at[2].y), double(at[2].z), double(at[3].x), double(at[3].y), double(at[3].z),
                double(at[4].x), double(at[4].y), double(at[4].z), double(at[5].x), double(at[5].y), double(at[5].z),
                double(facing.x), double(facing.y), double(facing.z), double(chest.x), double(chest.y), double(chest.z));
}

bool PlayableActor::remoteKitSlotMerge(i32 kind, i32 action) {
    // One action of a survivor puppet's kit (its fixed part's: 1 the first person's, 2 the third person's) into this body's kit
    HumanPuppet* body = puppet();
    OBJ* fixedPart = puppetFixedPart(kind);
    MDF* source = fixedPart ? g_AIFunctionTable->OBJ_MDFGet(fixedPart, kActionKitComponent, 0) : nullptr;
    MDF* kit = body ? body->actions().kit() : nullptr;
    if (!source || !kit) return false;
    g_AIFunctionTable->ACT_KitMerge(kit, source, kKitMergeEverySlot, action, action);
    return true;
}

void PlayableActor::remoteClipRestore() {
    // The body's own clip put back where a grab's or a finishing blow's first-person one was merged (the third person's kit's, if it
    // has one there; a weapon's action is left to the weapon's kit when one has been merged since)
    if (remoteClipSwapped_ == -1) return;
    if (remoteClipSwapped_ == 311 || remoteClipSwapped_ == 312)
        remoteKitSlotMerge(kThirdPersonPuppetKind, remoteClipSwapped_ == 311 ? 314 : 313);
    const bool weaponAction = remoteClipSwapped_ >= kWeaponActionsFirst && remoteClipSwapped_ <= kWeaponActionsLast;
    if (!(weaponAction && remoteWeaponType_ > 0)) remoteKitSlotMerge(kThirdPersonPuppetKind, remoteClipSwapped_);
    remoteClipSwapped_ = -1;
}

void PlayableActor::remoteWholeClipTrace(const char* what) const {
    // For the checks: the feet and the head over the body's place while it plays a whole-body clip (coop.md 12.72), the last frame's pose
    const HumanPuppet* body = puppet();
    if (!body || !body->skeleton()) return;
    const Gear::Vec3 at = object->posGet();
    Gear::Vec3 left{}, right{}, head{};
    g_AIFunctionTable->SKL_GlobalTranslationGet(body->skeleton(), kLeftFootBone, &left);
    g_AIFunctionTable->SKL_GlobalTranslationGet(body->skeleton(), kRightFootBone, &right);
    g_AIFunctionTable->SKL_GlobalTranslationGet(body->skeleton(), kHeadBone, &head);
    Gear::trace(Gear::Channel::Coop, "coop body %s action=%d feet=%.2f,%.2f head=%.2f\n", what,
                body->actions().action(), double(left.z - at.z), double(right.z - at.z), double(head.z - at.z));
}

void PlayableActor::remoteBodyBonesTrace() const {
    // For the checks and a bug report: where the body's head, neck and hands are, in metres from its feet (docs/after-finishing/coop.md
    // 12.8): a head about 1.6 above the feet and hands within an arm's length of the body are a body standing as a survivor does
    const HumanPuppet* body = puppet();
    if (!body || !body->skeleton()) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const Gear::Vec3 feet = object->posGet();
    auto from = [&](u32 bone) {
        Gear::Vec3 at{};
        ai.SKL_GlobalTranslationGet(body->skeleton(), bone, &at);
        return Gear::Vec3{at.x - feet.x, at.y - feet.y, at.z - feet.z};
    };

    const Gear::Vec3 head = from(kHeadBone);
    const Gear::Vec3 neck = from(kNeckBone);
    const Gear::Vec3 right = from(kRightHandBone);
    const Gear::Vec3 left = from(kLeftHandBone);
    Gear::trace(Gear::Channel::Coop, "coop body action=%d kit=%d has=%d playing=%d\n", body->actions().action(),
                body->actions().kitAction(), body->hasAction(kActionStand, false) ? 1 : 0,
                body->actions().notPlaying(body->actions().action()) ? 0 : 1);
    if (weaponInUse_ && weaponInUse_->puppet() && remoteWeaponType_ > 0) {
        // The weapon's own object (hung on the right hand's bone) against that hand, in metres from the feet
        const Gear::Vec3 held = weaponInUse_->puppet()->object->posGet();
        const Gear::Vec3 points = weaponInUse_->puppet()->object->sightGet();  // (the weapon's object's sight)
        Gear::Vec3 hand{};
        ai.SKL_GlobalTranslationGet(body->skeleton(), kRightHandBone, &hand);
        Gear::trace(Gear::Channel::Coop,
                    "coop body weapon type=%d action=%d aiming=%d hand=%.2f,%.2f,%.2f held=%.2f,%.2f,%.2f depth=%d%d "
                    "points=%.2f,%.2f,%.2f look=%.2f,%.2f,%.2f\n",
                    remoteWeaponType_, body->actions().action(), remoteAimingNow_ ? 1 : 0, double(hand.x - feet.x),
                    double(hand.y - feet.y), double(hand.z - feet.z), double(held.x - feet.x), double(held.y - feet.y),
                    double(held.z - feet.z), weaponInUse_->hasDepthRange() ? 1 : 0, body->hasDepthRange() ? 1 : 0,
                    double(points.x), double(points.y), double(points.z), double(body->target().look.x),
                    double(body->target().look.y), double(body->target().look.z));
    }
    if (const auto* third = dynamic_cast<const HumanPuppetThird*>(puppet())) {
        // The face is the idle's while a weapon's clip is on the body: how far the clip moved it, and how far it is left from the idle
        Gear::trace(Gear::Channel::Coop, "coop body face clip=%.3f kept=%.4f\n", double(third->faceClipMoved()),
                    double(third->faceKept()));
    }
    if (flashLight_) {
        const Gear::Vec3 torch = flashLight_->posGet();
        const OBJ* halo = torchHalo();
        const OBJ* flare = torchFlare();
        Gear::trace(Gear::Channel::Coop, "coop body torch on=%d at=%.2f,%.2f,%.2f beam=%d lit=%d halo=%d flare=%d\n",
                    m_displayFlashLight ? 1 : 0, double(torch.x - feet.x), double(torch.y - feet.y),
                    double(torch.z - feet.z), flashLightHighBeam() ? 1 : 0, flashLightHighLit() ? 1 : 0, halo ? 1 : 0,
                    flare ? 1 : 0);
    }
    {
        const Gear::Vec3 facing = body->object->sightGet();
        const Gear::Vec3 looking = body->target().look;
        Gear::trace(Gear::Channel::Coop, "coop body facing=%.2f look=%.2f pitch=%.2f\n",
                    double(std::atan2(facing.y, facing.x)), double(std::atan2(looking.y, looking.x)),
                    double(std::asin(looking.z)));
    }
    {
        Gear::Vec3 leftLeg{}, rightLeg{}, headSight{}, spineSight{};
        ai.SKL_GlobalSightGet(body->skeleton(), kSpine2Bone, &spineSight);
        ai.SKL_GlobalSightGet(body->skeleton(), kLeftLegBone, &leftLeg);
        ai.SKL_GlobalSightGet(body->skeleton(), kRightLegBone, &rightLeg);
        ai.SKL_GlobalSightGet(body->skeleton(), kHeadBone, &headSight);
        Gear::trace(
            Gear::Channel::Coop,
            "coop body legs left=%.2f,%.2f,%.2f right=%.2f,%.2f,%.2f head=%.2f,%.2f,%.2f spine=%.2f,%.2f,%.2f\n",
            double(leftLeg.x), double(leftLeg.y), double(leftLeg.z), double(rightLeg.x), double(rightLeg.y),
            double(rightLeg.z), double(headSight.x), double(headSight.y), double(headSight.z), double(spineSight.x),
            double(spineSight.y), double(spineSight.z));
    }
    Gear::trace(Gear::Channel::Coop,
                "coop body bones head=%.2f,%.2f,%.2f neck=%.2f,%.2f,%.2f right=%.2f,%.2f,%.2f left=%.2f,%.2f,%.2f\n",
                double(head.x), double(head.y), double(head.z), double(neck.x), double(neck.y), double(neck.z),
                double(right.x), double(right.y), double(right.z), double(left.x), double(left.y), double(left.z));
}

}  // namespace Rabbids
