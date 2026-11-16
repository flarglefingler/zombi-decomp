#include "Rabbids/Weapons/Weapon_Entity/weapon_entity_hand_to_hand.h"

#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Entity/actor.h"
#include "Rabbids/Zombies/BunnyPuppet/bunny_puppet.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Puppet/human_puppet.h"
#include "Rabbids/Math/curves.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Library/random.h"
#include "Rabbids/Effects/sfx_manager.h"
#include "Rabbids/Library/tuning.h"
#include "Rabbids/Weapons/weapon_puppet.h"

namespace rabbids {

namespace {
constexpr i64 kVisual = 3, kZone = 0x13;
constexpr i32 kStrike = 0x28, kStrikeWin = 0x29, kStrikeFront = 0x37, kStrikeFrontWin = 0x38;
}  // namespace

Weapon_Entity_HandToHand::Weapon_Entity_HandToHand(const reflx::View& values)
    : Weapon_Entity(values.base("rabbids::Weapon_Entity"), kClassName) {
    // 0x10065740 (the sphere cast's and the debug fields aren't read: the sphere sweep isn't mirrored)
    Tuning t(values, kClassName);
    m_Paf_MaxTargets = t.i("m_Paf_MaxTargets");
    m_Effect_PafImpulse = t.f("m_Effect_PafImpulse");
    m_CapsuleCast_Radius = t.f("m_CapsuleCast_Radius");
    m_CapsuleCast_Length = t.f("m_CapsuleCast_Length");
    for (size_t i = 0; i < 2 && i < values.arraySize("m_Strain_AnimSpeedRatioCurve"); i++)
        m_Strain_AnimSpeedRatioCurve[i] = curveGet(values.keyElement("m_Strain_AnimSpeedRatioCurve", i).value_or(0));
    m_Strain_AnimStaminaFactorCurve = curveGet(t.key("m_Strain_AnimStaminaFactorCurve"));
    m_Attack_Push = AttackType(values.structField("m_Attack_Push"));
}

void Weapon_Entity_HandToHand::init() {
    // 0x100683F0
    Weapon_Entity::init();  // 0x10059B80
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zone_ = ai.OBJ_MDFGet(object, kZone, 0);  // +0x740
    if (zone_) ai.MDF_ControlApplySet(zone_, 1);
    lastMatrix_ = core::Mat4::identity();  // +0x744..+0x780 (FUN_10048FB0's)
    lastValid_ = false;                    // +0x784 = 0, +0x785 = 1
    missAllowed_ = true;
    wallAllowed_ = true;                   // +0x786

    // The visual variant: the bat's (type 6) the online unlock's (0x102DC9D0(1)), [I] 0; the others
    // 0. Of the weapon puppet's object's visuals (else the entity's), only that one renders
    variant_ = 0;
    Puppet* p = puppet_ ? puppet_->puppetOfKind(0) : nullptr;
    OBJ* o = p ? p->object : object;
    for (i64 i = 0; i < ai.OBJ_MdfCountGet(o); i++)
        if (MDF* v = ai.OBJ_MDFGet(o, kVisual, i)) ai.MDF_ControlRenderSet(v, i == variant_ ? 1 : 0);
}

void Weapon_Entity_HandToHand::armedBy(Entity* owner) {
    // 0x10065A90
    owner_ = owner;
    machine_.dispatch(7);
    holder_ = owner;
}

void Weapon_Entity_HandToHand::disarmed() {
    // 0x10065AC0
    machine_.dispatch(8);
    owner_ = nullptr;
    holder_ = nullptr;
}

void Weapon_Entity_HandToHand::attachTo(Puppet* holder) {
    // 0x10068360
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!holder) {
        ai.OBJ_HieResetFather(object);
        followModeSet(0);  // vt+0xD4 (0x1006D420: 0)
        return;
    }

    Entity* actor = holder->entity();  // the holder's +0xBC
    if (!actor) {
        followModeSet(2);
        return;
    }

    ai.OBJ_RejoinAndOrient(object, actor->object);
    ai.OBJ_HieSetFather(object, actor->object);
    followModeSet(3);
}

const AttackType& Weapon_Entity_HandToHand::attack(i32 index) const {
    // 0x10065EE0
    if (index == 1) return m_Attack_Push;
    return Weapon_Entity::attack(index);
}

i32 Weapon_Entity_HandToHand::shootAction(i32 index) {
    // 0x10065F00
    if (index != 0) return -1;
    if (!owner_) return kStrike;
    Puppet* p = owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr;
    if (!p) return kStrike;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The view's pitch (vt+0x104: the first person's 0x10076680, +0x6A0; the third person's
    // 0x1007EE90, +0x6EC; another puppet's 0x1005E860, 0)
    const auto* human = dynamic_cast<const HumanPuppet*>(p);
    if (!((human ? human->pitch() : 0.0f) < -0.5f)) return kStrike;
    ai.SCR_AddFilter(0x10000, 0x13, 0, 0, 0);
    ai.SCR_AddFilter(0x90001, 0xD, 0, 0, 0);
    ai.SCR_AddFilter(0xA0000, i64(reinterpret_cast<intptr_t>(object)), i64(reinterpret_cast<intptr_t>(p->object)), 0,
                     0);
    OBJ* found[5] = {};
    const i64 n = zone_ ? ai.ZDE_OverlapSnPBvBvGetAllObj(zone_, found, 5) : 0;
    for (i64 i = 0; i < n; i++) {
        const BunnyPuppet* z = instanceOf<BunnyPuppet>(found[i]);  // 0x1002DCE0
        if (z && !z->category(0)) return kStrikeFront;
    }

    return kStrike;
}

