#include "Abi/AiFunctionTable.h"
#include "Abi/Physics.h"
#include "Rabbids/Effects/SFX_ParticuleAutoDestroy.h"
#include "Rabbids/Effects/gore_log.h"
#include "Rabbids/Effects/sfx_manager.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Puppet/Puppet.h"

// The effects and the water of rabbids::Puppet (member functions of Puppet, declared in Puppet.h):
//   the effects  an effect object spawned from a kit's template and linked to the puppet or one of its bones
//                (0x102728D0), let go (0x10272820) or switched (0x10272890); the effects' reset (0x10274510) and
//                the Shape_Manager channels the puppet forwards (0x10271400, 0x10274290, 0x102742D0, 0x102742F0).
//   the water    the ray that finds the water under a character (0x102754D0) and what follows from it: the ripple,
//                the splash, the hands' dips and the deep-water sounds (the part after the ray).
// Was: puppet_effects.cpp, puppet_water.cpp.
// docs/gameplay/gore.md 2.3 (the effects); docs/gameplay/water.md 3 (the water).

namespace Rabbids {

namespace {

constexpr i64 kMotion = 0x44;  // the .mtn's component class

}  // namespace

// rabbids::Puppet's effects: an effect object spawned from a kit's template (0x102728D0).
// docs/gameplay/gore.md 2.3.

void Puppet::effectsReset(bool) {
    // 0x10274510
    categorySet(0);
    for (auto& sound : signalSounds_) soundListStop(sound);

    signalSounds_.clear();
    ragdollFlagsSet(false, ragdollUsed());
}

OBJRef* Puppet::effectSpawn(u32 templateKey, u32 bone, const Gear::Mat4* matrix, bool canBeDestroyed) {
    // 0x102728D0. The template's reference resolved and loaded (+8 > 0, +4 its object): [I] its
    // key, which the engine resolves to the kit's model (ai::EngineInterface's objectGet)
    OBJ* model = templateKey ? g_ai_EngineInterface->objectGet(templateKey) : nullptr;
    if (!model) return nullptr;

    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    OBJ* effect = functions.OBJ_Duplicate(model);

    // An effect object's "can be destroyed" (0x1003E560: its SFX_ParticuleAutoDestroy; 0x1011FDF0
    // without the stop)
    if (SFX_ParticuleAutoDestroy* autoDestroy = instanceOf<SFX_ParticuleAutoDestroy>(effect))
        autoDestroy->canBeDestroyedSet(canBeDestroyed, false);

    // The place (local_88): the matrix, or the puppet's object's (vt+0x3C)
    Gear::Mat4 place;
    if (matrix) {
        place = *matrix;  // 0x10044650
    } else {
        object->matrixGetM44(&place);
    }

    if (bone == 0) {
        effect->matrixSetM44(&place);  // vt+0x40
    } else {
        // Linked to the bone (TBL_LinkCreate on the puppet's table, +0x200) with an offset
        // (local_c8): the matrix relative to the bone's world matrix (SKL_GlobalGet, inverted by
        // 0x1005F560, 0x10012790: matrix × inverse(bone)); without a matrix the frame 0x102FF6F0
        // makes of the sight (0, 1, 0) and the banking (1, 0, 0): X (0, 0, -1), Y (0, 1, 0), Z
        // (1, 0, 0), the effect's Z along the bone's X axis
        Gear::Mat4 offset = Gear::Mat4::identity();
        if (matrix) {
            Gear::Mat4 boneMatrix = Gear::Mat4::identity();  // (0x1000C8C0 with 0x1035C090)
            functions.SKL_GlobalGet(skeleton_, i64(u64(bone)), &boneMatrix);
            offset = mulRows(*matrix, inverseRows(boneMatrix));
        } else {
            Gear::Vec3 rows[3];
            frameRows({0, 1, 0}, {1, 0, 0}, rows);  // DAT_1035C0DC, DAT_1035C0D0
            for (int row = 0; row < 3; row++) {
                offset.m[row * 4] = rows[row].x;
                offset.m[row * 4 + 1] = rows[row].y;
                offset.m[row * 4 + 2] = rows[row].z;
                offset.m[row * 4 + 3] = 0;
            }

            offset.m[12] = offset.m[13] = offset.m[14] = 0;
            offset.m[15] = 1;
        }

        effect->matrixSetM44(&place);
        const i64 link = functions.TBL_LinkCreate(table_, i64(u64(bone)), effect);
        functions.TBL_LinkOffsetSet(table_, link, &offset);
    }

    functions.OBJ_ControlApplySet(effect, 1);
    functions.OBJ_ControlRenderSet(effect, 1);

    // Every .mtn of it activated: physics::Interface vt+0x2C (the modifier's MOTION entity) and its
    // vt+0x40 (0x72CD10, the bodies each placed on their target, the pendulums' and the debris')
    const i64 bodies = functions.OBJ_MdfCountGetByType(effect, kMotion);
    for (i64 i = 0; i < bodies; i++) {
        MDF* motion = functions.OBJ_MDFGet(effect, kMotion, i);
        if (physics::Entity* motionEntity = g_physics_Interface->entityGet(motion))
            motionEntity->resetBodiesToTargets();
    }

    OBJRef* ref = functions.OBJ_ObjRefGet(effect);

    // (tools: the spawn recorded for ZOMBI --headless --gore, Rabbids/Effects/gore_log.h)
    GoreEvent event;
    event.kind = GoreEvent::kSpawn;
    event.object = effect;
    event.owner = object;
    event.templateKey = templateKey;
    event.bone = bone;

    Gear::Mat4 effectMatrix;
    effect->matrixGetM44(&effectMatrix);
    event.position = {effectMatrix.m[12], effectMatrix.m[13], effectMatrix.m[14]};
    event.axisX = {effectMatrix.m[0], effectMatrix.m[1], effectMatrix.m[2]};
    event.axisY = {effectMatrix.m[4], effectMatrix.m[5], effectMatrix.m[6]};
    event.axisZ = {effectMatrix.m[8], effectMatrix.m[9], effectMatrix.m[10]};
    goreLogAdd(event);

    return ref;
}

void Puppet::effectDestroy(OBJRef*& ref) {
    // 0x10272820
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    if (OBJ* effect = ref ? functions.SCR_ObjRefResolve(ref) : nullptr) {
        if (SFX_ParticuleAutoDestroy* autoDestroy = instanceOf<SFX_ParticuleAutoDestroy>(effect))  // 0x1003E560
            autoDestroy->canBeDestroyedSet(true, true);
        else
            functions.OBJ_DestroyRequest(effect);
    }

    ref = nullptr;
}

void Puppet::effectActiveSet(OBJRef* ref, bool on) {
    // 0x10272890
    OBJ* effect = ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr;
    if (SFX_ParticuleAutoDestroy* autoDestroy = effect ? instanceOf<SFX_ParticuleAutoDestroy>(effect) : nullptr)
        autoDestroy->subFxActiveSet(on);
}

void Puppet::channelSet(i32 channel, bool on, u32 regions) {
    // 0x102742D0
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(object)) shapes->channelSet(channel, on, regions);
}

