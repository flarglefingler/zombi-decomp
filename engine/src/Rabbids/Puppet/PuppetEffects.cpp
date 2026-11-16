#include "Abi/AiFunctionTable.h"
#include "Abi/Physics.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Effects/sfx_manager.h"

// PuppetEffects (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PuppetEffects.cpp                 (no class of its own)
//   PuppetEffects.cpp                   (no class of its own)

namespace Rabbids {}  // namespace Rabbids

// rabbids::Puppet's effects: an effect object spawned from a kit's template (0x102728D0).
// docs/gameplay/gore.md 2.3.

#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Effects/gore_log.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Effects/SFX_ParticuleAutoDestroy.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"

namespace Rabbids {

namespace {
constexpr i64 kMotion = 0x44;  // the .mtn's component class
}  // namespace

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
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* o = ai.OBJ_Duplicate(model);

    // An effect object's "can be destroyed" (0x1003E560: its SFX_ParticuleAutoDestroy; 0x1011FDF0
    // without the stop)
    if (SFX_ParticuleAutoDestroy* fx = instanceOf<SFX_ParticuleAutoDestroy>(o))
        fx->canBeDestroyedSet(canBeDestroyed, false);

    // The place (local_88): the matrix, or the puppet's object's (vt+0x3C)
    Gear::Mat4 place;
    if (matrix) {
        place = *matrix;  // 0x10044650
    } else {
        object->matrixGetM44(&place);
    }

    if (bone == 0) {
        o->matrixSetM44(&place);  // vt+0x40
    } else {
        // Linked to the bone (TBL_LinkCreate on the puppet's table, +0x200) with an offset
        // (local_c8): the matrix relative to the bone's world matrix (SKL_GlobalGet, inverted by
        // 0x1005F560, 0x10012790: matrix × inverse(bone)); without a matrix the frame 0x102FF6F0
        // makes of the sight (0, 1, 0) and the banking (1, 0, 0): X (0, 0, -1), Y (0, 1, 0), Z
        // (1, 0, 0), the effect's Z along the bone's X axis
        Gear::Mat4 offset = Gear::Mat4::identity();
        if (matrix) {
            Gear::Mat4 boneMatrix = Gear::Mat4::identity();  // (0x1000C8C0 with 0x1035C090)
            ai.SKL_GlobalGet(skeleton_, i64(u64(bone)), &boneMatrix);
            offset = mulRows(*matrix, inverseRows(boneMatrix));
        } else {
            Gear::Vec3 rows[3];
            frameRows({0, 1, 0}, {1, 0, 0}, rows);  // DAT_1035C0DC, DAT_1035C0D0
            for (int r = 0; r < 3; r++) {
                offset.m[r * 4] = rows[r].x;
                offset.m[r * 4 + 1] = rows[r].y;
                offset.m[r * 4 + 2] = rows[r].z;
                offset.m[r * 4 + 3] = 0;
            }

            offset.m[12] = offset.m[13] = offset.m[14] = 0;
            offset.m[15] = 1;
        }

        o->matrixSetM44(&place);
        const i64 link = ai.TBL_LinkCreate(table_, i64(u64(bone)), o);
        ai.TBL_LinkOffsetSet(table_, link, &offset);
    }

    ai.OBJ_ControlApplySet(o, 1);
    ai.OBJ_ControlRenderSet(o, 1);

    // Every .mtn of it activated: physics::Interface vt+0x2C (the modifier's MOTION entity) and its
    // vt+0x40 (0x72CD10, the bodies each placed on their target, the pendulums' and the debris')
    const i64 bodies = ai.OBJ_MdfCountGetByType(o, kMotion);
    for (i64 i = 0; i < bodies; i++) {
        MDF* motion = ai.OBJ_MDFGet(o, kMotion, i);
        if (physics::Entity* entity = g_physics_Interface->entityGet(motion)) entity->resetBodiesToTargets();
    }

    OBJRef* ref = ai.OBJ_ObjRefGet(o);

