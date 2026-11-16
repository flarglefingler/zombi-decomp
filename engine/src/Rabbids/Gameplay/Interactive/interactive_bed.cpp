#include "Rabbids/Gameplay/Interactive/interactive_bed.h"

#include "Rabbids/Behaviours/Player/behaviour_sleep.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Triggers/activator_event.h"

namespace rabbids {

namespace {

// The players list's menu bank (DAT_103952F4 +0x1000), file 5, entry `id`, sub-entry 0: the bed's
// texts (0x1017CAF0, 0x1017C8D0)
StringStruct menuText(i32 id) {
    const PlayerManager* pm = PlayerManager::instance();
    StringStruct s;
    s.owner = pm ? pm->localizationMenuBank() : 0;
    s.txtRank = 5;
    s.txdRank = id;
    s.subRank = 0;

    return s;
}

}  // namespace

InteractiveBed::InteractiveBed(const reflx::View& values)
    : m_interactiveCallback(std::make_unique<InteractiveCallback>(values.structField("m_interactiveCallback"))),
      m_TriggerTest(values.structField("m_TriggerTest")),
      m_ResumeWogByMission(values.structField("m_ResumeWogByMission")),
      m_CineToActivate(values.keyField("m_CineToActivate").value_or(0)) {}

void InteractiveBed::reset() {
    // 0x1017CAF0: the callback's modifier the bed's (+0x50 = +0x20), its object (0x1015E270) and
    // its reset (vt+0x10, 0x1015E440)
    m_interactiveCallback->objectSet(object, modifier);
    m_interactiveCallback->reset();

    // (m_TriggerTest is bound at the construction, 0x1017C750 -> 0x102FE760: here, with the
    // modifier, as the other trigger owners)
    m_TriggerTest.bind(modifier);

    // The prompt (0x10098A10 on the callback): entry 0xA0 ("SLEEP (can't save)") while the save
    // manager's machine is in its state 5 (0x10013AC0(5) on SM+0xE70), else 0x99 ("SAVE"). [I] That
    // state isn't mirrored (docs/deviations.md T123): the machine is in state 6's subtree from its
    // init, so 0x99
    const Universe* u = Universe::instance();
    m_interactiveCallback->textSet(menuText(u && u->saves().starting() ? 0xA0 : 0x99));

    // The delegates: the activation (+0x198, at +0x1C8) and the begin check (+0x188, at +0x1B8)
    m_interactiveCallback->activationSet([this] { activate(); });
    m_interactiveCallback->beginCheckSet([this](Player* player) { return beginCheck(player); });

    // The base point the object's position (vt+0x18, cb+0x228) and the base direction its sight
    // (vt+0x2C, cb+0x21C), the point's height 0 (cb+0x1D8), the bed on (+0x338)
    if (object) m_interactiveCallback->baseSet(object->posGet(), object->sightGet());
    m_interactiveCallback->pointHeightSet(0.0f);
    on_ = true;
}

void InteractiveBed::update(f32 dt) {
    // 0x1017CAA0
    m_interactiveCallback->enable(on_);  // cb+0xA1 (+0xD1) = +0x338
    m_interactiveCallback->callbackUpdate(dt);   // vt+0x48 (0x1015D790)
}

bool InteractiveBed::useForCheck(Player* player) {
    if (!player || !m_interactiveCallback->canInteract(player)) return false;

    // The test injects the use at the callback, after the same eligibility check; an input-driven
    // interaction reaches this call after its approach animation (0x101049C0).
    m_interactiveCallback->use(player);
    return true;
}

bool InteractiveBed::beginCheck(Player* player) {
    // 0x1017C8D0: with a test method (+0x2C8), a zero from m_TriggerTest (Test_PivotInBV, inverted:
    // a living zombie in the bed's zone) refuses: the player made the callback's user (+0xD8) for
    // the menu bank's file 5 entry 0x89 ("It's not safe to sleep!") shown 1.5 s (0x1015DF70), then
    // none again
    if (!m_TriggerTest.hasMethod() || m_TriggerTest.run() != 0) return true;
    m_interactiveCallback->userSet(player);
    m_interactiveCallback->timedTextShow(menuText(0x89), 1.5f);
    m_interactiveCallback->userSet(nullptr);

    return false;
}

void InteractiveBed::activate() {
    // 0x1017C9A0: with a user (+0xD8), behaviour 0x4A from its actor's table (+0x324: when it has
    // the slot and its factory, 0x1025D300), else the class itself (0x14 bytes, vtable
    // 0x1031AAA4), holding the bed's object's reference (OBJ_ObjRefGet into +0xC), started direct
    // (0x10253F60) and its handle let go (0x10024360)
    Player* player = m_interactiveCallback->user();
    if (!player || !player->actor) return;
    PlayableActor& actor = *player->actor;
    std::unique_ptr<Behaviour> made = actor.behaviourTable().create(0x4A);
    std::unique_ptr<BehaviourSleep> sleep;

    if (auto* s = dynamic_cast<BehaviourSleep*>(made.get())) {
        made.release();
        sleep.reset(s);
    } else {
        sleep = std::make_unique<BehaviourSleep>();
    }

    sleep->bedSet(object ? g_AIFunctionTable->OBJ_ObjRefGet(object) : nullptr);
    BehaviourHandle handle;
    actor.startDirect(handle, std::move(sleep));
}

void InteractiveBed::cineApplySet(bool on) {
    // 0x1017CA40 / 0x1017CA60: with the reference's object loaded, its vt+0x6C(on)
    if (!m_CineToActivate || !g_ai_EngineInterface) return;
    if (OBJ* cine = g_ai_EngineInterface->levelObjectGet(m_CineToActivate)) cine->controlApplySet(on);
}

bool InteractiveBed::cineReady() const {
    // 0x1017C880: the referenced object's class-0x45 rank-0 AI instance is ready once its +0xF4
    // (ActivatorEvent's active byte) is clear; an empty reference is ready
    if (!m_CineToActivate || !g_ai_EngineInterface) return true;
    OBJ* cine = g_ai_EngineInterface->levelObjectGet(m_CineToActivate);
    MDF* m = cine ? g_AIFunctionTable->OBJ_MDFGet(cine, 0x45, 0) : nullptr;
    const auto* event = m ? dynamic_cast<const ActivatorEvent*>(g_ai_EngineInterface->modelGet(m)) : nullptr;

    return !event || !event->running();
}

}  // namespace rabbids
