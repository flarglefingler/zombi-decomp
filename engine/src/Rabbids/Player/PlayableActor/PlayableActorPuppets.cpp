#include "Rabbids/Camera/BaseCameras.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Effects/WeatherManager.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Puppet/SoftCol.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Managers/GameMaterialManagers.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Bunnies/InterestManager.h"
#include "Rabbids/Reflection/Reflection.h"

// PlayableActorPuppets (source): the survivor's puppets and the rest of what a PlayableActor does each frame about
// itself, as members of rabbids::PlayableActor. The file has no class of its own, so no slot id. It holds:
//   - the puppets: which of the survivor's puppets is the actor's, the first person's or the third person's, how they
//     are made and swapped (SetupPuppets, 0x100E47B0), the backpack shown on them (docs/player.md, The survivor's
//     puppets, The swap);
//   - the landing: the air time and the landing's shake and sound, and the fall's reference height (docs/player.md,
//     Other movement sounds);
//   - the reset: the actor's state set to what a fresh one holds (docs/player.md, Reset);
//   - the stimuli for the zombies: its smell, its nemesis smell and its noise (docs/gameplay/zombies.md 5.8).
// Each part keeps its own comments, addresses and markers. The file is built with -ffp-contract=off as a whole (the
// old landing and stimuli parts needed it, the puppets and the reset did not; the unit compiles equal to all four).
// Was: playable_actor_puppets.cpp, playable_actor_landing.cpp, playable_actor_reset.cpp, playable_actor_stimuli.cpp