void Puppet::channelFloatSet(i32 channel, i32 param, f32 value) {
    // 0x102742F0
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(object)) shapes->channelFloatSet(channel, param, value);
}

f32 Puppet::channelFloatGet(i32 channel, i32 param) const {
    // 0x10274290
    const Shape_Manager* shapes = instanceOf<Shape_Manager>(object);
    return shapes ? shapes->channelFloatGet(channel, param) : 0.0f;
}

i32 Puppet::channelProjectionAdd(i32 region, i32 channel, const TextureProjectorDesc* desc, i32 rank, bool attach) {
    // 0x10271400
    Shape_Manager* shapes = instanceOf<Shape_Manager>(object);
    return shapes ? shapes->channelProjectionAdd(region, channel, desc, rank, attach) : 0;
}

// rabbids::Puppet's water (docs/gameplay/water.md 3): the ray that finds the water under a
// character (the player's at the object pass's end, 0x1007B6D0; a zombie's after the physics,
// 0x100867A0), its ripple, splash and sounds.
namespace {

constexpr i32 kMaterialSwitch = 4;  // the Material switch variable (Variables_SWITCH.sva)
constexpr i32 kMaterialSwitchWaterMedium = 0x12;  // its value Water_Medium, whatever the water (0x10274DE0)

// The bones footsteps 2 and 3 use (the hands), the DLL's two hashes
constexpr u32 kHandBones[2] = {0xB675F36Cu, 0x75F94D30u};

// The ground's material ids the ray reads (+0x29C, the hit's vt+0xC): 0x12 and 0x13 water, 0x14 mud
constexpr i32 kWaterMaterialFirst = 0x12;
constexpr i32 kWaterMaterialLast = 0x13;
constexpr i32 kMudMaterial = 0x14;

// The water ray (0x102754D0)
constexpr u32 kWaterQueryMask = 0x40000;  // only the floating zones' boxes answer it (group 15)
constexpr f32 kWaterRayLength = 2.0f;     // 2 m straight down, from 2 m above the puppet's object
constexpr f32 kWaterSurfaceLift = 0.02f;  // the surface 2 cm above the hit

// SFX manager template types (0x1028E7A0; the water's effects)
constexpr i32 kSfxNone = -1;                  // no template
constexpr i32 kSfxBloodUnderwater = 0x75;     // the dead body's ripple: its blood
constexpr i32 kSfxWaterRipple = 0x6E;         // the living one's ripple on water
constexpr i32 kSfxMudRipple = 0x71;           // ... on mud
constexpr i32 kSfxWaterSplash = 0x6F;         // the splash when off the ground, on water
constexpr i32 kSfxMudSplash = 0x72;           // ... on mud
constexpr i32 kSfxHandWaterSplash = 0x73;     // a zombie's hand dipping, in water
constexpr i32 kSfxHandMudSplash = 0x74;       // ... in mud

// The puppet's sound items of the water (0x10274DE0)
constexpr i32 kPlayerLandItem = 5;    // PC_Fs_Male_Land_SWITCH
constexpr i32 kZombieLandItem = 0xE;  // its body's land-fall
constexpr i32 kDeepEnterItem = 7;     // PC_Fs_Male_Walk_WtrDeep_Enter
constexpr i32 kDeepExitItem = 8;      // PC_Fs_Male_Walk_WtrDeep_Exit

// The player's deep-water sounds: the entry above 1.2 m, the exit below 1.14 m (nothing in between)
constexpr f32 kDeepEnterDepth = 1.2f;
constexpr f32 kDeepExitDepth = 1.14f;

// The SFX manager's template of that type (0x1028E7A0), 0 without the manager or the type
u32 sfxTemplate(i32 type) {
    const SFXManager* sfx = SFXManager::instance();
    return sfx ? sfx->templateGet(type) : 0;
}

// Whether the ground material is the water's (0x12 or 0x13). Written as the DLL's test (0x11 < material < 0x14).
bool isWaterMaterial(i32 material) { return kWaterMaterialFirst - 1 < material && material < kWaterMaterialLast + 1; }

}  // namespace