    // (tools: the spawn recorded for ZOMBI --headless --gore, Rabbids/Effects/gore_log.h)
    GoreEvent e;
    e.kind = GoreEvent::kSpawn;
    e.object = o;
    e.owner = object;
    e.templateKey = templateKey;
    e.bone = bone;
    Gear::Mat4 m;
    o->matrixGetM44(&m);
    e.position = {m.m[12], m.m[13], m.m[14]};
    e.axisX = {m.m[0], m.m[1], m.m[2]};
    e.axisY = {m.m[4], m.m[5], m.m[6]};
    e.axisZ = {m.m[8], m.m[9], m.m[10]};
    goreLogAdd(e);

    return ref;
}

void Puppet::effectDestroy(OBJRef*& ref) {
    // 0x10272820
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (OBJ* o = ref ? ai.SCR_ObjRefResolve(ref) : nullptr) {
        if (SFX_ParticuleAutoDestroy* fx = instanceOf<SFX_ParticuleAutoDestroy>(o))  // 0x1003E560
            fx->canBeDestroyedSet(true, true);
        else
            ai.OBJ_DestroyRequest(o);
    }

    ref = nullptr;
}

void Puppet::effectActiveSet(OBJRef* ref, bool on) {
    // 0x10272890
    OBJ* o = ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr;
    if (SFX_ParticuleAutoDestroy* fx = o ? instanceOf<SFX_ParticuleAutoDestroy>(o) : nullptr) fx->subFxActiveSet(on);
}

void Puppet::channelSet(i32 channel, bool on, u32 regions) {
    // 0x102742D0
    if (Shape_Manager* m = instanceOf<Shape_Manager>(object)) m->channelSet(channel, on, regions);
}

void Puppet::channelFloatSet(i32 channel, i32 param, f32 value) {
    // 0x102742F0
    if (Shape_Manager* m = instanceOf<Shape_Manager>(object)) m->channelFloatSet(channel, param, value);
}

f32 Puppet::channelFloatGet(i32 channel, i32 param) const {
    // 0x10274290
    const Shape_Manager* m = instanceOf<Shape_Manager>(object);
    return m ? m->channelFloatGet(channel, param) : 0.0f;
}

i32 Puppet::channelProjectionAdd(i32 region, i32 channel, const TextureProjectorDesc* desc, i32 rank, bool attach) {
    // 0x10271400
    Shape_Manager* m = instanceOf<Shape_Manager>(object);
    return m ? m->channelProjectionAdd(region, channel, desc, rank, attach) : 0;
}

}  // namespace Rabbids

namespace Rabbids {

// rabbids::Puppet's water (docs/gameplay/water.md 3): the ray that finds the water under a
// character (the player's at the object pass's end, 0x1007B6D0; a zombie's after the physics,
// 0x100867A0), its ripple, splash and sounds.
namespace {

constexpr i32 kMaterialSwitch = 4;  // the Material switch variable (Variables_SWITCH.sva)
constexpr u32 kHands[2] = {0xB675F36Cu, 0x75F94D30u};  // the bones footsteps 2 and 3 use (the hands)

// The SFX manager's template of that type (0x1028E7A0), 0 without the manager or the type
u32 sfxTemplate(i32 type) {
    const SFXManager* sfx = SFXManager::instance();
    return sfx ? sfx->templateGet(type) : 0;
}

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
    waterDepth_ = 0.0f;   // +0x294
    waterLevel_ = 0.0f;   // +0x298
    inWater_ = false;     // +0x28C

    // A 2 m ray straight down from 2 m above the puppet's object (its position, vt+0x18) for the
    // water (query mask 0x40000: only the floating zones' boxes answer it, group 15), one hit
    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* params = phys.queryParamsNew();  // vt+0xF4
    physics::Ray* ray = phys.rayNew();                     // vt+0xBC
    const Gear::Vec3 delta{0.0f, 0.0f, -2.0f};
    const Gear::Vec3 pos = object->posGet();
    const Gear::Vec3 start{pos.x - delta.x, pos.y - delta.y, pos.z - delta.z};

