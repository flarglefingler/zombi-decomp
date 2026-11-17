#include "Rabbids/Camera/cam_base_camera.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudCrosshair.h"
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
#include "Rabbids/Managers/gmat_manager.h"
#include "Rabbids/Audio/sound_kit_player.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Bunnies/InterestManager.h"
#include "Rabbids/Reflection/Tuning.h"

// PlayableActorPuppets (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayableActorPuppets.cpp         (no class of its own)
//   PlayableActorPuppets.cpp         (no class of its own)
//   PlayableActorPuppets.cpp           (no class of its own)
//   PlayableActorPuppets.cpp         (no class of its own)

namespace Rabbids {

// The playable actor's puppets (SetupPuppets, 0x100E47B0, from the init 0x100E2BD0 and every frame
// from vt+0x50 0x100DB2E0): which of the survivor's puppets is the actor's (+0xBC), the first
// person's or the third person's, by how the views manager's views see the game player's camera,
// the other one linked as its other puppet when a view needs it, each made once and kept in the
// actor's m_PuppetsContext. docs/player.md, The survivor's puppets, The swap.
namespace {

// 0x10012C60 / 0x10012C80 on a puppet's soft collision (vt+0xE0): its zone's apply
bool softColOn(HumanPuppet* p) {
    const sharedLib::SoftCol* s = p ? p->softColGet() : nullptr;
    return s && s->applied();
}

void softColSet(HumanPuppet* p, bool on) {
    sharedLib::SoftCol* s = p ? p->softColGet() : nullptr;
    if (s) s->applySet(on);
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

    const u32 key = kind == 2 ? characters->playerPuppetFixedPartThird()   // +0x88
                              : characters->playerPuppetFixedPartFirst();  // +0x90
    OBJ* fixedPart = key ? g_ai_EngineInterface->objectGet(key) : nullptr;

    if (!fixedPart) return nullptr;

    // [I, T292] The DLL hands out the loaded object, whose action kit component has run its
    // init (its table holds the kit's actions, 0x75B9C0). The engine's model has not (T42 (1)), and
    // giving every model that table changes what the animals' own ACT_KitMerge (0x10182930, from the
    // model 0x5AD05AD0) does at load. A copy of the fixed part enters the world, so its table is
    // the kit's, as the object's would be; made once and found again through its reference.
    OBJRef*& reference = fixedPartCopy_[kind == 2 ? 1 : 0];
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
    for (CAM_BaseCamera* c : player_->cameras)
        if (c && (screen == 4 || c->displayTarget == screen)) return c;
    if (const GameManager* gm = GameManager::instance())
        if (Hud* hud = gm->hud())
            if (Crosshair* crosshair = hud->crosshair()) crosshair->positionSet(0.5f, 0.5f);

    return nullptr;
}

HumanPuppet* PlayableActor::puppetOfContext(i32 kind, bool* made) {
    // 0x100E47B0's part: the actor's m_PuppetsContext puppet of the kind (+0x924 first person, +0x92C
    // third person) while it's a copy; else one made: the template (the players list's 0x102DB3C0
    // with the game player's +0x3D0, the kind and the spawn data +0xFB4) copied with the characters
    // manager's fixed part of the kind (0x102BC930) and kept in its place (0x1000B810)
    const size_t i = (kind & 1) ? 0 : (kind & 2) ? 1 : 2;
    if (i > 1) return nullptr;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ*& o = puppetsContext_[i];
    if (!o || ai.OBJ_IsDuplicated(o) == 0) {
        PlayerManager* pm = PlayerManager::instance();
        CharactersCyclingManager* cycling = CharactersCyclingManager::instance();
        OBJ* tpl = pm ? pm->puppetTemplate(kind, survivorFamily_, survivorOutfit_) : nullptr;
        OBJ* made_ = tpl && cycling ? cycling->puppetMake(tpl, kind) : nullptr;

        if (!made_) return nullptr;
        o = made_;
        if (made) *made = true;
    }

    return instanceOf<HumanPuppet>(o);  // 0x10140E70
}

void PlayableActor::setupPuppets() {
    // 0x100E47B0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The first call (+0x100C): the player manager's chosen DNA (+0x1058) copied into the actor's
    // (+0xFB4, 0x1026DED0), kept for the actor's life, through its death's late puppets
    if (!survivorAppearanceBound_) {
        survivorAppearanceBound_ = true;
        if (PlayerManager* pm = PlayerManager::instance()) survivorLook_ = pm->survivorSpawnData();
    }

    CAM_BaseCamera* cam = gamePlayerCamera(4);  // 0x100DF330(4)
    u32 kinds = 2, mask = 0xF;
    if (cam)
        if (ViewportManager* views = ViewportManager::instance()) {
            kinds = views->cameraKinds(cam);  // 0x102DF700
            mask = views->cameraViews(cam);   // 0x102DF620
        }
    HumanPuppet* oldMain = puppet();
    const i32 want = (kinds & 1) ? 1 : 2;
    bool created = false, changed = false, softHanded = false, softOn = true;
    bool blood = false;
    i32 bloodChannel = 0;

    // The actor's puppet of the kind the views want
    if (!oldMain || want != oldMain->kind()) {
        if (oldMain) oldMain->controlSet(false, false);  // vt+0x84(0, 0)
        if (HumanPuppet* p = puppetOfContext(want, &created)) {
            puppetSet(p);  // 0x1025C780 (vt+0xC8 with the old one)
            p->kindSet(want);
            p->otherSet(nullptr);  // vt+0x9C(0)

            // Its outfit's blood channels (0xE, 0xF, the headshots': Shape_Manager 0x1027AB70 with
            // 0x1E): the one with a value (its 0x1C read too) switched on by the set-up below
            if (Shape_Manager* shapes = instanceOf<Shape_Manager>(p->object)) {  // vt+0x94(0)'s, 0x100717C0
                const f32 a = shapes->channelFloatGet(0xE, 0x1E);
                const f32 b = shapes->channelFloatGet(0xF, 0x1E);
                if (0.0f < a || 0.0f < b) {
                    blood = true;
                    shapes->channelFloatGet(a <= 0.0f ? 0xF : 0xE, 0x1C);
                }

                bloodChannel = 0.0f < a ? 0xE : 0;
                if (0.0f < b) bloodChannel = 0xF;
            }

            // The old puppet's soft collision handed over (0x10012C60, then off, 0x10012C80(0))
            if (oldMain && oldMain->softColGet()) {
                softOn = softColOn(oldMain);
                softColSet(oldMain, false);
                softHanded = true;
            }

            changed = true;
            p->object->controlRenderSet(true);  // vt+0x74(1)
        }
    }

    // The other puppet: the kind a view needs besides the actor's
    HumanPuppet* main = puppet();
    if (!main) return;
    HumanPuppet* other = main->other();  // vt+0x98
    const u32 needOther = ~u32(want) & kinds;
    bool setUp = changed;

    if (needOther == 0) {
        if (other) {
            other->controlSet(false, false);
            main->otherSet(nullptr);
            if (oldMain && oldMain->softColGet()) {
                softOn = softColOn(oldMain);
                softColSet(oldMain, false);
            }

            setUp = true;
        }
    } else if (!other || u32(other->kind()) != needOther) {
        main->otherSet(nullptr);
        bool otherMade = false;
        if (HumanPuppet* q = puppetOfContext(i32(needOther), &otherMade)) {
            q->kindSet(i32(needOther));
            main->otherSet(q);
            if (oldMain && oldMain->softColGet() && !softHanded) {
                softOn = softColOn(oldMain);
                softColSet(oldMain, false);
            }

            setUp = true;
        }
    }

    if (!setUp || !cam) return;

    // The set-up after a change
    main->setActor(this);  // 0x10274B00

    // vt+0x84(1, 1) ([I] the versus modes' second argument, the game flags' +0xF4, T18)
    main->controlSet(true, true);
    softColSet(main, softOn);  // vt+0xE0, 0x10012C80
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(main->object)) {
        // 0x100E47B0 calls 0x10278FD0 only for a newly made puppet (+0xF0, which the
        // material-channel init clears, 0x10278D90, isn't a guard: no TBL_SetShape again on every
        // backpack or death-camera switch)
        if (created) {
            // The spawn data into the outfit (0x1026D7E0, 0x1026E7C0, 0x1027B0D0(…, 0): the save's
            // DNA's, its shape, head, skin and outfit materials) and the set-up (0x10278FD0 with the
            // old puppet's object, the kind 1 or 2, the game flags' bit 6 [I] 0), its picks back into
            // the actor's (0x1027B930)
            shapes->spawnDataSet(survivorLook_);
            shapes->puppetSetup(oldMain ? oldMain->object : nullptr, main->object, main->kind() == 2 ? 2 : 1, false);

            // 0x1027B930(+0xFB4): the set-up's picks (a third person's skin set and colour when the
            // DNA had none) back into the actor's DNA, which the next puppet's set-up reads
            survivorLook_ = shapes->spawnDataGet();
        }

        backpackShow();  // 0x100E35F0
        if (blood) {
            shapes->channelSet(bloodChannel, true, 0x7F);
            shapes->channelFloatSet(bloodChannel, 0x1C, 0.0f);
            bloodOn_ = false;  // +0xF88 (0x100E47B0): the headshot blood's update reads the channel again
        }

        // 0x100E47B0: the current weather state selects channel 1 or 2 on the
        // newly set-up puppet. The manager's 0x102BAB30 updates an existing one.
        shapes->channelSet(1, false, 0x7F);
        shapes->channelSet(2, false, 0x7F);
        if (const WeatherManager* weather = WeatherManager::instance(); weather && weather->state())
            shapes->channelSet(weather->state(), true, 0x7F);
    }

