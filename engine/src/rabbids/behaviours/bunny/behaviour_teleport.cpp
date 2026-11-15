#include "rabbids/behaviours/bunny/behaviour_teleport.h"

#include <cmath>
#include <vector>

#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/class_registration.h"
#include "rabbids/entity/entity_command.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/shape_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/puppet/soft_col.h"
#include "rabbids/random.h"

namespace rabbids {

namespace {
constexpr i32 kHitTeleport = 0x8002F;  // 602 HIT_TELEPORT

// 0x1006E130(object, 0) on the reference's object: its entity, none when it's an actor with no
// health left
Entity* livingEntity(zd_OBJRef* ref) {
    Entity* e = zd_EntityOfRef(ref);
    if (!e) return nullptr;

    // vt+0xAC
    if (const auto* a = dynamic_cast<const Actor*>(e->zd_ActorGet()); a && a->health() <= 0.0f) return nullptr;
    return e;
}

// 0x1008D830: every MOTION component (class 0x44) of the object on or off
void motionApply(zd_OBJ* object, bool on) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 n = ai.OBJ_MdfCountGetByType(object, 0x44);
    for (i64 i = 0; i < n; i++)
        if (zd_MDF* m = ai.OBJ_MDFGet(object, 0x44, i)) ai.MDF_ControlApplySet(m, on ? 1 : 0);
}
}  // namespace

void zd_BehaviourJammerTeleport::enter(bool) {
    // 0x100A5EA0
    goneClock_ = -1.0f;
    whisperClock_ = -1.0f;
    if (Puppet* p = owner_->puppet()) {
        p->stopAction(p->actions().action());    // 0x1025BFC0(+0xE8)
        p->playGenericAction(kHitTeleport, false, false, 0);  // 0x1025BF90(0x8002F, 0, 0)
    }

    owner_->followModeSet(2);  // +0x1A4
}

void zd_BehaviourJammerTeleport::vanish() {
    // 0x100A5FE0's first branch, once the reaction's over
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    if (Puppet* p = owner_->puppet()) p->stopGenericAction(kHitTeleport);  // 0x1025BFE0
    owner_->followModeSet(0);
    goneClock_ = 0.0f;
    whisperClock_ = 0.0f;
    BaseEnemy_Puppet* body = zombie ? zombie->body() : nullptr;  // vt+0xA4
    if (!body) return;

    // Her body's parts hidden (0x1027B7F0(0x7F, 0): the first that matches only), her look off
    // without the hum's stop (0x10268530(0)), her object unrendered (vt+0x74(0)), her soft collision
    // (vt+0xE0, 0x10012C80(0)) and her MOTION bodies (0x1008D830(0)) off. (0x10268370(1), the
    // projectiles stuck in her hidden: [I] none kept)
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object)) shapes->zd_PartsShow(0x7F, false);
    body->effects().jammerLookSet(false, false);
    body->object->zd_ControlRenderSet(false);
    if (sharedLib::SoftCol* s = body->softColGet()) s->applySet(false);
    motionApply(body->object, false);

    // The ghost runs off toward the living target (its object less hers), else along her body's
    // sight (0x10268630); her disappearing voice (item 0x39, Zmb_Nrs_N1_Sfx_Teleport_Disappear, on
    // her untracked list +0x18C)
    core::Vec3 dir;
    if (Entity* t = livingEntity(target_)) {
        const core::Vec3 a = owner_->object->zd_PosGet(), b = t->object->zd_PosGet();
        dir = {b.x - a.x, b.y - a.y, b.z - a.z};
    } else {
        dir = body->object->zd_SightGet();
    }

    body->effects().ghostMake(dir);
    body->playSoundAt(0x39, body->wetSoundList(), body->object, -1, -1, 0);  // 0x10274E90
}

