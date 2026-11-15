#include "rabbids/paf.h"

#include <algorithm>

#include "rabbids/entity/entity.h"
#include "rabbids/interfaces.h"

namespace rabbids {

namespace {

// DAT_1035C364's list: 12-byte records {the target modifier, the instance, its method}
struct Listener {
    zd_MDF* target = nullptr;
    ai::Model* instance = nullptr;
    zd_PafCallback callback = nullptr;
};

std::vector<Listener>& listeners() {
    static std::vector<Listener> l;
    return l;
}

// The list as one of the engine's users (its vtable 0x1031AF00)
class Users final : public zd_LyNUser {
public:
    // vt+0xC (0x10010BC0), event 4: the world's reinit empties the list (the instances' resets and inits,
    // which run after, put their records back: an AI_MineTrap's reset adds one at each reset)
    void zd_WorldReinitBegin() override { listeners().clear(); }

    // vt+0x30 (0x10010BD0), event 0x8000000: every record of the destroyed modifier taken out, each
    // replaced by the last one (which is then checked in its place)
    void zd_ModifierDestroyed(zd_MDF* modifier) override {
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

std::vector<zd_Paf>& sent() {
    static std::vector<zd_Paf> s;
    return s;
}

}  // namespace

Entity* zd_EntityHandle::get() const {
    // 0x102A6CC0: the null handle (DAT_1035B3F8 / FC) gives none; else the entity while its
    // object's reference resolves. (A network game asks gamenet's interface: not single player.)
    if (!ref && !entity) return nullptr;
    return ref && g_AIFunctionTable->SCR_ObjRefResolve(ref) ? entity : nullptr;
}

void zd_PafListenerAdd(zd_MDF* target, ai::Model* instance, zd_PafCallback callback) {
    // 0x100106E0: appended
    listeners().push_back({target, instance, callback});
}

void zd_PafListenersRegister() {
    // 0x1000ED60: (g_LyNUserManagerInterface vt+0xC)(DAT_1035C364, 0x8000004)
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->zd_UserAdd(&users(), 0x8000004);
}

size_t zd_PafListenerCount(zd_MDF* target, ai::Model* instance, zd_PafCallback callback) {
    size_t n = 0;
    for (const Listener& r : listeners())
        if (r.target == target && r.instance == instance && r.callback == callback) ++n;
    return n;
}

void zd_PafListenerRemove(zd_MDF* target, ai::Model* instance, zd_PafCallback callback) {
    // 0x10010840: the first record equal to {target, instance, method} (0x10010420) erased
    std::vector<Listener>& l = listeners();
    auto it = std::find_if(l.begin(), l.end(), [&](const Listener& r) {
        return r.target == target && r.instance == instance && r.callback == callback;
    });

    if (it != l.end()) l.erase(it);
}

void zd_PafSend(zd_MDF* target, u32 type, core::Vec3 dir, f32 damage, f32 impulse, Entity* sender, core::Vec3 pos,
                i32 weaponType, i32 f2C, i32 f30, const zd_PafBodyPart& part, zd_OBJRef* f50) {
    // 0x10010780 -> 0x10010500: the message (its records the one part), the sender's handle
    // (0x1025C820: 0x10259B20 when there's one)
    zd_Paf paf;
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

std::vector<zd_Paf> zd_PafsTake() {
    std::vector<zd_Paf> s = std::move(sent());
    sent().clear();
    return s;
}

}  // namespace rabbids
