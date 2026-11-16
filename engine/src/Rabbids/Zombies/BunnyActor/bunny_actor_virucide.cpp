// rabbids::BunnyActor's virucide (+0xEB0): which zombies carry it. A plain zombie's spawn rolls it
// once a player with an inventory holds the auto-injector (0x10097840); a spawner's
// m_VirucidePolicy forces it (1, the doctor) or rules it out (2). The Prepper pad's scanner lights
// the carriers green (their Shape_Manager's Virucide channels, Rabbids/UserInterface/GamePad/AppAim/app_aim_scanner.cpp,
// Rabbids/Gameplay/Scanner/scanner_pickable_result.cpp). docs/gameplay/zombie_types.md 13.
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"

#include "Rabbids/Zombies/base_enemy_puppet.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/Gameplay/Interactive/interactive_callback.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/app_quest_items.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/enemy_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/random.h"

namespace rabbids {

namespace {
constexpr i32 kAutoInjector = 0x1FB;  // item 507
}  // namespace

void BunnyActor::virucideRoll() {
    // 0x10097840
#pragma clang fp contract(off)
    // The players list's local players' actors (0x102DB610(…, 4): a player of state 0 with an actor),
    // the first of them with an inventory (+0xDB0)
    PlayerManager* pm = PlayerManager::instance();
    const PlayableActor* first = nullptr;
    i32 found = 0;

    for (u32 i = 0; pm && i < 4; i++) {
        const Player* p = pm->player(i);
        if (!p || p->state != 0 || !p->actor) continue;
        if (found == 0) first = p->actor;
        found++;
    }

    if (found == 0 || !first || !first->inventory()) return;
    virucideRolled_ = true;  // +0xEE0

    // Not for a special zombie (0x10054120)
    if (special()) return;

    // The DRC manager's inventory (12) and quest items (20) applications (0x102AABF0): the quest
    // items must hold the auto-injector (0x10210BE0(0x1FB))
    DRCManager* drc = DRCManager::instance();
    AppInventory* inventory = drc ? drc->inventory() : nullptr;
    const APPQuestItems* quest = drc ? drc->questItems() : nullptr;

    if (!quest || !quest->has(kAutoInjector)) return;

    // The chance: m_StartProbaIfAutoInjectorFull (+0xC8C) while the auto-injector holds a dose (its
    // count, 0x101F6E30), else m_StartProbaIfAutoInjectorEmpty (+0xC90) + m_StartProbaByZombie
    // (+0xC94) × the enemy manager's registrations since the last carrier (+0x278)
    f32 chance = m_StartProbaIfAutoInjectorFull;
    EnemyManager* em = EnemyManager::instance();  // 0x1002FC90: the AI manager's +0x54
    if (!inventory || inventory->countOf(kAutoInjector) == 0)
        chance = f32(i32(em ? em->registrations() : 0)) * m_StartProbaByZombie + m_StartProbaIfAutoInjectorEmpty;

    // A carrier when the chance is above the random table's next value; the count starts again
    virucide_ = g_zd_RandomTable.next() < chance;
    if (virucide_ && em) em->registrationsReset();
    if (virucide_) scannerLog(8, object, 0);  // (tools)
}

void BunnyActor::virucideCallbackReset() {
    // 0x1009B940: the callback shares the zombie's object and the finishing blow's final sight test.
    m_takeSerumCallback->objectSet(object, modifier);
    m_takeSerumCallback->reset();
    if (m_takeSerumCallback->type() == 7) {
        m_takeSerumCallback->textSet(serumText_);
        m_takeSerumCallback->buttonSet(1);
        m_takeSerumCallback->genericActionSet(0x100002F);
    }

    m_takeSerumCallback->lastTestSet([this](Player* p) { return finishHimLastTest(p); });
    m_takeSerumCallback->beginCheckSet([this](Player*) {
        // 0x10098B50: a full injector refuses a serum extraction, with the scanner's message.
        const DRCManager* drc = DRCManager::instance();
        const AppInventory* inventory = drc ? drc->inventory() : nullptr;
        const APPQuestItems* quest = drc ? drc->questItems() : nullptr;

        if (doctor_ || !quest || !quest->has(kAutoInjector) || !inventory || inventory->countOf(kAutoInjector) <= 0)
            return true;
        ai::Model* scanner = drc->application(0x12);
        if (!scanner || !scanner->object) return true;
        StringStruct message;
        message.owner = scanner->object->saveKeyGet();
        message.txtRank = 1;
        message.txdRank = 0x1B;
        m_takeSerumCallback->timedTextShow(message, 1.5f);

        return false;
    });

    m_takeSerumCallback->enable(false);
}

void BunnyActor::virucideDoctorSetup() {
    // 0x100994A0: use the doctor's eye text, button 0 and the eye-extraction action.
    m_takeSerumCallback->textSet(m_Text_ExtractDoctorEye);
    m_takeSerumCallback->buttonSet(0);
    m_takeSerumCallback->savedActionSet(0x1000032);
    m_takeSerumCallback->genericActionSet(0x1000032);
}

void BunnyActor::virucideCallbackRefresh(bool lootable) {
    // 0x1009ACD0–0x1009AF76: use the corpse pivot and the callback's reflected offset.
    m_takeSerumCallback->baseSet(object->posGet(), object->sightGet());
    m_takeSerumCallback->pointHeightSet(0.0f);
    const BaseEnemy_Puppet* puppet = body();
    const auto* carrier = puppet ? dynamic_cast<const BunnyActor*>(puppet->entity()) : nullptr;

    // 0x1008DE20 -> 0x100974D0: the body's linked actor carries Virucide. A timed
    // message or a doctor with an eligible loot pose also reaches the enable store.
    m_takeSerumCallback->enable(
        virucide_ && !alive() &&
        (m_takeSerumCallback->busyValue() >= 0.0f || (carrier && carrier->virucide()) || (doctor_ && lootable)));
}

void BunnyActor::virucideExtractionResult(bool success) {
    // 0x10096050 / 0x10096090: only a successful extraction consumes this carrier's gland.
    if (doctor_)
        m_takeSerumCallback->genericActionSet(success ? 0x1000033 : 0x1000034);
    else
        m_takeSerumCallback->genericActionSet(success ? 0x1000030 : 0x1000031);
    if (success) virucide_ = false;
}

}  // namespace rabbids