void zd_BehaviourJammerTeleport::reappear() {
    // 0x100A5FE0's reappearance
#pragma clang fp contract(off)
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    BaseEnemy_Puppet* body = zombie ? zombie->body() : nullptr;
    if (body) body->effects().ghostDestroy();  // 0x10268930
    Entity* t = livingEntity(target_);
    core::Vec3 pos = owner_->object->zd_PosGet();
    core::Vec3 sight = owner_->object->zd_SightGet();

    // Her teleport points (0x100A5E40, A+0xCB0). With a target that's a player's actor: those
    // farther than m_JammerTeleportPointsRadiusMin (A+0x498) from it and off its view
    // (CAM_View3Dto2D: behind, or x or y outside [0, 1]; [I] the player's viewport is 0), else
    // every one; one drawn by the generator (0x10046D90), its position and sight
    std::vector<zd_OBJ*> points = zombie ? zombie->jammerPointObjects() : std::vector<zd_OBJ*>{};
    if (!points.empty()) {
        auto* pa = t ? dynamic_cast<PlayableActor*>(t->zd_ActorGet()) : nullptr;
        if (pa && pa->player()) {
            const core::Vec3 tp = t->object->zd_PosGet();
            const f32 minR = zombie->jammerPointsRadiusMin();
            std::vector<zd_OBJ*> kept;

            for (zd_OBJ* o : points) {
                const core::Vec3 pp = o->zd_PosGet();
                const f32 dx = pp.x - tp.x, dy = pp.y - tp.y, dz = pp.z - tp.z;
                const f32 d = std::sqrt(dy * dy + dx * dx + dz * dz);

                if (!(minR < d)) continue;
                core::Vec3 v{};
                g_AIFunctionTable->CAM_View3Dto2D(0, &pp, &v);
                if (v.z < 0.0f || v.x < 0.0f || 1.0f < v.x || v.y < 0.0f || 1.0f < v.y) kept.push_back(o);
            }

            if (!kept.empty()) points = std::move(kept);
        }

        zd_OBJ* pick = points[size_t(zd_RandomRange(0, i32(points.size())))];
        pos = pick->zd_PosGet();
        sight = pick->zd_SightGet();
    }

    // Facing the target (3D, normalised) when it's away from the point, else her own sight
    if (t) {
        const core::Vec3 tp = t->object->zd_PosGet();
        const f32 x = tp.x - pos.x, y = tp.y - pos.y, z = tp.z - pos.z;
        if (0.0001f < std::fabs(x) || 0.0001f < std::fabs(y) || 0.0001f < std::fabs(z)) {
            const f32 k = 1.0f / std::sqrt(x * x + y * y + z * z);
            sight = {k * x, k * y, k * z};
        } else {
            sight = owner_->object->zd_SightGet();
        }
    }

    owner_->placeAt(pos, sight, {0, 0, 1}, true, false, true, true);  // 0x1025C8C0(.., 1, 0, 1, 1)
    if (body) {
        // Her look back without the hum (0x10268420(0)), her appearing voice (item 0x38,
        // Zmb_Nrs_N1_Sfx_Teleport_Appear_Temp) and the flash (0x102685F0)
        body->effects().jammerLookSet(true, false);
        body->playSoundAt(0x38, body->wetSoundList(), body->object, -1, -1, 0);
        body->effects().teleportFlash();
    }
}

i32 zd_BehaviourJammerTeleport::update(f32 dt, bool abort) {
    // 0x100A5FE0
#pragma clang fp contract(off)
    if (abort) return kAborted;
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    if (goneClock_ < 0.0f) {
        Puppet* p = owner_->puppet();
        if (p && p->actions().genericDone(kHitTeleport)) vanish();  // 0x1025BEA0
        return kRunning;
    }

    goneClock_ = goneClock_ + dt;
    whisperClock_ = dt + whisperClock_;
    if (zombie && zombie->jammerReappearIn() + zombie->jammerReappearTime() < goneClock_) {
        reappear();
        return kDone;
    }

    if (1.0f < whisperClock_) {
        // Each second her presence's whisper (item 0x37, Zmb_Nrs_N1_Vox_Teleport_PresenceOff) from
        // a teleport point drawn by the generator
        whisperClock_ = 0.0f;
        const std::vector<zd_OBJ*> points = zombie ? zombie->jammerPointObjects() : std::vector<zd_OBJ*>{};
        if (!points.empty()) {
            zd_OBJ* pick = points[size_t(zd_RandomRange(0, i32(points.size())))];
            if (BaseEnemy_Puppet* body = zombie->body()) body->playSoundAt(0x37, body->wetSoundList(), pick, -1, -1, 0);
        }
    }

    return kRunning;
}

void zd_BehaviourJammerTeleport::exit(bool) {
    // 0x100A5F00
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    if (!zombie) return;
    zombie->jammerDrawsAfterTeleport();  // +0xCC8, +0xCCC
    BaseEnemy_Puppet* body = zombie->body();
    if (!body) return;

    // Her object rendered (vt+0x74(1)), her soft collision (0x10012C80(1)) and MOTION bodies
    // (0x1008D830(1)) back; (0x10268370(0): [I] none kept); her parts shown (0x1027B7F0(0x7F, 1));
    // the ghost ended (0x10268930)
    body->object->zd_ControlRenderSet(true);
    if (sharedLib::SoftCol* s = body->softColGet()) s->applySet(true);
    motionApply(body->object, true);
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object)) shapes->zd_PartsShow(0x7F, true);
    body->effects().ghostDestroy();
}

}  // namespace rabbids
