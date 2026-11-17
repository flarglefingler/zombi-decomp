#include <cmath>
#include <cstdio>
#include <typeinfo>
#include <vector>

#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Triggers/TriggerExec.h"
#include "Rabbids/Effects/CharacterVFX.h"
#include "Rabbids/Effects/SFXManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Bunnies/InterestManager.h"

// TriggerExecObjects (source): the Exec_* methods of sharedLib::TriggerExec that act on the level's objects, in four
// groups. The first holds the everyday ones (apply and render controls, modifiers, custom bits, teleports, copies, a
// sound, the fade; docs/gameplay/flow/scripts.md 2). The second is the physics impulse (0x1001B400, the Circus
// crowd's throws). The third is Exec_SendPaf (0x1001BBE0 -> 0x10022130, the damage messages of a script). The
// fourth is the zombies' world: a scripted point of interest (0x1001B250 -> 0x1001E780) and the profile's
// friend-zombie permission (0x1001B490 -> 0x1001F490). Each group keeps the comments and addresses it had.
// Folded together in wave 4 (docs/after-finishing/target-structure.csv) from four files, in the order of the groups
// above (none had a class of its own: the execs are free functions of sharedLib::exec):
//   Was: trigger_exec_objects.cpp, trigger_exec_physics.cpp, trigger_exec_paf.cpp, trigger_exec_zombies.cpp