f32 Weapon_Entity_HandToHand::actionSpeed(i32 action, f32 ratio, f32 strain) {
    // 0x10068270
    i32 k;
    if (action == kStrike || action == kStrikeWin)
        k = 0;
    else if (action == kStrikeFront || action == kStrikeFrontWin)
        k = 1;
    else
        return -1.0f;
    MathCurve* c = m_Strain_AnimSpeedRatioCurve[k];
    if (!c) return -1.0f;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const f32 s = ai.MTH_FloatCurve(c, ratio);
    if (m_Strain_AnimStaminaFactorCurve)
        return ai.MTH_FloatCurve(m_Strain_AnimStaminaFactorCurve, strain) * (s - 1.0f) + 1.0f;

    return (s - 1.0f) * strain + 1.0f;
}

void Weapon_Entity_HandToHand::shootingEnter(f32 dt) {
    // 0x100660D0
    Weapon_Entity::shootingEnter(dt);  // 0x10055620
    missAllowed_ = true;
    wallAllowed_ = true;
    entitiesThisShot_ = 0;
}

bool Weapon_Entity_HandToHand::shotHits(WeaponHits& hits) {
    // 0x100676D0
    if (attackIndex_ != 1) return capsuleHits(hits);
    return pushHits(hits);
}


bool Weapon_Entity_HandToHand::pafSend(const WeaponPafRecord& record) {
    // 0x10065AF0: the paf's origin (+0x554): the entity's object's position, 1.2 m along its banking
    // (vt+0x34)
    const core::Vec3 here = object->posGet(), up = object->bankingGet();
    shotPos_ = {here.x + up.x * 1.2f, here.y + up.y * 1.2f, here.z + up.z * 1.2f};
    Entity* target = record.entity;
    if (!target) {
        // A miss on the environment: once a shot (+0x785), the impact's effect and sound (0x1028E1F0
        // on the AI manager's +0x4C, the SFX manager: no object, the record's position, normal and
        // material, the weapon's type +0x278; docs/gameplay/gore.md 6.2)
        if (missAllowed_) {
            if (SFXManager* sfx = SFXManager::instance())
                sfx->impact(nullptr, record.position, record.normal, i32(record.material), m_WeaponType);
            missAllowed_ = false;
        }

        return true;
    }

    // The target's modifier: its puppet's object's (vt+0x94(0)), else its own, rank 0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Puppet* p0 = target->puppet() ? target->puppet()->puppetOfKind(0) : nullptr;
    MDF* mdf = ai.OBJ_MdfByRankGet(p0 ? p0->object : target->object, 0);
    f32 damage = attack_->damageNormal;

    if (attack_->damageCoefByDistance) {
        const f32 dx = record.position.x - shotPos_.x, dy = record.position.y - shotPos_.y,
                  dz = record.position.z - shotPos_.z;
        damage = ai.MTH_FloatCurve(attack_->damageCoefByDistance, std::sqrt(dx * dx + dy * dy + dz * dz)) * damage;
    }

    DamageInfoBodyPart part = record.part;  // FUN_10010600
    Entity* actor = target->actorGet();  // vt+0xAC
    const bool zombie = actor && actor->enemyPuppet();  // vt+0xA4

    if (attackIndex_ == 0) {
        if (zombie) {
            // The head, always (body part 6)
            part.flags = u16((part.flags & 7) | 0x30);

            // Unless a special zombie (0x10054120 on the actor, 0x10065CB2): the critical
            // (0x10053AA0) into a bonus of 0 added
            const auto* z = dynamic_cast<const BunnyActor*>(actor);
            if (!(z && z->special())) {
                f32 bonus = 0.0f;
                critical(record.position, &bonus);
                damage = bonus + damage;
            }
        }
    } else if (zombie && (part.flags & 0xFFF8) == 0x30) {
        part.flags = u16(part.flags & 7);
    }

    // 0x10010780: the projectile type, the owner's sight (its object's vt+0x2C), the damage, the
    // primary attack's impulse (+0x1E0), the owner, where, the weapon type
    const core::Vec3 dir = owner_ ? owner_->object->sightGet() : core::Vec3{};
    pafMessageSend(mdf, m_Projectile_Type, dir, damage, attackPrimary_.physicsImpulse, owner_, record.position,
                   m_WeaponType, 0, 0, part, nullptr);

    return true;
}

}  // namespace rabbids