    puppetChanged(oldMain);  // vt+0xC8

    // The views: the camera's (its first-person views), or, for a third-person camera or puppet,
    // the old puppet's (vt+0x154 & 0xF)
    if ((cam->context() != 0 || main->kind() != 1) && oldMain) mask = oldMain->viewportMask() & 0xF;
    viewportSet(mask, 0xF);              // vt+0xA0
    puppetPlace(false, false, true);     // vt+0xB0(0, 0, 1)
    if (Weapon_Entity* w = weaponInHand()) {  // vt+0x1D4
        w->puppetsSetup();                    // 0x10059200
        w->viewportSet(mask, 0xF);            // vt+0xA0
        main->weaponSet(weaponInUse_);        // vt+0x188(+0xDE0)
    }

    if (main != oldMain && oldMain) main->stateFrom(*oldMain);  // vt+0xA0
    if (main->kind() == 1 && weaponInUse_) main->depthRangeSet(true, false);  // vt+0x14C(1, 0)

    // 0x100E1EF0(+0xF89): the weather's state on the weapon puppet the new main puppet holds
    weatherWeaponApply(weatherWeaponOn_);
    (void)ai;
}

void PlayableActor::puppetChanged(Puppet* old) {
    // vt+0xC8 (0x100E12F0): the old puppet's custom bit 2 cleared, the new one's set; Actor's
    // 0x10255460 (Callback_Paf on the new puppet, then Entity's 0x1025C2D0); the views 0x10000 of
    // 0x30000 (vt+0xA0)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (old) ai.OBJ_CustomBitsSet(old->object, 0, 2);
    if (puppet_) ai.OBJ_CustomBitsSet(puppet_->object, 2, 0);
    Actor::puppetChanged(old);
    viewportSet(0x10000, 0x30000);
}

void PlayableActor::backpackShow() {
    // 0x100E35F0: update both the outfit's worn backpack and the puppet's separate search prop.
    HumanPuppet* p = puppet();
    if (!p) return;
    const DRCManager* drc = DRCManager::instance();
    const APPQuestItems* q = drc ? drc->questItems() : nullptr;
    const i32 size = q ? q->backpack() : -1;

    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(p->object)) {
        shapes->partsShow(8, size >= 0);
        if (size >= 0) shapes->partMaterialLevelSet(8, 0, size);
    }