// sharedLib::TriggerExec's methods on objects (docs/gameplay/flow/scripts.md 2): apply and render,
// modifiers, custom bits, teleports, copies, sounds, the fade. Each body reads its parameters' struct
// from the trigger (the struct path, param[2] 0xA423B612, isn't taken: the view is always the
// trigger's); without parameters it returns 0.
namespace sharedLib {

using namespace Rabbids;

namespace {

// Column `column` of a matrix (0 the X axis, 1 the Y axis, 2 the Z axis)
Gear::Vec3 axis(const Gear::Mat4& matrix, int column) {
    return {matrix.at(0, column), matrix.at(1, column), matrix.at(2, column)};
}

}  // namespace

namespace exec {

namespace {

// 0x100201C0's m_mode: which of the apply and render controls it switches on (mode 0 and any other value: both off)
constexpr i32 kControlBoth = 1;
constexpr i32 kControlApplyOnly = 2;
constexpr i32 kControlRenderOnly = 3;

// teleporter's lift above its destination: 1 cm up (DAT_1035C0E8 × 0.01, 0x10023BA0), applied to the Z component
constexpr f32 kTeleporterLift = 0.01f;

// playSnd's SCR stock (0x1001BA60 -> 0x10021870), as byte offsets: the item at +0, the bank's rank at +4, the sound's
// source object at +0x28 and the object it follows at +0x2C
constexpr size_t kSoundStockItem = 0x00;
constexpr size_t kSoundStockBankRank = 0x04;
constexpr size_t kSoundStockSource = 0x28;
constexpr size_t kSoundStockPosition = 0x2C;

// The flags handed to the sound helper's play (0x10039F00(list, item, owner, rank, 0, 0xFFFFFFFF, -1, -1, 0)): all
// bits set; the flags go to SND_Play for an untracked list. [I] The meaning of the individual bits isn't traced.
constexpr i64 kSoundPlayAllFlags = 0xFFFFFFFF;

// startFade's SCR stock (0x10022C70, class 0xA423B612), as byte offsets: the way at +0, the colour at +4 and the
// duration at +0x14 (FadeParams::smx, +0xC of the struct, isn't in it)
constexpr size_t kFadeStockWay = 0x00;
constexpr size_t kFadeStockColor = 0x04;
constexpr size_t kFadeStockDuration = 0x14;

}  // namespace

i32 gaoControlFlagSet(ai::Model*, const reflx::MethodParams* methodArguments) {
    // 0x100201C0 {m_objects, m_mode}: mode 0 apply 0 render 0, 1 apply 1 render 1, 2 apply 1 render 0,
    // 3 apply 0 render 1 (another: 0, 0); each object the world has: OBJ_ControlApplySet, then
    // OBJ_ControlRenderSet
    const reflx::View* parameters = methodParams(methodArguments);
    if (!parameters) return 0;

    const i32 mode = parameters->i32Field("m_mode").value_or(0);
    bool apply = false;
    bool render = false;

    switch (mode) {
        case kControlBoth:
            apply = true;
            render = true;
            break;
        case kControlApplyOnly:
            apply = true;
            break;
        case kControlRenderOnly:
            render = true;
            break;
        default:
            break;
    }

    for (OBJ* object : paramObjects(*parameters, "m_objects")) {
        if (!object) continue;

        g_AIFunctionTable->OBJ_ControlApplySet(object, apply ? 1 : 0);
        g_AIFunctionTable->OBJ_ControlRenderSet(object, render ? 1 : 0);
    }

    return 1;
}

namespace {
// 0x10020F40 / 0x10021040 {m_active, m_mdfType, m_mdfRank, m_object}: the object's modifier of that
// type and rank (OBJ_MDFGet, both as i16), its apply (or render) flag set to m_active; 1 when done
i32 mdfFlagSet(const reflx::MethodParams* methodArguments, bool render) {
    const reflx::View* parameters = methodParams(methodArguments);
    if (!parameters) return 0;

    OBJ* object = paramObject(*parameters, "m_object");
    if (!object) return 0;

    // (two-byte fields: read at their width)
    const i64 type = i16(parameters->u32Field("m_mdfType").value_or(0));
    const i64 rank = i16(parameters->u32Field("m_mdfRank").value_or(0));
    MDF* modifier = g_AIFunctionTable->OBJ_MDFGet(object, type, rank);

    if (!modifier) return 0;

    const i64 active = parameters->boolField("m_active").value_or(false) ? 1 : 0;
    if (render)
        g_AIFunctionTable->MDF_ControlRenderSet(modifier, active);
    else
        g_AIFunctionTable->MDF_ControlApplySet(modifier, active);

    return 1;
}
}  // namespace

// 0x10020F40
i32 mdfActive(ai::Model*, const reflx::MethodParams* methodArguments) { return mdfFlagSet(methodArguments, false); }

// 0x10021040
i32 mdfVisible(ai::Model*, const reflx::MethodParams* methodArguments) { return mdfFlagSet(methodArguments, true); }

i32 objMultipleCustomBitsSet(ai::Model*, const reflx::MethodParams* methodArguments) {
    // 0x10021520 {m_objects, m_bitTrue, m_bitFalse}: each object's custom bits |= m_bitTrue, &= ~m_bitFalse
    const reflx::View* parameters = methodParams(methodArguments);
    if (!parameters) return 0;

    const i64 bitsToSet = parameters->i32Field("m_bitTrue").value_or(0);
    const i64 bitsToClear = parameters->i32Field("m_bitFalse").value_or(0);
    for (OBJ* object : paramObjects(*parameters, "m_objects")) {
        if (object) g_AIFunctionTable->OBJ_CustomBitsSet(object, bitsToSet, bitsToClear);
    }

    return 1;
}

i32 teleport(ai::Model*, const reflx::MethodParams* methodArguments) {
    // 0x100230B0 {m_target, m_dest, m_MaxSpeed}: m_target moved to m_dest's position (vt+0x1C), or with
    // m_MaxSpeed > 0 toward it by at most m_MaxSpeed × TIME's dt (0x10029BF0: the move scaled to that
    // length); 1, or 0 without parameters
    const reflx::View* parameters = methodParams(methodArguments);
    if (!parameters) return 0;

    OBJ* target = paramObject(*parameters, "m_target");
    OBJ* dest = paramObject(*parameters, "m_dest");
    if (target && dest) {
        Gear::Vec3 position = dest->posGet();
        const f32 maxSpeed = parameters->f32Field("m_MaxSpeed").value_or(0.0f);
        if (0.0f < maxSpeed) {
            const Gear::Vec3 from = target->posGet();
            Gear::Vec3 toDestination = position - from;
            const f32 maxStep = g_AIFunctionTable->TIME_GetDT() * maxSpeed;
            const f32 distance = std::sqrt(toDestination.x * toDestination.x + toDestination.y * toDestination.y +
                                           toDestination.z * toDestination.z);

            if (maxStep < distance) {
                toDestination = toDestination * (maxStep / distance);
                position = from + toDestination;
            }
        }

        target->posSet(&position);
    }

    return 1;
}

i32 teleportSight(ai::Model*, const reflx::MethodParams* methodArguments) {
    // 0x10023A60 {m_target, m_dest}: m_target at m_dest's position (vt+0x1C), then its axes from m_dest's
    // sight and banking (vt+0x30 with vt+0x2C, vt+0x34). [I] Both taken as there (the original reads them
    // unchecked)
    const reflx::View* parameters = methodParams(methodArguments);
    if (!parameters) return 0;

    OBJ* target = paramObject(*parameters, "m_target");
    OBJ* dest = paramObject(*parameters, "m_dest");
    if (!target || !dest) return 1;

    const Gear::Vec3 position = dest->posGet();
    target->posSet(&position);

    const Gear::Vec3 sight = dest->sightGet();
    const Gear::Vec3 banking = dest->bankingGet();
    target->sightBankingSet(&sight, &banking);

    return 1;
}

i32 teleporter(ai::Model*, const reflx::MethodParams* methodArguments) {
    // 0x10023BA0 {m_Destinations (two), m_WithOrientation, m_ZeroSpeed, m_MaxSpeed}: each of the first two
    // players with an actor (0x102DB610: state 0) to its destination, 1 cm up (DAT_1035C0E8 × 0.01), or
    // with m_MaxSpeed > 0 toward it by at most m_MaxSpeed × TIME's dt; its axes the destination's
    // (m_WithOrientation) or its own (their matrix, vt+0x3C), placed by its actor (0x1025C8C0 with
    // full, m_ZeroSpeed, look, cut)
    const reflx::View* parameters = methodParams(methodArguments);
    if (!parameters) return 0;

    PlayerManager* playerManager = PlayerManager::instance();
    Player* player = playerManager ? playerManager->slot(0) : nullptr;
    if (!player || player->state != 0 || !player->actor) return 1;

    PlayableActor* actor = player->actor;
    const std::vector<OBJ*> destinations = paramObjects(*parameters, "m_Destinations");
    OBJ* dest = destinations.empty() ? nullptr : destinations[0];

    if (!dest) return 1;  // ([I] the original reads a null destination unchecked)

    const Gear::Vec3 destPosition = dest->posGet();
    Gear::Vec3 position{destPosition.x + 0.0f * kTeleporterLift, destPosition.y + 0.0f * kTeleporterLift,
                        destPosition.z + 1.0f * kTeleporterLift};
    const f32 maxSpeed = parameters->f32Field("m_MaxSpeed").value_or(0.0f);

    if (0.0f < maxSpeed) {
        const Gear::Vec3 from = actor->object->posGet();
        Gear::Vec3 toDestination = position - from;
        const f32 maxStep = g_AIFunctionTable->TIME_GetDT() * maxSpeed;
        const f32 distanceSquared =
            toDestination.x * toDestination.x + toDestination.y * toDestination.y + toDestination.z * toDestination.z;

        if (maxStep * maxStep < distanceSquared) {
            const f32 distance = std::sqrt(distanceSquared);
            const Gear::Vec3 direction = distance != 0.0f ? toDestination * (1.0f / distance) : Gear::Vec3{};
            position = from + direction * maxStep;
        }
    }

    Gear::Mat4 matrix;
    (parameters->boolField("m_WithOrientation").value_or(false) ? dest : actor->object)->matrixGetM44(&matrix);
    actor->placeAt(position, axis(matrix, 1), axis(matrix, 2), true,
                   parameters->boolField("m_ZeroSpeed").value_or(false), true, true);

    return 1;
}

i32 duplicateObj(ai::Model*, const reflx::MethodParams* methodArguments) {
    // 0x1001FA60 {m_dup, m_where, m_dupObj, m_offset, m_how, m_hierarchyWithWhere}: a copy of m_dup at
    // m_where's position plus m_offset in m_where's axes (vt+0x50), its axes from m_where's banking and
    // sight (vt+0x38), rendered and applied with m_how (else neither), a child of m_where with
    // m_hierarchyWithWhere; the copy kept as m_dupObj (the trigger's decoded struct, +0x78). Whether a
    // copy was made
    const reflx::View* parameters = methodParams(methodArguments);
    const ai::Trigger* trigger = ai::Trigger::from(methodArguments);
    if (!parameters || !trigger) return 0;

    OBJ*& madeCopy = trigger->state<OBJ*>([] { return static_cast<OBJ*>(nullptr); });
    madeCopy = nullptr;
    OBJ* where = paramObject(*parameters, "m_where");
    if (where) {
        const Gear::Vec3 offset = parameters->vec3Field("m_offset").value_or(Gear::Vec3{});
        Gear::Mat4 matrix;
        where->matrixGetM44(&matrix);

        const Gear::Vec3 xAxis = axis(matrix, 0);
        const Gear::Vec3 yAxis = axis(matrix, 1);
        const Gear::Vec3 zAxis = axis(matrix, 2);
        const Gear::Vec3 wherePosition = where->posGet();
        Gear::Vec3 position{xAxis.x * offset.x + yAxis.x * offset.y + zAxis.x * offset.z,
                            xAxis.y * offset.x + yAxis.y * offset.y + zAxis.y * offset.z,
                            xAxis.z * offset.x + yAxis.z * offset.y + zAxis.z * offset.z};

        position = position + wherePosition;
        OBJ* original = paramObject(*parameters, "m_dup");
        madeCopy = original ? g_AIFunctionTable->OBJ_DuplicatePosSet(original, &position) : nullptr;
        if (madeCopy) {
            const Gear::Vec3 banking = where->bankingGet();
            const Gear::Vec3 sight = where->sightGet();
            madeCopy->bankingSightSet(&banking, &sight);  // vt+0x38
            const bool shown = parameters->i32Field("m_how").value_or(0) != 0;
            g_AIFunctionTable->OBJ_ControlRenderSet(madeCopy, shown ? 1 : 0);
            g_AIFunctionTable->OBJ_ControlApplySet(madeCopy, shown ? 1 : 0);

            // (an int)
            if (parameters->i32Field("m_hierarchyWithWhere").value_or(0) != 0) {
                g_AIFunctionTable->OBJ_HieSetFather(madeCopy, where);
            }
        }
    }

    return madeCopy ? 1 : 0;
}

i32 playSnd(ai::Model* instance, const reflx::MethodParams* methodArguments) {
    // 0x1001BA60 -> 0x10021870: the SCR struct path reads {item, bankRank, ..., source,
    // position} at word offsets 0, 1, 10 and 11. The Trigger reflection path below uses the
    // same sound helper. Both return 0, including a missing source.
    if (const auto stock = methodStock(methodArguments); !stock.empty()) {
        auto* self = dynamic_cast<TriggerExec*>(instance);
        OBJ* source = stockObject(stock, kSoundStockSource);
        if (!self || !source) return 0;

        self->sounds().init(source);
        self->soundList() = SoundInstanceList{{-1}, -1};
        OBJ* position = stockObject(stock, kSoundStockPosition);
        self->sounds().play(self->soundList(), i32(stockWord(stock, kSoundStockItem)), position ? position : source,
                            i32(stockWord(stock, kSoundStockBankRank)), false, kSoundPlayAllFlags, -1, -1, 0);

        return 0;
    }

    // 0x10021870 {m_objSnd, m_objPositionSnd, m_indice, m_sndbnk_id}: the instance's sound helper (+0x70)
    // on m_objSnd (0x10039B30), its list (+0x7C) untracked (0x10039B10), item m_indice of the kit of rank
    // m_sndbnk_id played following m_objPositionSnd (else m_objSnd) (0x10039F00(list, item, owner, rank,
    // 0, 0xFFFFFFFF, -1, -1, 0)); always 0
    auto* self = dynamic_cast<TriggerExec*>(instance);
    const reflx::View* parameters = methodParams(methodArguments);
    if (!self || !parameters) return 0;

    OBJ* sound = paramObject(*parameters, "m_objSnd");
    if (!sound) return 0;

    self->sounds().init(sound);
    self->soundList() = SoundInstanceList{{-1}, -1};
    OBJ* owner = paramObject(*parameters, "m_objPositionSnd");
    if (!owner) owner = sound;

    self->sounds().play(self->soundList(), parameters->i32Field("m_indice").value_or(0), owner,
                        parameters->i32Field("m_sndbnk_id").value_or(0), false, kSoundPlayAllFlags, -1, -1, 0);

    return 0;
}

i32 startFade(ai::Model*, const reflx::MethodParams* methodArguments) {
    // 0x10022C70: the trigger's rabbids::FadeParams (from the SCR stock, 0xA423B612: its word 0 the way,
    // +0x14 the duration, word 1 the colour), to the SFX manager's fade (the AI manager's +0x4C,
    // 0x1028E960); 1. (The tools' flow log notes it.)
    FadeParams fade;
    if (const auto stock = methodStock(methodArguments); !stock.empty()) {
        fade.way = i32(stockWord(stock, kFadeStockWay));
        fade.duration = stockFloat(stock, kFadeStockDuration);
        fade.color = i32(stockWord(stock, kFadeStockColor));
        fade.smx = -1;  // [I] +0xC isn't written on this path (the stack's): none taken (T166)
    } else if (const reflx::View* parameters = methodParams(methodArguments)) {
        fade = FadeParams::read(*parameters);
    } else {
        return 0;
    }

    FlowEvent event{FlowEvent::kNote};
    std::snprintf(event.text, sizeof(event.text), "fade way %d duration %.2f colour %d sound %d", fade.way,
                  fade.duration, fade.color, fade.smx);
    flowLogAdd(event);
    if (SFXManager* sfx = SFXManager::instance()) sfx->fade(fade);

    return 1;
}

}  // namespace exec

}  // namespace sharedLib

