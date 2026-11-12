// rabbids::PlayableActor's interactions (docs/player.md, Interactions): the start of a template's
// use, the current interaction, whether the manager may select for the actor.

#include "rabbids/behaviours/player/behaviour_commode.h"
#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/behaviours/player/behaviour_finish_him.h"
#include "rabbids/behaviours/player/behaviour_interaction.h"
#include "rabbids/behaviours/player/behaviour_ladder.h"
#include "rabbids/behaviours/player/behaviour_mounted_weapon.h"
#include "rabbids/gpe/mounted_weapon/mounted_weapon.h"
#include "rabbids/behaviours/player/behaviour_obstacle.h"
#include "rabbids/behaviours/player/behaviour_slide.h"
#include "rabbids/behaviours/behaviour_table.h"
#include "rabbids/class_registration.h"
#include "rabbids/gpe/door.h"
#include "rabbids/gpe/interactive_callback.h"
#include "rabbids/gpe/interactive_template.h"
#include "rabbids/interfaces.h"
#include "rabbids/gpe/ladder.h"
#include "rabbids/gpe/obstacle_low.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/gpe/slide_area.h"

namespace rabbids {

namespace {
// 0x100D8E20: the object's first AI instance (OBJ_MDFGet, class 0x45) of class rabbids::Ladder
Ladder* ladderOf(zd_OBJ* o) {
    if (!o) return nullptr;
    for (i64 i = 0;; i++) {
        zd_MDF* m = g_AIFunctionTable->OBJ_MDFGet(o, 0x45, i);
        if (!m) return nullptr;
        if (auto* l = dynamic_cast<Ladder*>(g_ai_EngineInterface->zd_ModelGet(m))) return l;
    }
}
}  // namespace

void PlayableActor::interactionReplaceUpdate() {
    // 0x100DB340's end: while the counter (+0xC08) runs it counts down once a frame, and with the
    // first-person puppet (vt+0x94(1)) whose DYN (OBJ_MDFGet class 0x15) ran out of iterations in its
    // last apply (flag 0x10000000) the actor is placed back at the matrix kept when the loot's
    // opening animation started (0x1025C8C0(position +0xBF8, sight +0xBD8, up +0xBE8, 0, 0, 0, 1)),
    // and the counter cleared
    if (replaceFrames_ == 0) return;
    replaceFrames_--;
    HumanPuppet* p = puppet();
    const HumanPuppet* first = p ? p->puppetOfType(1) : nullptr;
    if (!first) return;
    zd_MDF* dyn = g_AIFunctionTable->OBJ_MDFGet(first->object, 0x15, 0);
    if (!dyn || !(g_AIFunctionTable->DYN_FlagsGet(dyn) & 0x10000000)) return;
    const core::Mat4& m = keptMatrix_;
    placeAt({m.at(0, 3), m.at(1, 3), m.at(2, 3)}, {m.at(0, 1), m.at(1, 1), m.at(2, 1)},
            {m.at(0, 2), m.at(1, 2), m.at(2, 2)}, false, false, false, true);
    replaceFrames_ = 0;
}

void PlayableActor::startInteraction(InteractiveTemplate* t) {
    // 0x100E0190: by the template's type (+0x30). The behaviour started directly, its handle kept
    // (+0xE44), the template the current one (+0xE40)
    if (!t) return;
    zd_BehaviourHandle h;
    switch (t->type()) {
        case 4: {
            // An ObstacleLow: behaviour 0x4B (0x100D8650) on the object's AI instance of that
            // class (0x100D8F60, the template itself here)
            auto* o = static_cast<ObstacleLow*>(t);
            startDirect(h, std::make_unique<zd_BehaviourObstacle>(o));
            break;
        }
        case 3: {
            // A SlideArea: behaviour 0x49 (0x100D88D0) on the object's AI instance of that class
            // (0x100D90A0, the template itself here)
            auto* s = static_cast<SlideArea*>(t);
            startDirect(h, std::make_unique<zd_BehaviourSlide>(s));
            break;
        }
        case 1: {
            // A ladder's callback: behaviour 0x44 (0x100D8610) with the ladder and the callback when
            // the ladder is unfolded (its top callback's vt+0xA0, 0x100E0730), else the walk-in 0x34
            // (0x100D8980, 0x100E27C0: a type 3's top, whose use unfolds it)
            Ladder* l = ladderOf(t->object);
            if (!l) break;
            if (l->up().reachPosition())
                startDirect(h, std::make_unique<zd_BehaviourLadder>(l, static_cast<InteractiveCallback*>(t)));
            else
                startDirect(h, std::make_unique<zd_BehaviourInteraction>(t));
            break;
        }
        case 5: {
            // A door lock's callback (a commode's): behaviour 0x4C (0x100D8890) with the door's
            // first commode (0x100DF3C0 on the AI of class rabbids::Door of the template's object,
            // 0x100A6800) and the template
            Door* d = t->object ? instanceOf<Door>(t->object) : nullptr;
            DoorBlocker* l = d ? d->commode() : nullptr;
            if (!l) break;
            startDirect(h, std::make_unique<zd_BehaviourCommode>(l, static_cast<InteractiveCallback*>(t)));
            break;
        }
        case 6: {
            // A zombie's finishing blow (its m_finishHimCallback): behaviour 0x53 (0x100D87F0: the
            // actor's table's, or the class 0x1031AC84) with the template (0x100E2770)
            std::unique_ptr<zd_Behaviour> made = zd_PlayerBehaviourTable().create(0x53);
            std::unique_ptr<zd_BehaviourFinishHim> b;
            if (auto* f = dynamic_cast<zd_BehaviourFinishHim*>(made.get())) {
                made.release();
                b.reset(f);
            } else {
                b = std::make_unique<zd_BehaviourFinishHim>();
            }
            b->templateSet(t);
            startDirect(h, std::move(b));
            break;
        }
        case 8: {
            // 0x100E0190: a mounted gun enters 0x5B; an occupied/unavailable one uses 0x34.
            MountedWeapon* gun = instanceOf<MountedWeapon>(t->object);
            if (gun && canDo(0x5B, true) && !isRunning(0x5B))
                startDirect(h, std::make_unique<zd_BehaviourMountedWeapon>(t, gun));
            else
                startDirect(h, std::make_unique<zd_BehaviourInteraction>(t));
            break;
        }
        case 7: {
            // 0x100E0190 → 0x100D8790 / 0x100E2710: extraction, with the zombie's doctor flag.
            const auto* zombie = t->object ? instanceOf<BunnyActor>(t->object) : nullptr;
            startDirect(h, std::make_unique<zd_BehaviourExtractVirucide>(t, zombie && zombie->d2e()));
            break;
        }
        default:
            // A crouch area's type 2, a door's callback (0) and the others: 0x34 (0x100D8980), or
            // 0x35 (0x100D89E0) with the template's vt+0xE8, the template set on it (0x100E27C0)
            if (!t->interaction35()) startDirect(h, std::make_unique<zd_BehaviourInteraction>(t));
            else startDirect(h, std::make_unique<zd_BehaviourInteraction35>(t));
            break;
    }
    interaction_.assign(h.record());  // 0x100942F0
    currentTemplate_ = t;
    zd_currentTemplateLife_ = t ? t->zd_Life() : std::weak_ptr<const char>();
}

InteractiveTemplate* PlayableActor::currentInteraction() {
    // 0x100E00D0: the template while its behaviour hasn't ended for good (0x100DC160 ->
    // 0x1025D6A0); else the handle let go, none (+0xE40 stays)
    if (!interaction_.null() && !interaction_.endedForGood()) return currentTemplate_;
    interaction_.release();
    return nullptr;
}

bool PlayableActor::canSelectInteraction() {
    // 0x100DD070 (no DRC app 7: no DRC; behaviours 0x3D and 0x43 aren't mirrored)
    if (isRunning(0x3D) || isRunning(0x43)) return false;
    if (!interactionsAllowed_) return false;
    return currentInteraction() == nullptr;
}

}  // namespace rabbids