    if (size < 0) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* bag = p->backpackObject();
    MDF* visual = bag ? ai.OBJ_MDFGet(bag, 3, 0) : nullptr;
    const i64 anim = visual ? ai.MATANIM_CreateInstanceAnim(visual, 0) : 0;

    if (anim) {
        ai.MATANIM_SetInt(anim, -1, 0x10000001, 0);
        ai.MATANIM_SetInt(anim, size, 0x10000001, 1);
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
    const Gear::Vec3 actorPos = object->posGet();
    applySectorCount_ =
        u32(g_AIFunctionTable->ViD_SectoUpdateApply(&actorPos, 8, 0, applySectors_.data(), applySectorCount_));
    if (onGround == inAir_) {
        if (!onGround) {
            inAir_ = true;
            airTime_ = 0;
        } else {
            OBJ* hitObject = nullptr;
            const Gear::Vec3 pos = object->posGet();
            const GMatManager* gmat = GMatManager::instance();

            m = gmat ? i32(gmat->groundRay(pos, kDown, first->object, &hitObject, nullptr)) : 0;
            if (inAir_ && 0.25f < airTime_) {
                if (landingReactions_) {
                    shakeAdd(kLandingShake, kLandingShakeChannel, kShakeActionDuration, false);  // 0x100E31B0
                    f32 h = fallReference_ - object->posGet().z;
                    if (h < 0.0f) h = 0.0f;
                    g_AIFunctionTable->SND_InstanceParamSet(-1, 0xA0, h);
                    SoundInstanceList list{{0}, 0};  // 0x1000D3F0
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

// rabbids::PlayableActor's reset (vt+0x10, 0x100E7C70) and the weapon state it clears through
// vt+0x218 (0x100E66E0): the actor's state set to what a fresh one holds. The engine calls it at
// the modifier's init and at every WOR_Reinit (AiNative/AiNativeModifier.cpp). Also the frame a corpse's loot
// action keeps (0x100F6900) and puts the actor back at (0x100DB340's end, 0x100E0770).
// docs/player.md, Reset.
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
    savedMatrix_ = Gear::Mat4::identity();      // +0xED0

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
    interactionFrame_ = Gear::Mat4::identity();  // +0xBC8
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

// rabbids::PlayableActor's stimuli for the zombies (docs/gameplay/zombies.md 5.8): its smell, its
// nemesis smell and its noise, following it, and the noise's radius each frame.
void PlayableActor::stimuliLoad(const reflx::View& actor) {
    // The reflected fields (0x100E88A0's +0x8C8 .. +0x8D4)
    Tuning t(actor, kClassName);
    m_Stimuli_SmellDistance = t.f("m_Stimuli_SmellDistance");
    m_Stimuli_SmellNemesisDistance = t.f("m_Stimuli_SmellNemesisDistance");
    m_Stimuli_AudioDistanceOnRun = t.f("m_Stimuli_AudioDistanceOnRun");
    m_Stimuli_EnemyAttackFeedbackDistance = t.f("m_Stimuli_EnemyAttackFeedbackDistance");  // the anxious voice's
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
    InterestManager* im = InterestManager::instance();
    if (!im) return;
    const Gear::Vec3 p = object->posGet();
    im->emit(p, -1.0f, m_Stimuli_SmellDistance, m_Stimuli_SmellDistance, 2, true, object, 1, nullptr);
    im->emit(p, -1.0f, m_Stimuli_SmellNemesisDistance, m_Stimuli_SmellNemesisDistance, 4, true, object, 0x10000,
             nullptr);
    im->emit(p, -1.0f, 0.0f, 0.0f, 2, true, object, 0x10, nullptr);
}

void PlayableActor::noiseUpdate() {
    // 0x100DC590 (from vt+0x48, 0x100DB891): on the ground (vt+0xCC), running: m_Stimuli_AudioDistanceOnRun;
    // else the game material under the actor's audio stimulus by the speed (GMatManager
    // 0x102A8F70: the material is the ray down's, +0x2B8 by 0x10255B50, so only broken glass,
    // game material 20, makes a noise); the noise stimulus's radii eased to it and 0.3 of it
    // (0x10296360, a fifth of the way a frame)
    HumanPuppet* p = puppet();
    if (!p || !p->onGround()) return;
    if (p->gait() == 1)
        noise_ = m_Stimuli_AudioDistanceOnRun;
    else if (const GMatManager* gmat = GMatManager::instance())
        noise_ = gmat->audioStimulus(groundMaterial(), speed(), maxSpeed());
    else
        noise_ = 0.0f;
    if (InterestManager* im = InterestManager::instance()) im->radiiDrive(object, 0x10, noise_, noise_ * 0.3f, 5.0f);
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