// sharedLib::TriggerExec's execs on the physics bodies of the level's objects: a linear impulse (the
// Circus crowd's throws, docs/gameplay/flow/scripts.md 2).
namespace sharedLib {

using namespace Rabbids;

namespace exec {

namespace {
// The SCR stock (0x1001EEA0): the pivot flag at +0, the shape at +4, the object at +0x28, the offset at
// +0x50 and the impulse at +0x5C
constexpr size_t kStockPivot = 0x00, kStockShape = 0x04, kStockObject = 0x28, kStockOffset = 0x50;
constexpr size_t kStockImpulse = 0x5C;
constexpr i64 kMotionModifier = 0x44;  // OBJ_MDFGet's class of the MOTION modifier

// Three consecutive floats of the stock at byte offset `at`
Gear::Vec3 stockVector(std::span<const u8> stock, size_t at) {
    return {stockFloat(stock, at), stockFloat(stock, at + 4), stockFloat(stock, at + 8)};
}
}  // namespace

i32 addLinearImpulse(ai::Model*, const reflx::MethodParams* methodArguments) {
    // 0x1001B400 -> 0x1001EEA0, AddLinearImpulseParam (class 0x33635297: m_objImpulse +0,
    // m_useObjectPivot +8, m_offset +0xC, m_impulsion +0x18, m_shapeId +0x24); the SCR stock's fields, else the
    // trigger's struct; 0 without parameters. The object's MOTION modifier (class 0x44, rank 0) and
    // its body number m_shapeId (the entity's vt+0x28); a static body, or none, gives 0. Otherwise the
    // impulse is applied at a point (vt+0x34(impulse, point, 1, 1, 1): scaled as a shot's, the point
    // moved towards the centre of mass, the body woken): the point is the body's world centre of mass
    // (vt+0x5C) or, with m_useObjectPivot, the object's position, plus m_offset; and the impulse m_impulsion
    // goes through the object's matrix as 0x100247F0 does (its components along the matrix's axes).
    // 1 when applied.
    OBJ* object = nullptr;
    bool useObjectPivot = false;
    Gear::Vec3 offset;
    Gear::Vec3 impulsion;
    i32 shape = 0;

    if (const auto stock = methodStock(methodArguments); !stock.empty()) {
        object = stockObject(stock, kStockObject);
        useObjectPivot = stockWord(stock, kStockPivot) != 0;
        shape = i32(stockWord(stock, kStockShape));
        offset = stockVector(stock, kStockOffset);
        impulsion = stockVector(stock, kStockImpulse);
    } else {
        const reflx::View* parameters = methodParams(methodArguments);
        if (!parameters) return 0;

        object = paramObject(*parameters, "m_objImpulse");
        const bool pivotBool = parameters->boolField("m_useObjectPivot").value_or(false);
        useObjectPivot = parameters->i32Field("m_useObjectPivot").value_or(pivotBool ? 1 : 0) != 0;
        shape = parameters->i32Field("m_shapeId").value_or(0);
        offset = parameters->vec3Field("m_offset").value_or(Gear::Vec3{});
        impulsion = parameters->vec3Field("m_impulsion").value_or(Gear::Vec3{});
    }

    if (!object || !g_physics_Interface) return 0;

    MDF* motion = g_AIFunctionTable->OBJ_MDFGet(object, kMotionModifier, 0);
    if (!motion) return 0;

    physics::Entity* entity = g_physics_Interface->entityGet(motion);

    // [I] The DLL indexes the entity's bodies without a check; a missing entity or shape is skipped here
    if (!entity || shape < 0 || u32(shape) >= entity->bodyCountGet()) return 0;

    physics::Body* body = entity->bodyGet(u32(shape));
    if (!body || body->staticIs()) return 0;

    Gear::Vec3 point;
    if (useObjectPivot) {
        point = object->posGet();
    } else {
        body->worldCenterOfMassGet(&point);
    }

    point = point + offset;

    Gear::Mat4 frame;
    object->matrixGetM44(&frame);
    const Gear::Vec3 impulse = vecInFrame(frame, impulsion);  // 0x100247F0
    body->impulseApplyAt(&impulse, &point, true, true, true);

    return 1;
}

}  // namespace exec

}  // namespace sharedLib