namespace Rabbids {

// The playable actor's puppets (SetupPuppets, 0x100E47B0, from the init 0x100E2BD0 and every frame
// from vt+0x50 0x100DB2E0): which of the survivor's puppets is the actor's (+0xBC), the first
// person's or the third person's, by how the views manager's views see the game player's camera,
// the other one linked as its other puppet when a view needs it, each made once and kept in the
// actor's m_PuppetsContext. docs/player.md, The survivor's puppets, The swap.
namespace {

// The puppets' kinds (Puppet::kind), which are also the bits ViewportManager::cameraKinds answers with
constexpr i32 kKindFirstPerson = 1;
constexpr i32 kKindThirdPerson = 2;

constexpr i32 kAnyScreen = 4;        // 0x100DF330's screen argument for "the first camera there is"
constexpr u32 kFourViewsMask = 0xF;  // the views' bits that matter (the viewport's low four)

// The outfit's blood channels the headshots fill (Shape_Manager channels; 0x100E47B0)
constexpr i32 kBloodChannelFirst = 0xE;   // the arms' and weapons' Blood Light layer (group 14)
constexpr i32 kBloodChannelSecond = 0xF;  // [I] the second blood group (15), read the same way
constexpr i32 kBloodValueParam = 0x1E;    // the float parameter whose value says the channel is in use
constexpr i32 kBloodClockParam = 0x1C;    // 0x1027B490: the layer's clock (a float parameter)
constexpr u32 kAllRegions = 0x7F;         // the regions argument of Shape_Manager::channelSet, every region

// The weather's channels, put on a newly set-up puppet (0x100E47B0)
constexpr i32 kWeatherChannelFirst = 1;
constexpr i32 kWeatherChannelSecond = 2;

// 0x100E12F0: the views the puppet change sets (vt+0xA0), out of the ones its mask names
constexpr u32 kViewsOfThePuppet = 0x10000;
constexpr u32 kViewsOfThePuppetMask = 0x30000;

constexpr i32 kCustomBitPuppet = 2;  // the custom bit 2 of an object, set on the actor's puppet (0x100E12F0)

// The backpack (0x100E35F0)
constexpr u32 kBackpackPart = 8;                // the outfit's body part of the worn backpack
constexpr i64 kVisualClass = 3;                 // the object's visual modifier (class 3)
constexpr i64 kMatAnimLevelParam = 0x10000001;  // [I] the material animation's level parameter of the search prop

// 0x10012C60 / 0x10012C80 on a puppet's soft collision (vt+0xE0): its zone's apply
bool softColOn(HumanPuppet* puppet) {
    const sharedLib::SoftCol* softCollision = puppet ? puppet->softColGet() : nullptr;
    return softCollision && softCollision->applied();
}

void softColSet(HumanPuppet* puppet, bool on) {
    sharedLib::SoftCol* softCollision = puppet ? puppet->softColGet() : nullptr;
    if (softCollision) softCollision->applySet(on);
}

}  // namespace

OBJ* PlayableActor::puppetContextObject(int i) const {
    if (i < 0 || i > 1 || !puppetsContext_[i]) return nullptr;
    return g_AIFunctionTable->OBJ_IsDuplicated(puppetsContext_[i]) != 0 ? puppetsContext_[i] : nullptr;
}

OBJ* PlayableActor::puppetFixedPart(i32 kind) {
    // vt+0x208 (0x100DF670)
    const CharactersCyclingManager* characters = CharactersCyclingManager::instance();
    if (!characters) return nullptr;

    const u32 key = kind == kKindThirdPerson ? characters->playerPuppetFixedPartThird()   // +0x88
                                             : characters->playerPuppetFixedPartFirst();  // +0x90
    OBJ* fixedPart = key ? g_ai_EngineInterface->objectGet(key) : nullptr;

    if (!fixedPart) return nullptr;

    // [I, T292] The DLL hands out the loaded object, whose action kit component has run its
    // init (its table holds the kit's actions, 0x75B9C0). The engine's model has not (T42 (1)), and
    // giving every model that table changes what the animals' own ACT_KitMerge (0x10182930, from the
    // model 0x5AD05AD0) does at load. A copy of the fixed part enters the world, so its table is
    // the kit's, as the object's would be; made once and found again through its reference.
    OBJRef*& reference = fixedPartCopy_[kind == kKindThirdPerson ? 1 : 0];
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* copy = reference ? ai.SCR_ObjRefResolve(reference) : nullptr;
    if (!copy) {
        copy = ai.OBJ_Duplicate(fixedPart);
        reference = copy ? ai.OBJ_ObjRefGet(copy) : nullptr;
    }

    return copy;
}

CAM_BaseCamera* PlayableActor::gamePlayerCamera(i32 screen) const {
    // 0x100DF330: the game player's (+0x328) camera slots (+0x38, +0x3C), the first there is of the
    // screen (4: any, else its m_DisplayTarget). Without one, the game manager's HUD's current
    // crosshair (+0x30 + +0xC × 4) is put at the screen's centre (vt+0x04 with 0.5, 0.5)
    if (!player_) return nullptr;

    for (CAM_BaseCamera* camera : player_->cameras)
        if (camera && (screen == kAnyScreen || camera->displayTarget == screen)) return camera;

    if (const GameManager* gameManager = GameManager::instance())
        if (Hud* hud = gameManager->hud())
            if (Crosshair* crosshair = hud->crosshair()) crosshair->positionSet(0.5f, 0.5f);

    return nullptr;
}

HumanPuppet* PlayableActor::puppetOfContext(i32 kind, bool* made) {
    // 0x100E47B0's part: the actor's m_PuppetsContext puppet of the kind (+0x924 first person, +0x92C
    // third person) while it's a copy; else one made: the template (the players list's 0x102DB3C0
    // with the game player's +0x3D0, the kind and the spawn data +0xFB4) copied with the characters
    // manager's fixed part of the kind (0x102BC930) and kept in its place (0x1000B810)
    // The context slot of the kind: 0 for the first person, 1 for the third, 2 for neither. (A nested ternary on
    // purpose: an if chain compiles to other instructions.)
    const size_t slot = (kind & kKindFirstPerson) ? 0 : (kind & kKindThirdPerson) ? 1 : 2;
    if (slot > 1) return nullptr;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ*& contextObject = puppetsContext_[slot];
    if (!contextObject || ai.OBJ_IsDuplicated(contextObject) == 0) {
        PlayerManager* playerManager = PlayerManager::instance();
        CharactersCyclingManager* cycling = CharactersCyclingManager::instance();
        OBJ* templateObject =
            playerManager ? playerManager->puppetTemplate(kind, survivorFamily_, survivorOutfit_) : nullptr;
        OBJ* madeObject = templateObject && cycling ? cycling->puppetMake(templateObject, kind) : nullptr;

        if (!madeObject) return nullptr;

        contextObject = madeObject;
        if (made) *made = true;
    }

    return instanceOf<HumanPuppet>(contextObject);  // 0x10140E70
}

void PlayableActor::setupPuppets() {
    // 0x100E47B0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The first call (+0x100C): the player manager's chosen DNA (+0x1058) copied into the actor's
    // (+0xFB4, 0x1026DED0), kept for the actor's life, through its death's late puppets
    if (!survivorAppearanceBound_) {
        survivorAppearanceBound_ = true;
        if (PlayerManager* playerManager = PlayerManager::instance())
            survivorLook_ = playerManager->survivorSpawnData();
    }

    CAM_BaseCamera* camera = gamePlayerCamera(kAnyScreen);  // 0x100DF330(4)
    u32 viewKinds = kKindThirdPerson;
    u32 viewMask = kFourViewsMask;

    if (camera)
        if (ViewportManager* views = ViewportManager::instance()) {
            viewKinds = views->cameraKinds(camera);  // 0x102DF700
            viewMask = views->cameraViews(camera);   // 0x102DF620
        }

    HumanPuppet* oldMain = puppet();
    const i32 wantedKind = (viewKinds & kKindFirstPerson) ? kKindFirstPerson : kKindThirdPerson;
    bool created = false;
    bool changed = false;
    bool softHanded = false;
    bool softOn = true;
    bool bloodFound = false;
    i32 bloodChannel = 0;

    // The actor's puppet of the kind the views want
    if (!oldMain || wantedKind != oldMain->kind()) {
        if (oldMain) oldMain->controlSet(false, false);  // vt+0x84(0, 0)

        if (HumanPuppet* newMain = puppetOfContext(wantedKind, &created)) {
            puppetSet(newMain);  // 0x1025C780 (vt+0xC8 with the old one)
            newMain->kindSet(wantedKind);
            newMain->otherSet(nullptr);  // vt+0x9C(0)

            // Its outfit's blood channels (0xE, 0xF, the headshots': Shape_Manager 0x1027AB70 with
            // 0x1E): the one with a value (its 0x1C read too) switched on by the set-up below
            if (Shape_Manager* shapes = instanceOf<Shape_Manager>(newMain->object)) {  // vt+0x94(0)'s, 0x100717C0
                const f32 firstValue = shapes->channelFloatGet(kBloodChannelFirst, kBloodValueParam);
                const f32 secondValue = shapes->channelFloatGet(kBloodChannelSecond, kBloodValueParam);
                if (0.0f < firstValue || 0.0f < secondValue) {
                    bloodFound = true;
                    shapes->channelFloatGet(firstValue <= 0.0f ? kBloodChannelSecond : kBloodChannelFirst,
                                            kBloodClockParam);
                }

                bloodChannel = 0.0f < firstValue ? kBloodChannelFirst : 0;
                if (0.0f < secondValue) bloodChannel = kBloodChannelSecond;
            }

            // The old puppet's soft collision handed over (0x10012C60, then off, 0x10012C80(0))
            if (oldMain && oldMain->softColGet()) {
                softOn = softColOn(oldMain);
                softColSet(oldMain, false);
                softHanded = true;
            }

            changed = true;
            newMain->object->controlRenderSet(true);  // vt+0x74(1)
        }
    }

    // The other puppet: the kind a view needs besides the actor's
    HumanPuppet* mainPuppet = puppet();
    if (!mainPuppet) return;

    HumanPuppet* otherPuppet = mainPuppet->other();  // vt+0x98
    const u32 neededOtherKind = ~u32(wantedKind) & viewKinds;
    bool needsSetUp = changed;

    if (neededOtherKind == 0) {
        if (otherPuppet) {
            otherPuppet->controlSet(false, false);
            mainPuppet->otherSet(nullptr);
            if (oldMain && oldMain->softColGet()) {
                softOn = softColOn(oldMain);
                softColSet(oldMain, false);
            }

            needsSetUp = true;
        }
    } else if (!otherPuppet || u32(otherPuppet->kind()) != neededOtherKind) {
        mainPuppet->otherSet(nullptr);

        bool otherMade = false;
        if (HumanPuppet* newOther = puppetOfContext(i32(neededOtherKind), &otherMade)) {
            newOther->kindSet(i32(neededOtherKind));
            mainPuppet->otherSet(newOther);
            if (oldMain && oldMain->softColGet() && !softHanded) {
                softOn = softColOn(oldMain);
                softColSet(oldMain, false);
            }

            needsSetUp = true;
        }
    }

    if (!needsSetUp || !camera) return;

    // The set-up after a change
    mainPuppet->setActor(this);  // 0x10274B00

    // vt+0x84(1, 1) ([I] the versus modes' second argument, the game flags' +0xF4, T18)
    mainPuppet->controlSet(true, true);
    softColSet(mainPuppet, softOn);  // vt+0xE0, 0x10012C80
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(mainPuppet->object)) {
        // 0x100E47B0 calls 0x10278FD0 only for a newly made puppet (+0xF0, which the
        // material-channel init clears, 0x10278D90, isn't a guard: no TBL_SetShape again on every
        // backpack or death-camera switch)
        if (created) {
            // The spawn data into the outfit (0x1026D7E0, 0x1026E7C0, 0x1027B0D0(…, 0): the save's
            // DNA's, its shape, head, skin and outfit materials) and the set-up (0x10278FD0 with the
            // old puppet's object, the kind 1 or 2, the game flags' bit 6 [I] 0), its picks back into
            // the actor's (0x1027B930)
            shapes->spawnDataSet(survivorLook_);
            shapes->puppetSetup(oldMain ? oldMain->object : nullptr, mainPuppet->object,
                                mainPuppet->kind() == kKindThirdPerson ? kKindThirdPerson : kKindFirstPerson, false);

            // 0x1027B930(+0xFB4): the set-up's picks (a third person's skin set and colour when the
            // DNA had none) back into the actor's DNA, which the next puppet's set-up reads
            survivorLook_ = shapes->spawnDataGet();
        }

        backpackShow();  // 0x100E35F0
        if (bloodFound) {
            shapes->channelSet(bloodChannel, true, kAllRegions);
            shapes->channelFloatSet(bloodChannel, kBloodClockParam, 0.0f);
            bloodOn_ = false;  // +0xF88 (0x100E47B0): the headshot blood's update reads the channel again
        }

        // 0x100E47B0: the current weather state selects channel 1 or 2 on the
        // newly set-up puppet. The manager's 0x102BAB30 updates an existing one.
        shapes->channelSet(kWeatherChannelFirst, false, kAllRegions);
        shapes->channelSet(kWeatherChannelSecond, false, kAllRegions);
        if (const WeatherManager* weather = WeatherManager::instance(); weather && weather->state())
            shapes->channelSet(weather->state(), true, kAllRegions);
    }