    ray->set(&start, &delta);                // vt+8
    params->queryMaskSet(0x40000, 0);        // +0x10 / +0x14
    physics::World* world = phys.worldGet(0);  // vt+0x1C
    ray->commit();                           // vt+0x10
    params->commit();                        // vt+8
    physics::Result* result = phys.castRayWorld(0, world, ray, 1, params);  // vt+0x84
    phys.queriesRun(0);                      // vt+0xFC
    if (result && result->countGet() != 0) {
        const physics::CastHit* hit = result->hitGet(0);
        waterDepth_ = 2.0f - hit->distance;                    // +0x294
        waterLevel_ = (start.z - hit->distance) + 0.02f;       // +0x298: the surface, 2 cm up
        waterMaterial_ = i32(hit->materialGet());           // +0x29C (vt+0xC: 18 water, 20 mud)
        inWater_ = true;
    }

    waterUpdate();
    if (result) phys.resultRelease(result);  // vt+0xB8
    phys.queryParamsRelease(params);         // vt+0xF8
    phys.rayRelease(ray);                    // vt+0xC0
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
        i32 type = -1;
        if (dead)
            type = 0x75;
        else if (0x11 < waterMaterial_ && waterMaterial_ < 0x14)
            type = 0x6E;
        else if (waterMaterial_ == 0x14)
            type = 0x71;
        if (type != -1) {
            Gear::Mat4 m;
            object->matrixGetM44(&m);
            *slot = effectSpawn(sfxTemplate(type), 0, &m, false);
        }

        // Off the ground (vt+0x164): the splash on the surface (0x6F water, 0x72 mud; at the
        // object's matrix moved to its x, y and the level, destroyable, not kept) and the fall's
        // sound on the Material switch Water_Medium (0x12) whatever the water (0x10274DE0: the
        // player's item 5, PC_Fs_Male_Land_SWITCH; another's 0xE, its body's land-fall), into +0x1A0
        if (!onGround()) {
            i32 splash = -1;
            if (0x11 < waterMaterial_ && waterMaterial_ < 0x14)
                splash = 0x6F;
            else if (waterMaterial_ == 0x14)
                splash = 0x72;
            if (splash != -1) {
                Gear::Mat4 m;
                object->matrixGetM44(&m);
                m.m[12] = pos.x;
                m.m[13] = pos.y;
                m.m[14] = waterLevel_;
                effectSpawn(sfxTemplate(splash), 0, &m, true);
            }

            playSound(isPlayer ? 5 : 0xE, stepSounds_, kMaterialSwitch, 0x12, 0);
        }
    }

    // The ripple on the surface under the object, every frame (SCR_ObjRefResolve, vt+0x1C)
    if (OBJ* r = *slot ? g_AIFunctionTable->SCR_ObjRefResolve(*slot) : nullptr) {
        const Gear::Vec3 p{pos.x, pos.y, waterLevel_};
        r->posSet(&p);
    }

    if (!dead && onGround()) {
        if (!isPlayer) {
            // A zombie on the ground: each hand (SKL_GlobalTranslationGet of the skeleton, +0x1FC)
            // at or under the level dips once (+0x28E, +0x28F): a splash at its x, y on the surface
            // (0x73 water, 0x74 mud; destroyable), no sound; above it, the dip forgotten
            for (int i = 0; i < 2; i++) {
                Gear::Vec3 hand;
                g_AIFunctionTable->SKL_GlobalTranslationGet(skeleton_, i64(i32(kHands[i])), &hand);
                if (hand.z < waterLevel_ || hand.z == waterLevel_) {
                    if (!handInWater_[i]) {
                        handInWater_[i] = true;
                        i32 type = -1;
                        if (0x11 < waterMaterial_ && waterMaterial_ < 0x14)
                            type = 0x73;
                        else if (waterMaterial_ == 0x14)
                            type = 0x74;
                        if (type != -1) {
                            Gear::Mat4 m;
                            object->matrixGetM44(&m);
                            m.m[12] = hand.x;
                            m.m[13] = hand.y;
                            m.m[14] = waterLevel_;
                            effectSpawn(sfxTemplate(type), 0, &m, true);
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
    if (1.2f < waterDepth_) {
        if (!deepEnterPlayed_) {
            playSound(7, wetSounds_, -1, -1, 0);
            deepEnterPlayed_ = true;
            deepExitPlayed_ = false;
        }

        return;
    }

    if (1.14f < waterDepth_) return;
    if (deepExitPlayed_) return;
    playSound(8, wetSounds_, -1, -1, 0);
    deepEnterPlayed_ = false;
    deepExitPlayed_ = true;
}

}  // namespace Rabbids
