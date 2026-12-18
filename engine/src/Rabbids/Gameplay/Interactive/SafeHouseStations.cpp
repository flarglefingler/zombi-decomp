// The Safe House's three interactive stations (header: SafeHouseStations.h), in this order:
//   - rabbids::CCTV_Office (registration 0x10183570, constructor 0x10183530): the CCTV desk, its
//     callback opens the GamePad's CCTV application; Exec_CCTV_Apply (0x10183250 -> 0x10183370);
//   - rabbids::GPE_Workbench (registration 0x1017EAA0, constructor 0x1017EA60): the workbench;
//   - rabbids::InteractiveBed (registration 0x1017CCB0, constructors 0x1017C6E0 / 0x1017C750): the beds.
// Was: cctv_office.cpp, workbench.cpp, InteractiveBed.cpp, in that order (the classes have no other file).
// Docs: docs/gameplay/flow/macro_map.md (the desk), docs/gameplay/workbench.md 3, docs/gameplay/flow/saves.md 1.
#include "Rabbids/Gameplay/Interactive/SafeHouseStations.h"
#include "Rabbids/Coop/CoopLink.h"

#include "Rabbids/UserInterface/GamePad/APP_CCTV.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"
#include "Rabbids/Behaviours/Player/PlayerPosture.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/ActivatorEvent.h"