    puppetChanged(oldMain);  // vt+0xC8

    // The views: the camera's (its first-person views), or, for a third-person camera or puppet,
    // the old puppet's (vt+0x154 & 0xF)
    if ((camera->context() != 0 || mainPuppet->kind() != kKindFirstPerson) && oldMain)
        viewMask = oldMain->viewportMask() & kFourViewsMask;

    viewportSet(viewMask, kFourViewsMask);  // vt+0xA0
    puppetPlace(false, false, true);        // vt+0xB0(0, 0, 1)
    if (Weapon_Entity* weapon = weaponInHand()) {  // vt+0x1D4
        weapon->puppetsSetup();  // 0x10059200
        weapon->viewportSet(viewMask, kFourViewsMask);  // vt+0xA0
        mainPuppet->weaponSet(weaponInUse_);  // vt+0x188(+0xDE0)
    }

    if (mainPuppet != oldMain && oldMain) mainPuppet->stateFrom(*oldMain);  // vt+0xA0
    if (mainPuppet->kind() == kKindFirstPerson && weaponInUse_)
        mainPuppet->depthRangeSet(true, false);  // vt+0x14C(1, 0)

    // 0x100E1EF0(+0xF89): the weather's state on the weapon puppet the new main puppet holds
    weatherWeaponApply(weatherWeaponOn_);
    (void)ai;
}

