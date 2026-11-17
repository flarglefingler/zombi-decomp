#include "Rabbids/Weapons/DamageInfo.h"

#include <algorithm>

#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Reflection/Reflection.h"

// DamageInfo (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   DamageInfo.cpp                                (no class of its own)
//   attack_type.cpp                               (no class of its own)

namespace Rabbids {

namespace {

// DAT_1035C364's list: 12-byte records {the target modifier, the instance, its method}
struct Listener {
    MDF* target = nullptr;
    ai::Model* instance = nullptr;
    PafCallback callback = nullptr;
};

std::vector<Listener>& listeners() {
    static std::vector<Listener> l;
    return l;
}

// The list as one of the engine's users (its vtable 0x1031AF00)
class Users final : public LyNUser {
public:
    // vt+0xC (0x10010BC0), event 4: the world's reinit empties the list (the instances' resets and inits,
    // which run after, put their records back: an AI_MineTrap's reset adds one at each reset)
    void worldReinitBegin() override { listeners().clear(); }

    // vt+0x30 (0x10010BD0), event 0x8000000: every record of the destroyed modifier taken out, each
    // replaced by the last one (which is then checked in its place)
    void modifierDestroyed(MDF* modifier) override {
        std::vector<Listener>& l = listeners();
        for (size_t i = 0; i < l.size();) {
            if (l[i].target != modifier) {
                ++i;
                continue;
            }

            l[i] = l.back();
            l.pop_back();
        }
    }
};

Users& users() {
    static Users u;
    return u;
}

std::vector<DamageInfo>& sent() {
    static std::vector<DamageInfo> s;
    return s;
}

}  // namespace

Entity* EntityHandle::get() const {
    // 0x102A6CC0: the null handle (DAT_1035B3F8 / FC) gives none; else the entity while its
    // object's reference resolves. (A network game asks gamenet's interface: not single player.)
    if (!ref && !entity) return nullptr;
    return ref && g_AIFunctionTable->SCR_ObjRefResolve(ref) ? entity : nullptr;
}

void pafListenerAdd(MDF* target, ai::Model* instance, PafCallback callback) {
    // 0x100106E0: appended
    listeners().push_back({target, instance, callback});
}

void pafListenersRegister() {
    // 0x1000ED60: (g_LyNUserManagerInterface vt+0xC)(DAT_1035C364, 0x8000004)
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->userAdd(&users(), 0x8000004);
}

size_t pafListenerCount(MDF* target, ai::Model* instance, PafCallback callback) {
    size_t n = 0;
    for (const Listener& r : listeners())
        if (r.target == target && r.instance == instance && r.callback == callback) ++n;
    return n;
}

void pafListenerRemove(MDF* target, ai::Model* instance, PafCallback callback) {
    // 0x10010840: the first record equal to {target, instance, method} (0x10010420) erased
    std::vector<Listener>& l = listeners();
    auto it = std::find_if(l.begin(), l.end(), [&](const Listener& r) {
        return r.target == target && r.instance == instance && r.callback == callback;
    });

    if (it != l.end()) l.erase(it);
}

void pafMessageSend(MDF* target, u32 type, Gear::Vec3 dir, f32 damage, f32 impulse, Entity* sender, Gear::Vec3 pos,
                    i32 weaponType, i32 f2C, i32 f30, const DamageInfoBodyPart& part, OBJRef* f50) {
    // 0x10010780 -> 0x10010500: the message (its records the one part), the sender's handle
    // (0x1025C820: 0x10259B20 when there's one)
    DamageInfo paf;
    paf.target = target;
    paf.type = type;
    paf.dir = dir;
    paf.damage = damage;
    paf.impulse = impulse;
    paf.pos = pos;
    paf.weaponType = weaponType;
    paf.f2C = f2C;
    paf.f30 = f30;
    if (sender) paf.sender = sender->handle();
    paf.parts.push_back(part);
    paf.f50 = f50;
    sent().push_back(paf);

    // Every listener of that modifier, the list's count read again each time
    for (size_t i = 0; i < listeners().size(); i++) {
        const Listener r = listeners()[i];
        if (r.target == target) r.callback(r.instance, paf);
    }
}

std::vector<DamageInfo> pafsTake() {
    std::vector<DamageInfo> s = std::move(sent());
    sent().clear();
    return s;
}

AttackType::AttackType(const reflx::View& values) {
    // 0x1004D5C0's fields
    Tuning t(values, "rabbids::AttackType");
    shootAnimTimerBeforeSkip = t.f("m_ShootAnimTimer_BeforeSkip");
    shootAnimTimerBeforeSkipWithPerk = t.f("m_ShootAnimTimer_BeforeSkip_WithPerk");
    firingAnimationSpeed = t.f("m_Firing_AnimationSpeed");
    reloadingDuration = t.f("m_Reloading_Duration");
    reloadingAnimationSpeed = t.f("m_Reloading_AnimationSpeed");
    chargingDuration = t.f("m_Charging_Duration");
    shootIsContinue = t.b("m_ShootIsContinue");
    damageCoefByDistance = curveGet(t.key("m_Damage_CoefByDistance"));
    damageNormal = t.f("m_Damage_Normal");
    damageNormalPerk = t.f("m_Damage_Normal_Perk");
    penetrationReduction = t.f("m_Damage_PenetrationPercentReductionAfterFirst");
    physicsImpulse = t.f("m_PhysicsImpulse");
}

}  // namespace Rabbids