void Puppet::waterReset() {
    // The init's part (0x10275DC0, at 0x10275EE2): +0x28C .. +0x28F 0 (a dword: in water, deep, the
    // two hands' dips), the word +0x290 0x100 (the deep exit's sound as played), the depth, the
    // level, the material −1, the ripples' references forgotten (not destroyed)
    inWater_ = deepWater_ = false;
    handInWater_[0] = handInWater_[1] = false;
    deepEnterPlayed_ = false;
    deepExitPlayed_ = true;
    waterDepth_ = waterLevel_ = 0.0f;
    waterMaterial_ = -1;
    ripple_ = deadRipple_ = nullptr;
}

void Puppet::waterRay() {
    // 0x102754D0
    waterDepth_ = 0.0f;  // +0x294
    waterLevel_ = 0.0f;  // +0x298
    inWater_ = false;    // +0x28C

    // A 2 m ray straight down from 2 m above the puppet's object (its position, vt+0x18) for the
    // water (query mask 0x40000: only the floating zones' boxes answer it, group 15), one hit
    physics::Interface& physicsInterface = *g_physics_Interface;
    physics::QueryParams* params = physicsInterface.queryParamsNew();  // vt+0xF4
    physics::Ray* ray = physicsInterface.rayNew();                     // vt+0xBC
    const Gear::Vec3 delta{0.0f, 0.0f, -kWaterRayLength};
    const Gear::Vec3 pos = object->posGet();
    const Gear::Vec3 start{pos.x - delta.x, pos.y - delta.y, pos.z - delta.z};

    ray->set(&start, &delta);                              // vt+8
    params->queryMaskSet(kWaterQueryMask, 0);              // +0x10 / +0x14
    physics::World* world = physicsInterface.worldGet(0);  // vt+0x1C
    ray->commit();                                         // vt+0x10
    params->commit();                                      // vt+8
    physics::Result* result = physicsInterface.castRayWorld(0, world, ray, 1, params);  // vt+0x84
    physicsInterface.queriesRun(0);                        // vt+0xFC
    if (result && result->countGet() != 0) {
        const physics::CastHit* hit = result->hitGet(0);
        waterDepth_ = kWaterRayLength - hit->distance;                // +0x294
        waterLevel_ = (start.z - hit->distance) + kWaterSurfaceLift;  // +0x298: the surface, 2 cm up
        waterMaterial_ = i32(hit->materialGet());                     // +0x29C (vt+0xC: 18 water, 20 mud)
        inWater_ = true;
    }

    waterUpdate();
    if (result) physicsInterface.resultRelease(result);  // vt+0xB8

    physicsInterface.queryParamsRelease(params);  // vt+0xF8
    physicsInterface.rayRelease(ray);             // vt+0xC0
}