void PlayableActor::puppetChanged(Puppet* old) {
    // vt+0xC8 (0x100E12F0): the old puppet's custom bit 2 cleared, the new one's set; Actor's
    // 0x10255460 (Callback_Paf on the new puppet, then Entity's 0x1025C2D0); the views 0x10000 of
    // 0x30000 (vt+0xA0)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (old) ai.OBJ_CustomBitsSet(old->object, 0, kCustomBitPuppet);
    if (puppet_) ai.OBJ_CustomBitsSet(puppet_->object, kCustomBitPuppet, 0);

    Actor::puppetChanged(old);
    viewportSet(kViewsOfThePuppet, kViewsOfThePuppetMask);
}

void PlayableActor::backpackShow() {
    // 0x100E35F0: update both the outfit's worn backpack and the puppet's separate search prop.
    HumanPuppet* humanPuppet = puppet();
    if (!humanPuppet) return;

    const DRCManager* drcManager = DRCManager::instance();
    const APPQuestItems* questItems = drcManager ? drcManager->questItems() : nullptr;
    const i32 size = questItems ? questItems->backpack() : -1;

    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(humanPuppet->object)) {
        shapes->partsShow(kBackpackPart, size >= 0 && remoteBagLink_ == -1 && !remoteSearchBag_);
        if (size >= 0) shapes->partMaterialLevelSet(kBackpackPart, 0, size);
    }

    if (size < 0) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* bag = humanPuppet->backpackObject();
    MDF* visual = bag ? ai.OBJ_MDFGet(bag, kVisualClass, 0) : nullptr;
    const i64 animation = visual ? ai.MATANIM_CreateInstanceAnim(visual, 0) : 0;

    if (animation) {
        ai.MATANIM_SetInt(animation, -1, kMatAnimLevelParam, 0);
        ai.MATANIM_SetInt(animation, size, kMatAnimLevelParam, 1);
    }
}

