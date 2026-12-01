#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Coop/CoopLink.h"

#include <algorithm>

#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Reflection/Reflection.h"

// DamageInfo.cpp: the damage message (the "paf") and the weapon attack record.
//   the paf listeners   the list of {modifier, instance, method} records, pafListenerAdd / pafListenerRemove, and
//                       pafMessageSend, which builds a DamageInfo and hands it to every listener of the modifier
//                       (docs/gameplay/melee.md 5.2); the list is one of the engine's users (Users)
//   AttackType          (rabbids::AttackType) what one attack of a weapon does, read from its reflected fields
//                       (docs/gameplay/melee.md 2.2)
// Was: DamageInfo.cpp (originally paf.cpp), attack_type.cpp.

namespace Rabbids {

namespace {

// The events the list asks the user manager for (0x1000ED60): the world's reinit (4) and a modifier's destruction
// (0x8000000), 0x8000004 together
constexpr u32 kListenerEvents =
    LyNUserManagerInterface::kWorldReinitBegin | LyNUserManagerInterface::kModifierDestroyed;

// DAT_1035C364's list: 12-byte records {the target modifier, the instance, its method}
struct Listener {
    MDF* target = nullptr;
    ai::Model* instance = nullptr;
    PafCallback callback = nullptr;
};

std::vector<Listener>& listeners() {
    static std::vector<Listener> list;
    return list;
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
        std::vector<Listener>& list = listeners();
        for (size_t i = 0; i < list.size();) {
            if (list[i].target != modifier) {
                ++i;
                continue;
            }

            list[i] = list.back();
            list.pop_back();
        }
    }
};

Users& users() {
    static Users instance;
    return instance;
}

std::vector<DamageInfo>& sent() {
    static std::vector<DamageInfo> pafs;
    return pafs;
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
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->userAdd(&users(), kListenerEvents);
}

size_t pafListenerCount(MDF* target, ai::Model* instance, PafCallback callback) {
    size_t count = 0;
    for (const Listener& listener : listeners()) {
        if (listener.target == target && listener.instance == instance && listener.callback == callback) ++count;
    }

    return count;
}

void pafListenerRemove(MDF* target, ai::Model* instance, PafCallback callback) {
    // 0x10010840: the first record equal to {target, instance, method} (0x10010420) erased
    std::vector<Listener>& list = listeners();
    auto it = std::find_if(list.begin(), list.end(), [&](const Listener& listener) {
        return listener.target == target && listener.instance == instance && listener.callback == callback;
    });

    if (it != list.end()) list.erase(it);
}

void pafMessageSend(MDF* target, u32 type, Gear::Vec3 dir, f32 damage, f32 impulse, Entity* sender, Gear::Vec3 pos,
                    i32 weaponType, i32 field2C, i32 field30, const DamageInfoBodyPart& part, OBJRef* objectRef) {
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
    paf.f2C = field2C;
    paf.f30 = field30;
    if (sender) paf.sender = sender->handle();
    paf.parts.push_back(part);
    paf.f50 = objectRef;
    sent().push_back(paf);

    // Every listener of that modifier, the list's count read again each time
    for (size_t i = 0; i < listeners().size(); i++) {
        const Listener listener = listeners()[i];
        if (listener.target != target) continue;

        // Ours: a guest's hit on a zombie of the host's goes to the host instead (Rabbids/Coop/CoopLink.h)
        if (CoopLink::pafIntercept(listener.instance, paf)) continue;

        listener.callback(listener.instance, paf);
    }
}

bool pafDeliverTo(ai::Model* instance, const DamageInfo& paf) {
    bool delivered = false;
    for (size_t i = 0; i < listeners().size(); i++) {
        const Listener listener = listeners()[i];
        if (listener.instance != instance) continue;

        DamageInfo own = paf;
        own.target = listener.target;
        listener.callback(listener.instance, own);
        delivered = true;
    }

    return delivered;
}

std::vector<DamageInfo> pafsTake() {
    std::vector<DamageInfo> taken = std::move(sent());
    sent().clear();
    return taken;
}

AttackType::AttackType(const reflx::View& values) {
    // 0x1004D5C0's fields
    Tuning tuning(values, "rabbids::AttackType");
    shootAnimTimerBeforeSkip = tuning.readFloat("m_ShootAnimTimer_BeforeSkip");
    shootAnimTimerBeforeSkipWithPerk = tuning.readFloat("m_ShootAnimTimer_BeforeSkip_WithPerk");
    firingAnimationSpeed = tuning.readFloat("m_Firing_AnimationSpeed");
    reloadingDuration = tuning.readFloat("m_Reloading_Duration");
    reloadingAnimationSpeed = tuning.readFloat("m_Reloading_AnimationSpeed");
    chargingDuration = tuning.readFloat("m_Charging_Duration");
    shootIsContinue = tuning.readBool("m_ShootIsContinue");
    damageCoefByDistance = curveGet(tuning.readKey("m_Damage_CoefByDistance"));
    damageNormal = tuning.readFloat("m_Damage_Normal");
    damageNormalPerk = tuning.readFloat("m_Damage_Normal_Perk");
    penetrationReduction = tuning.readFloat("m_Damage_PenetrationPercentReductionAfterFirst");
    physicsImpulse = tuning.readFloat("m_PhysicsImpulse");
}

}  // namespace Rabbids
