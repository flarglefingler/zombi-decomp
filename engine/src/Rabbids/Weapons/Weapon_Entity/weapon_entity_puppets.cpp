// A weapon's puppets following its holder's (0x10059200): the first-person one while the holder's
// puppet is the first person's, the third-person one while it's the third person's, and the other
// kind's as the other puppet. docs/player.md, The survivor's puppets, The swap.
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Puppet/human_puppet.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"
#include "Rabbids/Weapons/weapon_puppet.h"

namespace rabbids {

OBJ* Weapon_Entity::puppetOfContext(int kind) {
    // 0x10053960: the context's entry of the kind (1 the first, 2 the second); a template is copied
    // (OBJ_Duplicate) and the copy kept in its place (0x10057440)
    const size_t i = (kind & 1) ? 0 : (kind & 2) ? 1 : 2;
    if (i > 1) return nullptr;
    OBJ*& o = puppetsContext_[i];
    if (!o && puppetsContextKeys_[i]) o = g_ai_EngineInterface->objectGet(puppetsContextKeys_[i]);
    if (!o) return nullptr;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.OBJ_IsDuplicated(o) == 0) o = ai.OBJ_Duplicate(o);

    return o;
}

void Weapon_Entity::puppetsSetup() {
    // 0x10059200
    if (!owner_ || !owner_->puppet()) return;
    Puppet* hp = owner_->puppet()->puppetOfKind(0);  // the holder's main puppet
    if (!hp) return;
    Puppet* oldMain = puppet_;
    const int kind = hp->kind();
    bool created = false;

    if (!puppet_ || kind != puppet_->kind()) {
        if (puppet_) puppet_->controlSet(false, false);  // vt+0x84(0, 0)
        if (OBJ* o = puppetOfContext(kind))
            if (Weapon_Puppet* p = instanceOf<Weapon_Puppet>(o)) {  // 0x1004EB30
                puppetSet(p);                                      // 0x1025C780
                p->kindSet(kind);
                p->otherSet(nullptr);  // vt+0x9C(0)
                created = true;
            }
    }

    auto* main = dynamic_cast<Weapon_Puppet*>(puppet_);
    if (!main) return;

    // The holder's other puppet (vt+0x98), its kind the weapon's other one's
    const auto* hh = dynamic_cast<const HumanPuppet*>(hp);
    const HumanPuppet* holderOther = hh ? hh->other() : nullptr;
    Weapon_Puppet* other = main->other();
    bool changed = created;

    if (!holderOther) {
        if (other) {
            other->controlSet(false, false);
            main->otherSet(nullptr);
            changed = true;
        }
    } else {
        const int otherKind = holderOther->kind();
        if (!other || other->kind() != otherKind) {
            main->otherSet(nullptr);
            if (OBJ* o = puppetOfContext(otherKind))
                if (Weapon_Puppet* q = instanceOf<Weapon_Puppet>(o)) {
                    q->kindSet(otherKind);
                    main->otherSet(q);
                    changed = true;
                }
        }
    }

    if (!changed) return;
    main->setActor(this);                             // 0x10274B00
    main->controlSet(true, true);                     // vt+0x84(1, 1)
    main->viewportSet(hp->viewportMask(), 0xFFFFFFFFu);  // vt+0x150(the holder's vt+0x154(), −1)
    if (main != oldMain && oldMain) main->stateFrom(*oldMain);  // vt+0xA0
}

}  // namespace rabbids