// rabbids::PlayableActor's landing (the part of vt+0x48, 0x100DB340, that times the air and plays
// the landing) and the fall's reference height its base keeps (rabbids::Entity 0x10253210):
// docs/player.md, Other movement sounds.
namespace {

constexpr Gear::Vec3 kDown{-0.0f, -0.0f, -1.0f};  // DAT_1035C0E8 with its signs flipped
constexpr i32 kMaterialSwitch = 4;                // the Material switch variable
constexpr i32 kLandingShake = 0xC;                // 0x100DB575: the camera kit's landing action
constexpr i32 kLandingShakeChannel = 2;
constexpr f32 kShakeActionDuration = -2.0f;  // 0x100E31B0: the action's own length

constexpr f32 kLandingMinAirTime = 0.25f;  // 0x100DB340: the air time over which a landing is felt (seconds)
constexpr f32 kMaxAirTime = 3600.0f;       // 0x100DB340: the air time counts up to this (seconds)
constexpr i32 kFallHeightParam = 0xA0;     // 0x100DB340: sound global 10, the fall's height
constexpr i32 kLandingSound = 5;           // the effects kit's item 5 (Land_SWITCH), played on the surface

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
    i32 surfaceMaterial = -1;

    // 0x100DB340: before the ground transition, the actor's current position updates the
    // engine's applied-sector list (ABI 1788, 0x6C9820 -> 0x602340).
    const Gear::Vec3 actorPos = object->posGet();
    applySectorCount_ = u32(g_AIFunctionTable->ViD_SectoUpdateApply(&actorPos, i64(kApplySectorCapacity), 0,
                                                                    applySectors_.data(), applySectorCount_));
    if (onGround == inAir_) {
        if (!onGround) {
            inAir_ = true;
            airTime_ = 0;
        } else {
            OBJ* hitObject = nullptr;
            const Gear::Vec3 pos = object->posGet();
            const GMatManager* gmat = GMatManager::instance();

            surfaceMaterial = gmat ? i32(gmat->groundRay(pos, kDown, first->object, &hitObject, nullptr)) : 0;
            if (inAir_ && kLandingMinAirTime < airTime_) {
                if (landingReactions_) {
                    shakeAdd(kLandingShake, kLandingShakeChannel, kShakeActionDuration, false);  // 0x100E31B0

                    f32 fallHeight = fallReference_ - object->posGet().z;
                    if (fallHeight < 0.0f) fallHeight = 0.0f;

                    g_AIFunctionTable->SND_InstanceParamSet(-1, kFallHeightParam, fallHeight);

                    SoundInstanceList instances{{0}, 0};  // 0x1000D3F0
                    playSound(kLandingSound, instances, kMaterialSwitch, surfaceMaterial, 0);  // vt+0x98
                }

                landingReactions_ = true;
            }

            inAir_ = false;
            airTime_ = 0;
        }
    } else {
        f32 newAirTime = airTime_ + dt;
        if (kMaxAirTime - newAirTime < 0.0f) newAirTime = kMaxAirTime;

        airTime_ = newAirTime;
    }

