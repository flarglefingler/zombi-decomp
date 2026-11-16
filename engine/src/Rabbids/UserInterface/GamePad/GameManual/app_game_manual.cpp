// rabbids::APPGameManual: its pages, their acquiring and the profile's part. docs/gameplay/game_manual.md.
#include "Rabbids/UserInterface/GamePad/GameManual/app_game_manual.h"

#include <cstdio>

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Triggers/methods.h"

namespace rabbids {

namespace {

constexpr u32 kPlayer = 1;  // HUD_DRC_APPLICATION

i32 addNewGameManualPage(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_AddNewGameManualPage (0x10233AB0 -> 0x10234180): a SCR call's stock (class 0xA423B612)
    // gives the page's value in its first word, with the default key (0x102FE250's DAT_10397C98:
    // [I] 0, as the notebook's); a trigger its NewGameManualPageParam's _PageId (0x10233A30); 0
    // without either
    auto* app = dynamic_cast<APPGameManual*>(instance);
    if (!app) return 0;
    if (const auto stock = methodStock(p); !stock.empty()) return app->pageAcquire(i32(stockWord(stock, 0)), 0) ? 1 : 0;
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const reflx::View id = v->structField("_PageId");

    return app->pageAcquire(id.i32Field("m_value").value_or(0), id.u32Field("m_enumKey").value_or(0)) ? 1 : 0;
}

reflx::Method g_methods[] = {
    {"Exec_AddNewGameManualPage", 0, 0, &addNewGameManualPage},
};

constexpr const char* kListNames[APPGameManual::kLists] = {"m_controlList", "m_survivalRulesList", "m_prepperPadList",
                                                           "m_backpackList", "m_safehouseList"};

}  // namespace

APPGameManual::APPGameManual(const reflx::View& values) : DRCApplication(values) {
    // 0x10233AE0: the lists empty, the entries {−1, 0x80}, the zones none (0x80), the page asked
    // none, the elements on player 1; the reflected fields (0x10235EA0)
    for (size_t l = 0; l < kLists; l++)
        for (size_t i = 0, n = values.arraySize(kListNames[l]); i < n; i++) {
            const reflx::View e = values.element(kListNames[l], i);
            const reflx::View id = e.structField("m_PageId");
            Page page;

            page.pageId = id.i32Field("m_value").value_or(0);
            page.pageKey = id.u32Field("m_enumKey").value_or(0);
            page.titleId = e.i32Field("m_TitleId").value_or(0);
            for (size_t c = 0, m = e.arraySize("m_ContentIdList"); c < m; c++)
                page.contentIds.push_back(i32(e.keyElement("m_ContentIdList", c).value_or(0)));  // (packed u32s)
            page.templateId = e.i32Field("m_Template").value_or(0);
            page.acquired = e.boolField("m_Pageacquired").value_or(false);
            lists_[l].push_back(std::move(page));
        }
    m_distanceToSlide = values.f32Field("m_distanceToSlide").value_or(0);
    m_flipSpeed = values.f32Field("m_flipSpeed").value_or(0);
    m_gotoPageSpeed = values.f32Field("m_gotoPageSpeed").value_or(0);
    summary_ = std::make_unique<HudElement>("dps_notebook_summary", kPlayer);
    for (size_t i = 0; i < entries_.size(); i++) {
        char name[64];
        std::snprintf(name, sizeof name, "dps_notebook_entry_%zu", i + 1);
        entries_[i].element = std::make_unique<HudElement>(name, kPlayer);
    }
}

APPGameManual::~APPGameManual() = default;

void APPGameManual::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

void APPGameManual::reset() {
    // 0x10235E00
    summaryZone_ = 0x80;
    for (Entry& e : entries_) e.zone = 0x80;
    DRCApplication::reset();  // 0x101CF890
    ready_ = false;
}

bool APPGameManual::ready() {
    // 0x102343F0 (its 0x102DB5C0, the players list's first active player's actor, is read into a
    // local nothing uses)
    if (!DRCApplication::ready()) return false;
    PlayableActor* actor = player_ ? player_->actor : nullptr;  // (+0x98's +0x44, vt+0x12C)
    if (!actor || !actor->inventory()) return false;               // (its +0xDB0)
    Hud* hud = gameHud();                                     // 0x100241F0
    if (!hud) return false;
    hudDrc_ = hud->drcPart();
    if (!hudDrc_) return false;
    manager_ = DRCManager::instance();  // (the AI manager's +0x5C)
    if (!manager_) return false;
    summary_->elementCreate();  // vt+0x14
    for (Entry& e : entries_) e.element->elementCreate();
    if (Universe* u = Universe::instance()) u->saves().gameManualRestore(this);  // 0x101BE080
    page_ = 0;

    return true;
}

bool APPGameManual::pageAcquire(i32 pageId, u32 pageKey) {
    // 0x10234180
    for (auto& list : lists_)
        for (Page& p : list) {
            if (p.pageId != pageId || p.pageKey != pageKey) continue;  // 0x102FE290
            p.acquired = true;
            if (Universe* u = Universe::instance()) u->saves().gameManualCapture(this);  // 0x101BFB40
            return true;
        }

    // Not found: the notice (the game HUD's GamePad part, +0xD8)
    Hud* hud = gameHud();
    if (hud && hud->drcPart()) hud->lootAdd("New Entry in you Game Manual", 7, -1, 1);  // 0x1012D4C0
    return false;
}

APPGameManual::Saved APPGameManual::capture() const {
    // 0x102345B0 -> 0x10234620: each list's acquired pages (the byte 1), its saved list emptied first
    Saved out;
    for (size_t l = 0; l < kLists; l++)
        for (const Page& p : lists_[l])
            if (p.acquired) out[l].push_back({p.pageId, p.pageKey});

    return out;
}

void APPGameManual::restore(const Saved& saved) {
    // 0x102344D0 -> 0x10234540: each saved page, the pages of its list with that id acquired
    for (size_t l = 0; l < kLists; l++)
        for (const auto& s : saved[l])
            for (Page& p : lists_[l])
                if (p.pageId == s.first && p.pageKey == s.second) p.acquired = true;
}

}  // namespace rabbids