// sharedLib::TriggerExec's Exec_SendPaf (docs/gameplay/flow/scripts.md 2, Exec_SendPaf; docs/gameplay/
// zombie_types.md 12.1): a script sends damage messages (pafs) to the objects it names or to those a
// zone or a sphere around its sender holds. The data's six calls are all mode 2: M15's SEQ_OnFire and
// SEQ_Default($DA9)_1 (the Front Gates' fire, type 0x200: a burn) and M04-M05's WP_SendFire_Helico.
namespace sharedLib {

using namespace Rabbids;

namespace exec {

namespace {

// SendPafParam's m_Mode (0x10022130)
constexpr i32 kModeTargets = 0;
constexpr i32 kModeMotionSphere = 1;
constexpr i32 kModeZoneOverlap = 2;

// A negative count of targets becomes 0x28 (0x10022130's clamp of both max-target fields)
constexpr i32 kDefaultMaxTargets = 0x28;

// FUN_102DB610 asked for two players, from the four slots
constexpr u32 kPlayerSlots = 4;
constexpr size_t kMaxPlayersHit = 2;

// The component class of a zone (ZDE) modifier, for OBJ_MDFGet (zoneOverlap, the sender's first zone)
constexpr i64 kZoneModifier = 0x13;

// DAT_1035C0E8: the paf's direction, always the world's up
constexpr Gear::Vec3 kUp{0.0f, 0.0f, 1.0f};

// What every paf of one run shares (the decoded SendPafParam, clamped)
struct Send {
    i32 damageType = 0;        // m_damageType: the paf's type (0x200: a burn)
    f32 damage = 0.0f;         // m_damage, below 0 becomes 0
    Entity* sender = nullptr;  // the sender object's rabbids::Entity (0x1001AF10)
    Gear::Vec3 position;       // the sender object's position, else zero
    std::vector<OBJ*> excluded;  // m_AOEMotion_excludedList (modes 1 and 2)
};

// 0x10010780 on the object's rank-0 modifier: the paf's type is m_damageType, its direction DAT_1035C0E8,
// its impulse 0, no weapon (-1), a default body part (0x1001D380(0))
void send(const Send& shared, OBJ* target) {
    MDF* modifier = g_AIFunctionTable->OBJ_MdfByRankGet(target, 0);
    pafMessageSend(modifier, u32(shared.damageType), kUp, shared.damage, 0.0f, shared.sender, shared.position, -1, 0, 0,
                   DamageInfoBodyPart{}, nullptr);
}

// The excluded list (modes 1 and 2): an entry is the object itself, or an object whose rabbids::Puppet is of
// the same class as the candidate's (the class hashes at vt+0x20; [I] the C++ types here)
bool excluded(const Send& shared, OBJ* candidate) {
    for (OBJ* entry : shared.excluded) {
        if (entry == candidate) return true;

        const Puppet* entryPuppet = entry ? instanceOf<Puppet>(entry) : nullptr;
        const Puppet* candidatePuppet = instanceOf<Puppet>(candidate);
        if (entryPuppet && candidatePuppet && typeid(*entryPuppet) == typeid(*candidatePuppet)) return true;
    }

    return false;
}

void targets(const Send& shared, const std::vector<OBJ*>& list) {
    // Mode 0: each named object. One without a rabbids::Puppet (0x10140E70) gets the paf; a survivor's puppet
    // (rabbids::HumanPuppet, hash 0xFF9082F9) sends it to the first two players' first-person puppets instead,
    // whichever survivor it was; any other puppet (a zombie's) gets none
    for (OBJ* object : list) {
        if (!object) continue;  // [I] the original hands the null object to OBJ_MdfByRankGet

        const Puppet* puppet = instanceOf<Puppet>(object);
        if (!puppet) {
            send(shared, object);
            continue;
        }

        if (!dynamic_cast<const HumanPuppet*>(puppet)) continue;

        PlayerManager* manager = PlayerManager::instance();
        size_t hit = 0;
        for (u32 slot = 0; manager && slot < kPlayerSlots && hit < kMaxPlayersHit; ++slot) {
            Player* player = manager->player(slot);
            if (!player || player->state != 0 || !player->actor) continue;

            ++hit;
            Puppet* actorPuppet = player->actor->puppet();
            Puppet* first = actorPuppet ? actorPuppet->puppetOfKind(0) : nullptr;
            if (first) send(shared, first->object);
        }
    }
}

void motionSphere(const Send& shared, OBJ* senderObject, f32 radius, i32 maxTargets) {
    // Mode 1: the objects whose bodies a sphere of m_AOEMotion_Radius around the sender holds (the default
    // mask, the sender's own bodies ignored; 0x1001CE80 makes the query, 0x100244C0 runs it with the world 0
    // and the count), the paf sent once per returned hit
    physics::Interface& physicsInterface = *g_physics_Interface;
    physics::QueryParams* params = physicsInterface.queryParamsNew();
    physics::Sphere* sphere = physicsInterface.sphereNew();
    const Gear::Vec3 centre = senderObject->posGet();

    sphere->set(&centre, radius);
    params->ignoreObject(senderObject);
    sphere->commit();
    params->commit();
    physics::Result* result =
        physicsInterface.overlapSphereWorld(0, physicsInterface.worldGet(0), sphere, maxTargets, params);
    physicsInterface.queriesRun(0);
    for (i32 i = 0; result && i < result->countGet(); ++i) {
        OBJ* object = result->hitGet(i)->objectGet();
        if (excluded(shared, object)) continue;

        send(shared, object);
    }

    if (result) physicsInterface.resultRelease(result);
    physicsInterface.queryParamsRelease(params);
    physicsInterface.sphereRelease(sphere);
}

void zoneOverlap(const Send& shared, OBJ* senderObject, i32 maxTargets) {
    // Mode 2: the objects the sender's first ZDE zone overlaps (ZDE_OverlapSnPBvBvGetAllObj, no filter set: a
    // sender without a zone sends nothing, m_AOEZDE_MaxTargets of them at most). The excluded list read is the
    // motion one (+0x2C): m_AOEZDE_excludedList (+0x40) is read by nothing
    const ai::AIFunctionTable& table = *g_AIFunctionTable;
    MDF* zone = table.OBJ_MDFGet(senderObject, kZoneModifier, 0);
    if (!zone || maxTargets <= 0) return;

    std::vector<OBJ*> found(size_t(maxTargets), nullptr);
    const i64 count = table.ZDE_OverlapSnPBvBvGetAllObj(zone, found.data(), maxTargets);
    for (i64 i = 0; i < count; ++i) {
        if (excluded(shared, found[size_t(i)])) continue;

        send(shared, found[size_t(i)]);
    }
}

}  // namespace

i32 sendPaf(ai::Model*, const reflx::MethodParams* methodArguments) {
    // 0x1001BBE0 -> 0x10022130 {m_SenderPaf, m_damage, m_damageType, m_Mode, m_targets, m_AOEMotion_Radius,
    // m_AOEMotion_MaxTargets, m_AOEMotion_excludedList, m_AOEZDE_MaxTargets, m_AOEZDE_excludedList}
    // (SendPafParam 0x29290E4E, 0x50 bytes; 0x1001A600). Only the trigger's struct is read: the SCR stock
    // (0xA423B612) does nothing. Always 0
    const reflx::View* parameters = methodParams(methodArguments);
    if (!parameters) return 0;

    Send shared;
    shared.damageType = parameters->i32Field("m_damageType").value_or(0);
    shared.damage = parameters->f32Field("m_damage").value_or(0.0f);
    if (shared.damage < 0.0f) shared.damage = 0.0f;

    f32 radius = parameters->f32Field("m_AOEMotion_Radius").value_or(0.0f);
    if (radius < 0.0f) radius = 0.0f;

    i32 motionMax = parameters->i32Field("m_AOEMotion_MaxTargets").value_or(0);
    if (motionMax < 0) motionMax = kDefaultMaxTargets;

    i32 zoneMax = parameters->i32Field("m_AOEZDE_MaxTargets").value_or(0);
    if (zoneMax < 0) zoneMax = kDefaultMaxTargets;

    shared.excluded = paramObjects(*parameters, "m_AOEMotion_excludedList");

    // The sender: its position and its entity, both only when its reference is valid (else zero and none)
    OBJ* senderObject = paramObject(*parameters, "m_SenderPaf");
    if (senderObject) {
        shared.sender = instanceOf<Entity>(senderObject);
        shared.position = senderObject->posGet();
    }

    switch (parameters->i32Field("m_Mode").value_or(0)) {
        case kModeTargets:
            targets(shared, paramObjects(*parameters, "m_targets"));
            break;
        case kModeMotionSphere:
            if (senderObject) motionSphere(shared, senderObject, radius, motionMax);
            break;
        case kModeZoneOverlap:
            if (senderObject) zoneOverlap(shared, senderObject, zoneMax);
            break;
        default:
            break;
    }

    return 0;
}

}  // namespace exec

}  // namespace sharedLib

