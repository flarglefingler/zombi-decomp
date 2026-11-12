// The playable actor's puppets (SetupPuppets, 0x100E47B0, from the init 0x100E2BD0 and every frame
// from vt+0x50 0x100DB2E0): which of the survivor's puppets is the actor's (+0xBC), the first
// person's or the third person's, by how the views manager's views see the game player's camera,
// the other one linked as its other puppet when a view needs it, each made once and kept in the
// actor's m_PuppetsContext. docs/player.md, The survivor's puppets, The swap.
#include "rabbids/camera/cam_base_camera.h"
#include "rabbids/class_registration.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/characters_cycling_manager.h"
#include "rabbids/hud/hud.h"
#include "rabbids/hud/hud_crosshair.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/managers/shape_manager.h"
#include "rabbids/managers/viewport_manager.h"
#include "rabbids/managers/weather_manager.h"
#include "rabbids/drc/app_quest_items.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/puppet/human_puppet.h"
#include "rabbids/puppet/soft_col.h"
#include "rabbids/weapons/weapon_entity.h"

namespace rabbids {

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

zd_OBJ* PlayableActor::puppetContextObject(int i) const {
    if (i < 0 || i > 1 || !puppetsContext_[i]) return nullptr;
    return g_AIFunctionTable->OBJ_IsDuplicated(puppetsContext_[i]) != 0 ? puppetsContext_[i] : nullptr;
}

zd_OBJ* PlayableActor::puppetFixedPart(i32 kind) {
    // vt+0x208 (0x100DF670)
    const CharactersCyclingManager* characters = CharactersCyclingManager::instance();
    if (!characters) return nullptr;

    const u32 key = kind == 2 ? characters->playerPuppetFixedPartThird()   // +0x88
                              : characters->playerPuppetFixedPartFirst();  // +0x90
    zd_OBJ* fixedPart = key ? g_ai_EngineInterface->zd_ObjectGet(key) : nullptr;
    if (!fixedPart) return nullptr;

    // [I, T292] The DLL hands out the loaded object, whose action kit component has run its
    // init (its table holds the kit's actions, 0x75B9C0). The engine's model has not (T42 (1)), and
    // giving every model that table changes what the animals' own ACT_KitMerge (0x10182930, from the
    // model 0x5AD05AD0) does at load. A copy of the fixed part enters the world, so its table is
    // the kit's, as the object's would be; made once and found again through its reference.
    zd_OBJRef*& reference = fixedPartCopy_[kind == 2 ? 1 : 0];
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* copy = reference ? ai.SCR_ObjRefResolve(reference) : nullptr;
    if (!copy) {
        copy = ai.OBJ_Duplicate(fixedPart);
        reference = copy ? ai.OBJ_ObjRefGet(copy) : nullptr;
    }
    return copy;
}

void PlayableActor::zd_PrepareThirdOutfit() {
    // [I, T100]: kept from the host's former camera-less start, whose random picks (the third
    // person's skin set and colour for a DNA without them, 0x102BD180) the sessions' draws follow
    bool made = false;
    HumanPuppet* third = puppetOfContext(2, &made);
    if (!third) return;
    third->kindSet(2);
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(third->object); shapes && !shapes->puppetAssigned()) {
        shapes->spawnDataSet(survivorLook_);
        shapes->zd_PuppetSetup(nullptr, third->object, 2, false);
    }
    third->controlSet(false, false);  // vt+0x84(0, 0)
}

CAM_BaseCamera* PlayableActor::gamePlayerCamera(i32 screen) const {
    // 0x100DF330: the game player's (+0x328) camera slots (+0x38, +0x3C), the first there is of the
    // screen (4: any, else its m_DisplayTarget). Without one, the game manager's HUD's current
    // crosshair (+0x30 + +0xC × 4) is put at the screen's centre (vt+0x04 with 0.5, 0.5)
    if (!player_) return nullptr;
    for (CAM_BaseCamera* c : player_->cameras)
        if (c && (screen == 4 || c->displayTarget == screen)) return c;
    if (const GameManager* gm = GameManager::instance())
        if (zd_Hud* hud = gm->hud())
            if (zd_Crosshair* crosshair = hud->crosshair()) crosshair->positionSet(0.5f, 0.5f);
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
    zd_OBJ*& o = puppetsContext_[i];
    if (!o || ai.OBJ_IsDuplicated(o) == 0) {
        PlayerManager* pm = PlayerManager::instance();
        CharactersCyclingManager* cycling = CharactersCyclingManager::instance();
        zd_OBJ* tpl = pm ? pm->puppetTemplate(kind, survivorFamily_, survivorOutfit_) : nullptr;
        zd_OBJ* made_ = tpl && cycling ? cycling->puppetMake(tpl, kind) : nullptr;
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
            p->object->zd_ControlRenderSet(true);  // vt+0x74(1)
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
            shapes->zd_PuppetSetup(oldMain ? oldMain->object : nullptr, main->object, main->kind() == 2 ? 2 : 1, false);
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
        shapes->zd_PartsShow(8, size >= 0);
        if (size >= 0) shapes->zd_PartMaterialLevelSet(8, 0, size);
    }
    if (size < 0) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* bag = p->backpackObject();
    zd_MDF* visual = bag ? ai.OBJ_MDFGet(bag, 3, 0) : nullptr;
    const i64 anim = visual ? ai.MATANIM_CreateInstanceAnim(visual, 0) : 0;
    if (anim) {
        ai.MATANIM_SetInt(anim, -1, 0x10000001, 0);
        ai.MATANIM_SetInt(anim, size, 0x10000001, 1);
    }
}

}  // namespace rabbids