namespace Rabbids {

namespace {

// The CCTV desk's generic actions (InteractiveCallback::genericActionSet).
// [I] untraced: the begin check's 0x1000011 (the delegate at 0x10183410); the use's 0x100003B and the
// exit 0x100003C are the docs' (docs/gameplay/flow/macro_map.md: the use sets 0x100003B, once the
// app asks to close 0x10183320 selects 0x100003C).
constexpr i32 kCctvBeginAction = 0x1000011;  // set by the begin check (0x10183410)
constexpr i32 kCctvUseAction = 0x100003B;    // set by the activation (0x10183430)
constexpr i32 kCctvExitAction = 0x100003C;   // set once the app asks to close (0x10183320)

// The generic actions of the bench (the third-person puppet's 0x17B and 0x17D, the first-person's
// 0x17C and 0x17D: HumanThirdActionKit's Workbench_Enter / Workbench_Exit)
constexpr i32 kWorkbenchEnter = 0x100003F;
constexpr i32 kWorkbenchExit = 0x1000041;

// The bed's texts in the players list's menu bank (DAT_103952F4 +0x1000), file 5, entry `id`,
// sub-entry 0 (0x1017CAF0, 0x1017C8D0).
constexpr i32 kMenuBankFile = 5;
constexpr i32 kBedTextSave = 0x99;          // "SAVE" (0x1017CAF0)
constexpr i32 kBedTextSleepNoSave = 0xA0;   // "SLEEP (can't save)", while the save manager's machine is in state 5
constexpr i32 kBedTextNotSafe = 0x89;       // "It's not safe to sleep!" (0x1017C8D0)
constexpr f32 kBedNotSafeSeconds = 1.5f;    // how long that text is shown (0x1015DF70)

// The class id of the AI modifier the bed's cinematic object holds (ActivatorEvent, rank 0:
// OBJ_MDFGet's component class 0x45, 0x1017C880).
constexpr i64 kActivatorEventClass = 0x45;

}  // namespace

CCTV_Office::CCTV_Office(const reflx::View& values)
    : m_UseCCTVCallback(values.structField("m_UseCCTVCallback")) {}  // 0x10183530

void CCTV_Office::init() {
    // 0x101834A0, with the begin, use and end delegates at 0x10183410/30/70.
    m_UseCCTVCallback.objectSet(object, modifier);
    m_UseCCTVCallback.reset();
    m_UseCCTVCallback.beginCheckSet([this](Player*) {
        m_UseCCTVCallback.genericActionSet(kCctvBeginAction);
        return true;
    });

    m_UseCCTVCallback.activationSet([this] {
        m_UseCCTVCallback.genericActionSet(kCctvUseAction);
        if (DRCManager* drc = DRCManager::instance()) drc->cctvOpen();
    });

    m_UseCCTVCallback.endSet([](bool) {
        if (DRCManager* drc = DRCManager::instance()) drc->cctvClose();
    });
}

void CCTV_Office::update(f32 dt) {
    // 0x10183320: the app's close request changes the running interaction's action.
    m_UseCCTVCallback.callbackUpdate(dt);
    const DRCManager* drc = DRCManager::instance();
    const auto* app = drc ? dynamic_cast<const APP_CCTV*>(drc->applicationAt(DRCManager::kCctvApplication)) : nullptr;
    if (app && app->closeAsked()) m_UseCCTVCallback.genericActionSet(kCctvExitAction);

    // vt+0x50 (0x101832C0): keep the desk position and enable the embedded template.
    if (object) m_UseCCTVCallback.basePositionSet(object->posGet());
    m_UseCCTVCallback.enable(true);
}

namespace {

i32 cctvApply(ai::Model* instance, const reflx::MethodParams* methodArgs) {
    // Exec_CCTV_Apply (0x10183250 -> 0x10183370) {apply} (rabbids::CCTV_Office::TrueFalse,
    // 0x12734B21): with parameters, its object applied or not (OBJ_ControlApplySet); then, whatever,
    // the HUD's active text emptied (0x1012E530(0, "", −1): the four slots emptied and the prompt
    // hidden); 0
    if (!instance) return 0;

    if (const reflx::View* params = methodParams(methodArgs))
        g_AIFunctionTable->OBJ_ControlApplySet(instance->object, params->boolField("apply").value_or(false) ? 1 : 0);
    if (Hud* hud = gameHud()) hud->activeTextSet(false, "", -1);

    return 0;
}

reflx::Method g_methods[] = {
    {"Exec_CCTV_Apply", 0, 0, &cctvApply},
};

}  // namespace

void CCTV_Office::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

// rabbids::GPE_Workbench: the workbench's interaction. docs/gameplay/workbench.md 3.
GPE_Workbench::GPE_Workbench(const reflx::View& values)
    : m_UseWorkbenchCallback(std::make_unique<InteractiveCallback>(values.structField("m_UseWorkbenchCallback"))) {
    // 0x1017EA60: the base (0x102518C0), the callback (0x1015D4B0), +0x2A0 0 and +0x2A1 1
}

void GPE_Workbench::init() {
    // 0x1017E9C0
    on_ = true;
    m_UseWorkbenchCallback->objectSet(object, modifier);  // +0x50 = +0x20, 0x1015E270(+0x1C)
    m_UseWorkbenchCallback->reset();                      // vt+0x10
    m_UseWorkbenchCallback->beginCheckSet([this](Player* player) { return beginCheck(player); });  // +0x1B8
    m_UseWorkbenchCallback->activationSet([this] { activate(); });                                  // +0x1C8
    m_UseWorkbenchCallback->endSet([this](bool aborted) { end(aborted); });                         // +0x1D8
}

void GPE_Workbench::update(f32 dt) {
    // 0x10251910: vt+0x48, vt+0x4C, vt+0x50
    // vt+0x48 (0x1017E8A0): the callback's update (vt+0x48), its prompt shown as the bench is on
    // (vt+0x58 with +0x2A1); while a use waits (+0x2A0 0), the workbench application's close asked
    // (0x102AABF0(0x1A)'s +0x17A): the bench's exit (vt+0xF8). ([I] The DLL reads the application
    // without testing it: none here, nothing)
    m_UseWorkbenchCallback->callbackUpdate(dt);
    m_UseWorkbenchCallback->promptShow(on_);
    if (!ended_) {
        const DRCManager* drc = DRCManager::instance();
        const auto* app =
            drc ? dynamic_cast<const APPWorkbench*>(drc->applicationAt(DRCManager::kWorkbenchApplication)) : nullptr;

        if (app && app->closeAsked()) m_UseWorkbenchCallback->genericActionSet(kWorkbenchExit);
    }

    // vt+0x50 (0x101832C0): the callback's base position the object's (vt+0x18 into cb+0x228) and the
    // callback enabled (cb+0xA1)
    if (object) m_UseWorkbenchCallback->basePositionSet(object->posGet());
    m_UseWorkbenchCallback->enable(true);
}

bool GPE_Workbench::beginCheck(Player*) {
    // 0x1017E910
    m_UseWorkbenchCallback->genericActionSet(kWorkbenchEnter);  // vt+0xF8
    return true;
}

void GPE_Workbench::activate() {
    // 0x1017E960
    ended_ = false;
    DRCManager* drc = DRCManager::instance();
    if (!drc || !drc->applicationAt(DRCManager::kInventory)) return;  // 0x102AABF0(0xC)

    m_UseWorkbenchCallback->genericActionSet(kWorkbenchEnter);
    on_ = false;
    drc->workbenchOpen();  // 0x102ACB50 (then 0x101FFEF0: nothing)
}

void GPE_Workbench::end(bool) {
    // 0x1017E930
    ended_ = true;
    if (DRCManager* drc = DRCManager::instance()) drc->workbenchClose();  // 0x102ACDE0
    on_ = true;
}

namespace {

// The players list's menu bank (DAT_103952F4 +0x1000), file 5, entry `id`, sub-entry 0: the bed's
// texts (0x1017CAF0, 0x1017C8D0)
StringStruct menuText(i32 id) {
    const PlayerManager* playerManager = PlayerManager::instance();
    StringStruct text;
    text.owner = playerManager ? playerManager->localizationMenuBank() : 0;
    text.txtRank = kMenuBankFile;
    text.txdRank = id;
    text.subRank = 0;

    return text;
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
    const Universe* universe = Universe::instance();
    m_interactiveCallback->textSet(
        menuText(universe && universe->saves().starting() ? kBedTextSleepNoSave : kBedTextSave));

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
    m_interactiveCallback->enable(on_ && !CoopLink::guest());         // cb+0xA1 (+0xD1) = +0x338
    m_interactiveCallback->callbackUpdate(dt);  // vt+0x48 (0x1015D790)
}

bool InteractiveBed::useForCheck(Player* player) {
    if (CoopLink::guest() || !player || !m_interactiveCallback->canInteract(player)) return false;

    // The test injects the use at the callback, after the same eligibility check; an input-driven
    // interaction reaches this call after its approach animation (0x101049C0).
    m_interactiveCallback->use(player);
    return true;
}

bool InteractiveBed::beginCheck(Player* player) {
    if (CoopLink::guest()) return false;
    // 0x1017C8D0: with a test method (+0x2C8), a zero from m_TriggerTest (Test_PivotInBV, inverted:
    // a living zombie in the bed's zone) refuses: the player made the callback's user (+0xD8) for
    // the menu bank's file 5 entry 0x89 ("It's not safe to sleep!") shown 1.5 s (0x1015DF70), then
    // none again
    if (!m_TriggerTest.hasMethod() || m_TriggerTest.run() != 0) return true;

    m_interactiveCallback->userSet(player);
    m_interactiveCallback->timedTextShow(menuText(kBedTextNotSafe), kBedNotSafeSeconds);
    m_interactiveCallback->userSet(nullptr);

    return false;
}

void InteractiveBed::activate() {
    // 0x1017C9A0: with a user (+0xD8), behaviour 0x4A from its actor's table (+0x324: when it has
    // the slot and its factory, 0x1025D300), else the class itself (0x14 bytes, vtable
    // 0x1031AAA4), holding the bed's object's reference (OBJ_ObjRefGet into +0xC), started direct
    // (0x10253F60) and its handle let go (0x10024360)
    Player* player = m_interactiveCallback->user();
    if (CoopLink::guest() || !player || !player->actor) return;

    PlayableActor& actor = *player->actor;
    std::unique_ptr<Behaviour> made = actor.behaviourTable().create(BehaviourSleep::kSlotId);  // 0x4A
    std::unique_ptr<BehaviourSleep> sleep;

    if (auto* madeSleep = dynamic_cast<BehaviourSleep*>(made.get())) {
        made.release();
        sleep.reset(madeSleep);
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
    MDF* modifierOfCine = cine ? g_AIFunctionTable->OBJ_MDFGet(cine, kActivatorEventClass, 0) : nullptr;
    const auto* event =
        modifierOfCine ? dynamic_cast<const ActivatorEvent*>(g_ai_EngineInterface->modelGet(modifierOfCine)) : nullptr;

    return !event || !event->running();
}

}  // namespace Rabbids