// sharedLib::TriggerExec's execs on the zombies' world: a scripted point of interest the zombies
// perceive, and the profile's friend-zombie permission (docs/gameplay/flow/scripts.md 2;
// docs/gameplay/zombies.md 5.8).
namespace sharedLib {

using namespace Rabbids;

namespace exec {

namespace {
// What the trigger's parameters (class 0x4C271BA8, sharedLib::TriggerExec::ZombieInterestingPoint, 0x20
// bytes, decoded once into the trigger, FUN_1001AB00) keep: m_StimulusType +0, m_LifeTime +4, m_Radius
// +8, m_Priority +0xC, m_CanBeReUse +0x10 (read, never used), m_Source +0x14, m_Followsource +0x1C,
// m_HasBeenUsed +0x1D, which the method writes back
struct InterestingPoint {
    u32 type = 0;
    f32 life = 0;
    f32 radius = 0;
    i32 priority = 0;
    bool follow = false;
    bool used = false;
};
}  // namespace

i32 activatorAddInterestingPointForZombie(ai::Model*, const reflx::MethodParams* methodArguments) {
    // 0x1001B250 -> 0x1001E780: the trigger's struct (a cue stock, param[2] 0xA423B612, has a branch
    // here too, but no SCR rule or event cue calls this method: not mirrored); 0 without parameters,
    // and always 0 otherwise. The first run puts a stimulus on the interest manager (0x10295490:
    // at the source's position, life m_LifeTime, line-of-sight and path radii both m_Radius, priority,
    // the follow flag, the source as its emitter, no addressee) and marks the struct used; a later run
    // keeps it used while the manager still holds a stimulus of that source and type (0x10296000) and
    // clears it otherwise, so the next run adds it again. [I] The DLL reads the position of a null source
    // (OBJ_PosGet of 0): nothing is done here without one.
    const reflx::View* parameters = methodParams(methodArguments);
    const ai::Trigger* trigger = ai::Trigger::from(methodArguments);
    if (!parameters || !trigger) return 0;

    InterestingPoint& kept = trigger->state<InterestingPoint>([parameters] {
        InterestingPoint decoded;
        decoded.type = u32(parameters->i32Field("m_StimulusType").value_or(0));
        decoded.life = parameters->f32Field("m_LifeTime").value_or(0.0f);
        decoded.radius = parameters->f32Field("m_Radius").value_or(0.0f);
        decoded.priority = parameters->i32Field("m_Priority").value_or(0);
        decoded.follow = parameters->boolField("m_Followsource").value_or(false);
        decoded.used = parameters->boolField("m_HasBeenUsed").value_or(false);

        return decoded;
    });

    InterestingPoint point = kept;
    OBJ* source = paramObject(*parameters, "m_Source");
    InterestManager* interest = InterestManager::instance();

    if (!source || !interest) return 0;

    if (!point.used) {
        Gear::Vec3 position;
        g_AIFunctionTable->OBJ_PosGet(source, &position);
        interest->emit(position, point.life, point.radius, point.radius, point.priority, point.follow, source,
                       point.type, nullptr);
        point.used = true;
    } else if (!interest->exists(source, point.type)) {
        point.used = false;
    }

    kept.used = point.used;
    return 0;
}

i32 allowFriendZombies(ai::Model*, const reflx::MethodParams*) {
    // 0x1001B490 -> 0x1001F490: the game object's save manager (+0xA4) gets its profile's
    // allowFriendZombies set (0x101BB520); 1
    if (Universe* universe = Universe::instance()) universe->saves().allowFriendZombiesSet();
    return 1;
}

}  // namespace exec

}  // namespace sharedLib