    landingMaterial_ = surfaceMaterial;  // +0xC5C
}

// rabbids::PlayableActor's reset (vt+0x10, 0x100E7C70) and the weapon state it clears through
// vt+0x218 (0x100E66E0): the actor's state set to what a fresh one holds. The engine calls it at
// the modifier's init and at every WOR_Reinit (AiNative/AiNativeModifier.cpp). Also the frame a corpse's loot
// action keeps (0x100F6900) and puts the actor back at (0x100DB340's end, 0x100E0770).
// docs/player.md, Reset.
namespace {

constexpr i64 kDynClass = 0x15;                   // the object's DYN modifier (class 21)
constexpr i32 kDynIterationsRanOut = 0x10000000;  // DYN_FlagsGet: the last apply ran out of iterations

}  // namespace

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
    // The kinds 1..7 name the low 1..7 bits, 8 names all but the lowest, any other all of them.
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
    if (yawMask_ == kSerializerMaskAll) yawMask_ = serializerMask(yawKind_);
    yaw_ = yaw;

    if (pitchMask_ == kSerializerMaskAll) pitchMask_ = serializerMask(pitchKind_);
    pitch_ = pitch;
}

void PlayableActor::reset() {
    // 0x100E7C70. (The byte before +0x864, +0x860, is the "unset" mark of the DLL's lazily made vector, 0xFF until
    // the first reset makes it from the mask 0x1009FB80 answers: not kept, nothing reads it but this function.
    // +0x880 and +0x894 are written behind their serializers, whose masks the write makes: lookSet)
    moveVelocity_ = {};  // +0x864
    if (pitchMask_ == kSerializerMaskAll) pitchMask_ = serializerMask(pitchKind_);  // +0x890
    pitch_ = 0;                                                                     // +0x894
    if (yawMask_ == kSerializerMaskAll) yawMask_ = serializerMask(yawKind_);        // +0x87C
    yaw_ = 0;                                                                       // +0x880
    weaponsReset();                                                                 // vt+0x218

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
    waterScreenTime_ = 0;      // +0xF7C
    waterScreenFx_ = nullptr;  // +0xF78
    spitScreenFx_ = nullptr;   // +0xF74
    grabber_ = nullptr;        // +0xE50
    puncher_ = nullptr;        // +0xE54

    // +0xE4E (a byte, 1) and +0xE4F: the DLL's constructor sets the word the same; nothing reads +0xE4E
    held_ = false;                     // +0xE4F
    grabLevel_ = 0;                    // +0xE5C
    interactionsAllowed_ = true;       // +0xF60
    survivorAppearanceBound_ = false;  // +0x100C: the DNA copied again at the next SetupPuppets

    // +0xCC8..+0xCD4 (0, -1, 0, -1): the DLL's constructor sets the same and no code reads them.
    // The torch
    flashLight_ = nullptr;  // +0xE68 (the reference let go; 0x100E72C0 makes the torch)
    flashLightRef_ = nullptr;
    for (MDF*& highLight : highLights_) highLight = nullptr;  // +0xE88..+0xE90
    lowLights_[0] = nullptr;  // +0xE94 (the other two stay: the DLL clears four words)
    highBeam_ = false;  // +0xEA0
    togglePending_ = false;  // +0xEA1
    curveTime_ = 0;  // +0xEBC
    battery_ = kBatteryFull;  // +0xEC0
    timeSinceOff_ = m_flashLight_BatterieTimeout;  // +0xEC8 = +0xA6C m_flashLight_BatterieTimeout
    blinkTime_ = 0;  // +0xEC4
    for (f32& base : highBase_) base = 0;  // +0xE70..+0xE78
    fadeIn_ = false;  // +0xEAD
    fadeOut_ = false;  // +0xEAE
    drainWhileOff_ = false;  // +0xECD
    overrideMatrix_ = false;  // +0xECE
    jammerMode_ = -1;     // +0xEB8
    cinematicMode_ = -1;  // +0xEB4
    blinkMode_ = -1;      // +0xEB0
    savedMatrix_ = Gear::Mat4::identity();  // +0xED0

    // The ammunition gauge
    ammoRatio_ = -1.0f;  // +0xE00
    ammoLow_ = false;  // +0xE08
    ammoGamePad_ = false;  // +0xE09
    weaponReEquipped_ = false;  // +0xE0A
    // +0x102C (the versus modes' marks, a list count) and +0xF94 (the versus target): not kept

    // The landing and the stamina
    // +0xCA1 (the death flag the game flow's +0xF4 off sets, 0x100DD790): not kept
    inAir_ = false;  // +0xC68
    airTime_ = 0;  // +0xC6C
    landingReactions_ = true;  // +0xC70
    staminaLow_ = false;  // +0xC30
    stamina_ = 1.0f;  // +0xC34
    wallBumped_ = false;  // +0xC50
    if (puppet_) soundListStop(breath_);
    breath_.item = -1;  // +0xC48
    staminaRumbleQueued_ = false;  // +0xC51
    refillDelay_ = 0;  // +0xC54

    // +0xC58 = 1 (the stamina 0x100E09F0 left: written there, read nowhere here)
    aiming_ = false;  // +0xCAD

    // +0xDED: a byte cleared (no reader in the DLL's player code)
    if (puppet_) soundListStop(anxiousSounds_);
    anxiousSounds_.item = -1;  // +0xCC0
    anxious_ = false;  // +0xCC4
    forcedMove_.reset();  // +0x1010

    // 0x10256AC0: the Actor's reset (and the Entity's, 0x1025CE00, which it calls)
    Entity::reset();
    actorReset();

    // The sound helper on the AI manager's +0x64 object (+0xCE8, 0x10039B30 / 0x10039B10): the
    // actor's own, which nothing here plays through.
    ladderMove_ = {};  // +0xC74
    ladderLook_ = {};  // +0xC80
    interactionFrame_ = Gear::Mat4::identity();  // +0xBC8
    interactionFrameFrames_ = 0;  // +0xC08

    // +0xE2C..+0xE38: the versus scoreboard's four counters (0x100E1160), not kept
    currentTemplate_ = nullptr;  // +0xE40
    currentTemplateLife_.reset();
    interaction_.release();  // +0xE44: out of its record's holders, the null record's instead
    bloodOn_ = false;  // +0xF88
    weatherWeaponOn_ = false;  // +0xF89
    bloodChannel_ = 0;  // +0xF90
    weatherWeaponState_ = 0;  // +0xF8C
    bloodCount_ = 0;  // +0xF84
    for (SpoolableAction& spoolable : m_SpoolableActions) spoolable.timer = 0;  // +0xB80, +0xB88, +0xB90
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
    MDF* dyn = ai.OBJ_MDFGet(first->object, kDynClass, 0);
    if (!dyn || !(ai.DYN_FlagsGet(dyn) & kDynIterationsRanOut)) return;

    // The frame's rows are the matrix's elements 12..14 (position), 4..6 (sight) and 8..10 (up)
    const f32* frame = interactionFrame_.m;
    placeAt({frame[12], frame[13], frame[14]}, {frame[4], frame[5], frame[6]}, {frame[8], frame[9], frame[10]}, false,
            false, false, true);
    interactionFrameFrames_ = 0;
}

