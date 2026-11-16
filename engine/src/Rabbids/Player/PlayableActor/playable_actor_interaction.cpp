// rabbids::PlayableActor's interactions (docs/player.md, Interactions): the start of a template's
// use, the current interaction, whether the manager may select for the actor.

#include "Rabbids/Behaviours/Player/behaviour_commode.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Behaviours/Player/behaviour_finish_him.h"
#include "Rabbids/Behaviours/Player/behaviour_interaction.h"
#include "Rabbids/Behaviours/Player/behaviour_ladder.h"
#include "Rabbids/Behaviours/Player/behaviour_mounted_weapon.h"
#include "Rabbids/Gameplay/MountedWeapon/mounted_weapon.h"
#include "Rabbids/Behaviours/Player/behaviour_obstacle.h"
#include "Rabbids/Behaviours/Player/behaviour_slide.h"
#include "Rabbids/Behaviours/behaviour_table.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Gameplay/Doors/door.h"
#include "Rabbids/Gameplay/Interactive/interactive_callback.h"
#include "Rabbids/Gameplay/Interactive/interactive_template.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Gameplay/Traversal/ladder.h"
#include "Rabbids/Gameplay/Traversal/obstacle_low.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Gameplay/Traversal/slide_area.h"

namespace rabbids {

namespace {
// 0x100D8E20: the object's first AI instance (OBJ_MDFGet, class 0x45) of class rabbids::Ladder
Ladder* ladderOf(OBJ* o) {
    if (!o) return nullptr;
    for (i64 i = 0;; i++) {
        MDF* m = g_AIFunctionTable->OBJ_MDFGet(o, 0x45, i);
        if (!m) return nullptr;
        if (auto* l = dynamic_cast<Ladder*>(g_ai_EngineInterface->modelGet(m))) return l;
    }
}
}  // namespace

void PlayableActor::startInteraction(InteractiveTemplate* t) {
    // 0x100E0190: by the template's type (+0x30). The behaviour started directly, its handle kept
    // (+0xE44), the template the current one (+0xE40)
    if (!t) return;
    BehaviourHandle h;
    switch (t->type()) {
        case 4: {
            // An ObstacleLow: behaviour 0x4B (0x100D8650) on the object's AI instance of that
            // class (0x100D8F60, the template itself here)
            auto* o = static_cast<ObstacleLow*>(t);
            startDirect(h, std::make_unique<BehaviourObstacle>(o));

            break;
        }
        case 3: {
            // A SlideArea: behaviour 0x49 (0x100D88D0) on the object's AI instance of that class
            // (0x100D90A0, the template itself here)
            auto* s = static_cast<SlideArea*>(t);
            startDirect(h, std::make_unique<BehaviourSlide>(s));

            break;
        }
        case 1: {
            // A ladder's callback: behaviour 0x44 (0x100D8610) with the ladder and the callback when
            // the ladder is unfolded (its top callback's vt+0xA0, 0x100E0730), else the walk-in 0x34
            // (0x100D8980, 0x100E27C0: a type 3's top, whose use unfolds it)
            Ladder* l = ladderOf(t->object);
            if (!l) break;
            if (l->up().reachPosition())
                startDirect(h, std::make_unique<BehaviourLadder>(l, static_cast<InteractiveCallback*>(t)));
            else
                startDirect(h, std::make_unique<BehaviourInteraction>(t));

            break;
        }
        case 5: {
            // A door lock's callback (a commode's): behaviour 0x4C (0x100D8890) with the door's
            // first commode (0x100DF3C0 on the AI of class rabbids::Door of the template's object,
            // 0x100A6800) and the template
            Door* d = t->object ? instanceOf<Door>(t->object) : nullptr;
            DoorBlocker* l = d ? d->commode() : nullptr;
            if (!l) break;
            startDirect(h, std::make_unique<BehaviourCommode>(l, static_cast<InteractiveCallback*>(t)));

            break;
        }
        case 6: {
            // A zombie's finishing blow (its m_finishHimCallback): behaviour 0x53 (0x100D87F0: the
            // actor's table's, or the class 0x1031AC84) with the template (0x100E2770)
            std::unique_ptr<Behaviour> made = playerBehaviourTable().create(0x53);
            std::unique_ptr<BehaviourFinishHim> b;
            if (auto* f = dynamic_cast<BehaviourFinishHim*>(made.get())) {
                made.release();
                b.reset(f);
            } else {
                b = std::make_unique<BehaviourFinishHim>();
            }

            b->templateSet(t);
            startDirect(h, std::move(b));
            break;
        }
        case 8: {
            // 0x100E0190: a mounted gun enters 0x5B; an occupied/unavailable one uses 0x34.
            MountedWeapon* gun = instanceOf<MountedWeapon>(t->object);
            if (gun && canDo(0x5B, true) && !isRunning(0x5B))
                startDirect(h, std::make_unique<BehaviourMountedWeapon>(t, gun));
            else
                startDirect(h, std::make_unique<BehaviourInteraction>(t));

            break;
        }
        case 7: {
            // 0x100E0190 → 0x100D8790 / 0x100E2710: extraction, with the zombie's doctor flag.
            const auto* zombie = t->object ? instanceOf<BunnyActor>(t->object) : nullptr;
            startDirect(h, std::make_unique<BehaviourExtractVirucide>(t, zombie && zombie->d2e()));
            break;
        }
        default:
            // A crouch area's type 2, a door's callback (0) and the others: 0x34 (0x100D8980), or
            // 0x35 (0x100D89E0) with the template's vt+0xE8, the template set on it (0x100E27C0)
            if (!t->interaction35())
                startDirect(h, std::make_unique<BehaviourInteraction>(t));
            else
                startDirect(h, std::make_unique<BehaviourInteraction35>(t));

            break;
    }

    interaction_.assign(h.record());  // 0x100942F0
    currentTemplate_ = t;
    currentTemplateLife_ = t ? t->life() : std::weak_ptr<const char>();
}

InteractiveTemplate* PlayableActor::currentInteraction() {
    // 0x100E00D0: the template while its behaviour hasn't ended for good (0x100DC160 ->
    // 0x1025D6A0); else the handle let go, none (+0xE40 stays)
    if (!interaction_.null() && !interaction_.endedForGood()) return currentTemplate_;
    interaction_.release();

    return nullptr;
}

bool PlayableActor::canSelectInteraction() {
    // 0x100DD070 (no DRC app 7: no DRC); the paired action 0x3D (BehaviourPairedPlayer) or the backpack's 0x43
    // (BehaviourBackpack) running holds the choice back
    if (isRunning(0x3D) || isRunning(0x43)) return false;
    if (!interactionsAllowed_) return false;

    return currentInteraction() == nullptr;
}

}  // namespace rabbids