void Puppet::waterUpdate() {
    // 0x102754D0's middle: in water and with the SFX manager (the AI manager's +0x4C)
    if (!inWater_ || !SFXManager::instance()) {
        // Out of water: the hands' dips cleared (the word +0x28E), the ripples destroyed
        // (0x10272820), the word +0x290 0x100 (the deep exit's sound as played)
        handInWater_[0] = handInWater_[1] = false;
        if (ripple_) effectDestroy(ripple_);

        if (deadRipple_) effectDestroy(deadRipple_);

        deepEnterPlayed_ = false;
        deepExitPlayed_ = true;

        return;
    }

    // The actor (+0xBC vt+0xAC): a player (vt+0x12C), dead (its +0x1B4 not above 0)
    Entity* actorEntity = actor_ ? actor_->actorGet() : nullptr;
    const bool isPlayer = actorEntity && actorEntity->playableGet();
    const auto* asActor = dynamic_cast<const Actor*>(actorEntity);
    const bool dead = asActor && !(0.0f < asActor->health());

    // Its ripple: the living one (+0x2A0), or the dead body's (+0x2A4), the living one destroyed
    // first
    OBJRef** slot = &ripple_;
    if (dead) {
        if (ripple_) effectDestroy(ripple_);

        slot = &deadRipple_;
    }

    const Gear::Vec3 pos = object->posGet();
    if (!*slot) {
        // None yet: made (0x102728D0 at the object's matrix, vt+0x3C, kept, not destroyable by
        // itself): the dead one's blood (SFX type 0x75), the living one's by the water's material:
        // 0x12 / 0x13 the water's ripples (0x6E), 0x14 the mud's (0x71), another none
        i32 type = kSfxNone;
        if (dead)
            type = kSfxBloodUnderwater;
        else if (isWaterMaterial(waterMaterial_))
            type = kSfxWaterRipple;
        else if (waterMaterial_ == kMudMaterial)
            type = kSfxMudRipple;

        if (type != kSfxNone) {
            Gear::Mat4 matrix;
            object->matrixGetM44(&matrix);
            *slot = effectSpawn(sfxTemplate(type), 0, &matrix, false);
        }

        // Off the ground (vt+0x164): the splash on the surface (0x6F water, 0x72 mud; at the
        // object's matrix moved to its x, y and the level, destroyable, not kept) and the fall's
        // sound on the Material switch Water_Medium (0x12) whatever the water (0x10274DE0: the
        // player's item 5, PC_Fs_Male_Land_SWITCH; another's 0xE, its body's land-fall), into +0x1A0
        if (!onGround()) {
            i32 splash = kSfxNone;
            if (isWaterMaterial(waterMaterial_))
                splash = kSfxWaterSplash;
            else if (waterMaterial_ == kMudMaterial)
                splash = kSfxMudSplash;

            if (splash != kSfxNone) {
                Gear::Mat4 matrix;
                object->matrixGetM44(&matrix);
                matrix.m[12] = pos.x;
                matrix.m[13] = pos.y;
                matrix.m[14] = waterLevel_;
                effectSpawn(sfxTemplate(splash), 0, &matrix, true);
            }

            playSound(isPlayer ? kPlayerLandItem : kZombieLandItem, stepSounds_, kMaterialSwitch,
                      kMaterialSwitchWaterMedium, 0);
        }
    }

    // The ripple on the surface under the object, every frame (SCR_ObjRefResolve, vt+0x1C)
    if (OBJ* ripple = *slot ? g_AIFunctionTable->SCR_ObjRefResolve(*slot) : nullptr) {
        const Gear::Vec3 ripplePosition{pos.x, pos.y, waterLevel_};
        ripple->posSet(&ripplePosition);
    }

    if (!dead && onGround()) {
        if (!isPlayer) {
            // A zombie on the ground: each hand (SKL_GlobalTranslationGet of the skeleton, +0x1FC)
            // at or under the level dips once (+0x28E, +0x28F): a splash at its x, y on the surface
            // (0x73 water, 0x74 mud; destroyable), no sound; above it, the dip forgotten
            for (int i = 0; i < 2; i++) {
                Gear::Vec3 hand;
                g_AIFunctionTable->SKL_GlobalTranslationGet(skeleton_, i64(i32(kHandBones[i])), &hand);
                if (hand.z < waterLevel_ || hand.z == waterLevel_) {
                    if (!handInWater_[i]) {
                        handInWater_[i] = true;
                        i32 type = kSfxNone;
                        if (isWaterMaterial(waterMaterial_))
                            type = kSfxHandWaterSplash;
                        else if (waterMaterial_ == kMudMaterial)
                            type = kSfxHandMudSplash;

                        if (type != kSfxNone) {
                            Gear::Mat4 matrix;
                            object->matrixGetM44(&matrix);
                            matrix.m[12] = hand.x;
                            matrix.m[13] = hand.y;
                            matrix.m[14] = waterLevel_;
                            effectSpawn(sfxTemplate(type), 0, &matrix, true);
                        }
                    }
                } else {
                    handInWater_[i] = false;
                }
            }

            return;
        }
    } else if (!isPlayer) {
        return;  // a dead or airborne zombie: nothing more
    }

    // The player: deeper than 1.2 m its deep-water entry's sound once (item 7, PC_Fs_Male_Walk_
    // WtrDeep_Enter, into +0x18C; the word +0x290 then 1); between 1.14 and 1.2 nothing; shallower,
    // after an entry, the exit's (item 8, WtrDeep_Exit) once (the word +0x290 back to 0x100)
    if (kDeepEnterDepth < waterDepth_) {
        if (!deepEnterPlayed_) {
            playSound(kDeepEnterItem, wetSounds_, -1, -1, 0);
            deepEnterPlayed_ = true;
            deepExitPlayed_ = false;
        }

        return;
    }

    if (kDeepExitDepth < waterDepth_) return;

    if (deepExitPlayed_) return;

    playSound(kDeepExitItem, wetSounds_, -1, -1, 0);
    deepEnterPlayed_ = false;
    deepExitPlayed_ = true;
}

}  // namespace Rabbids