// rabbids::PlayableActor's stimuli for the zombies (docs/gameplay/zombies.md 5.8): its smell, its
// nemesis smell and its noise, following it, and the noise's radius each frame.
namespace {

// The stimuli's types (the capability bits they reach, InterestManager::Stimulus::type) and priorities (0x100E1020)
constexpr u32 kSmellStimulus = 1;
constexpr u32 kNemesisSmellStimulus = 0x10000;
constexpr u32 kNoiseStimulus = 0x10;
constexpr i32 kSmellPriority = 2;
constexpr i32 kNemesisSmellPriority = 4;
constexpr i32 kNoisePriority = 2;

constexpr i32 kGaitRun = 1;                  // 0x100DC590: the puppet's gait while running
constexpr f32 kNoisePathRadiusRatio = 0.3f;  // 0x100DC590: the noise's path radius is this part of its radius
constexpr f32 kNoiseRadiusDivisor = 5.0f;    // 0x10296360: the radii ease a fifth of the way a frame

}  // namespace

void PlayableActor::stimuliLoad(const reflx::View& actor) {
    // The reflected fields (0x100E88A0's +0x8C8 .. +0x8D4)
    Tuning tuning(actor, kClassName);
    m_Stimuli_SmellDistance = tuning.readFloat("m_Stimuli_SmellDistance");
    m_Stimuli_SmellNemesisDistance = tuning.readFloat("m_Stimuli_SmellNemesisDistance");
    m_Stimuli_AudioDistanceOnRun = tuning.readFloat("m_Stimuli_AudioDistanceOnRun");
    m_Stimuli_EnemyAttackFeedbackDistance =
        tuning.readFloat("m_Stimuli_EnemyAttackFeedbackDistance");  // the anxious voice's
}

