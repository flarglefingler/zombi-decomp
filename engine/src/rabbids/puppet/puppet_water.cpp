#include "abi/ai_function_table.h"
#include "abi/physics.h"
#include "rabbids/entity/actor.h"
#include "rabbids/interfaces.h"
#include "rabbids/puppet/puppet.h"
#include "rabbids/vfx/sfx_manager.h"

// rabbids::Puppet's water (docs/gameplay/water.md 3): the ray that finds the water under a
// character (the player's at the object pass's end, 0x1007B6D0; a zombie's after the physics,
// 0x100867A0), its ripple, splash and sounds.
namespace rabbids {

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
    physics::zd_QueryParams* params = phys.zd_QueryParamsNew();  // vt+0xF4
    physics::zd_Ray* ray = phys.zd_RayNew();                     // vt+0xBC
    const core::Vec3 delta{0.0f, 0.0f, -2.0f};
    const core::Vec3 pos = object->zd_PosGet();
    const core::Vec3 start{pos.x - delta.x, pos.y - delta.y, pos.z - delta.z};

    ray->zd_Set(&start, &delta);                // vt+8
    params->zd_QueryMaskSet(0x40000, 0);        // +0x10 / +0x14
    physics::zd_World* world = phys.zd_WorldGet(0);  // vt+0x1C
    ray->zd_Commit();                           // vt+0x10
    params->zd_Commit();                        // vt+8
    physics::zd_Result* result = phys.zd_CastRayWorld(0, world, ray, 1, params);  // vt+0x84
    phys.zd_QueriesRun(0);                      // vt+0xFC
    if (result && result->zd_CountGet() != 0) {
        const physics::zd_CastHit* hit = result->zd_HitGet(0);
        waterDepth_ = 2.0f - hit->distance;                    // +0x294
        waterLevel_ = (start.z - hit->distance) + 0.02f;       // +0x298: the surface, 2 cm up
        waterMaterial_ = i32(hit->zd_MaterialGet());           // +0x29C (vt+0xC: 18 water, 20 mud)
        inWater_ = true;
    }

    waterUpdate();
    if (result) phys.zd_ResultRelease(result);  // vt+0xB8
    phys.zd_QueryParamsRelease(params);         // vt+0xF8
    phys.zd_RayRelease(ray);                    // vt+0xC0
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
    Entity* actorEntity = actor_ ? actor_->zd_ActorGet() : nullptr;
    const bool isPlayer = actorEntity && actorEntity->zd_PlayableGet();
    const auto* asActor = dynamic_cast<const Actor*>(actorEntity);
    const bool dead = asActor && !(0.0f < asActor->health());

    // Its ripple: the living one (+0x2A0), or the dead body's (+0x2A4), the living one destroyed
    // first
    zd_OBJRef** slot = &ripple_;
    if (dead) {
        if (ripple_) effectDestroy(ripple_);
        slot = &deadRipple_;
    }

    const core::Vec3 pos = object->zd_PosGet();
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
            core::Mat4 m;
            object->zd_MatrixGetM44(&m);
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
                core::Mat4 m;
                object->zd_MatrixGetM44(&m);
                m.m[12] = pos.x;
                m.m[13] = pos.y;
                m.m[14] = waterLevel_;
                effectSpawn(sfxTemplate(splash), 0, &m, true);
            }

            playSound(isPlayer ? 5 : 0xE, stepSounds_, kMaterialSwitch, 0x12, 0);
        }
    }

    // The ripple on the surface under the object, every frame (SCR_ObjRefResolve, vt+0x1C)
    if (zd_OBJ* r = *slot ? g_AIFunctionTable->SCR_ObjRefResolve(*slot) : nullptr) {
        const core::Vec3 p{pos.x, pos.y, waterLevel_};
        r->zd_PosSet(&p);
    }

    if (!dead && onGround()) {
        if (!isPlayer) {
            // A zombie on the ground: each hand (SKL_GlobalTranslationGet of the skeleton, +0x1FC)
            // at or under the level dips once (+0x28E, +0x28F): a splash at its x, y on the surface
            // (0x73 water, 0x74 mud; destroyable), no sound; above it, the dip forgotten
            for (int i = 0; i < 2; i++) {
                core::Vec3 hand;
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
                            core::Mat4 m;
                            object->zd_MatrixGetM44(&m);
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

}  // namespace rabbids