void PlayableActor::activated() {
    // vt+0xB8 (0x100E1020), when the actor becomes active (0x1025B980): its smell (type 1, radius
    // and path radius m_Stimuli_SmellDistance, priority 2), its nemesis smell (0x10000, priority 4)
    // and its noise (0x10, radii 0, priority 2; [I] the game flag bit 6 with mode 1 that skips it
    // is taken as clear), permanent and following it; then itself hooked as the world's event 7
    // "OnSectoReinit" (0x1000B220; its callback 0x100D91E0 -> 0x100E1660 clears the applied-sector count
    // +0xD9C so the next ViD_SectoUpdateApply re-applies: the host's sectorRefresh_ does that when the
    // sector table is replaced). First the Actor's (0x102553C0: its paf callback) and 0x10288AD0 (the
    // views' relayout, the player manager's)
    Actor::activated();

    InterestManager* interestManager = InterestManager::instance();
    if (!interestManager) return;

    const Gear::Vec3 position = object->posGet();
    interestManager->emit(position, -1.0f, m_Stimuli_SmellDistance, m_Stimuli_SmellDistance, kSmellPriority, true,
                          object, kSmellStimulus, nullptr);
    interestManager->emit(position, -1.0f, m_Stimuli_SmellNemesisDistance, m_Stimuli_SmellNemesisDistance,
                          kNemesisSmellPriority, true, object, kNemesisSmellStimulus, nullptr);
    interestManager->emit(position, -1.0f, 0.0f, 0.0f, kNoisePriority, true, object, kNoiseStimulus, nullptr);
}

void PlayableActor::noiseUpdate() {
    // 0x100DC590 (from vt+0x48, 0x100DB891): on the ground (vt+0xCC), running: m_Stimuli_AudioDistanceOnRun;
    // else the game material under the actor's audio stimulus by the speed (GMatManager
    // 0x102A8F70: the material is the ray down's, +0x2B8 by 0x10255B50, so only broken glass,
    // game material 20, makes a noise); the noise stimulus's radii eased to it and 0.3 of it
    // (0x10296360, a fifth of the way a frame)
    HumanPuppet* humanPuppet = puppet();
    if (!humanPuppet || !humanPuppet->onGround()) return;

    if (humanPuppet->gait() == kGaitRun)
        noise_ = m_Stimuli_AudioDistanceOnRun;
    else if (const GMatManager* gmat = GMatManager::instance())
        noise_ = gmat->audioStimulus(groundMaterial(), speed(), maxSpeed());
    else
        noise_ = 0.0f;

    if (InterestManager* interestManager = InterestManager::instance())
        interestManager->radiiDrive(object, kNoiseStimulus, noise_, noise_ * kNoisePathRadiusRatio,
                                    kNoiseRadiusDivisor);
}

OBJ* PlayableActor::flashLightObject() const { return flashLight_; }

OBJ* PlayableActor::torchHalo() const {
    // 0x1020B900: resolve the reference held at +0xF5C.
    return torchHalo_ ? g_AIFunctionTable->SCR_ObjRefResolve(torchHalo_) : nullptr;
}

OBJ* PlayableActor::torchFlare() const {
    // 0x1020B930: resolve the reference held at +0xF58.
    return torchFlare_ ? g_AIFunctionTable->SCR_ObjRefResolve(torchFlare_) : nullptr;
}

bool PlayableActor::flashLightHighLit() const {
    // 0x10180670: the high beam's spot (+0xE88) lit (MDF_Getf of its parameter 1 over 0), else the
    // torch on (+0x950)
    if (highLights_[0]) return 0.0f < g_AIFunctionTable->MDF_Getf(highLights_[0], 1, 0);
    return m_displayFlashLight;
}

}  // namespace Rabbids
