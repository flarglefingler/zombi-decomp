// rabbids::APPNotebook: its pages, their acquiring and the profile's part. docs/gameplay/notebook.md.
#include "Rabbids/UserInterface/GamePad/Notebook/app_notebook.h"

#include <cstdio>

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Hud/hud_drc.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Library/string_struct.h"

namespace rabbids {

namespace {

constexpr u32 kPlayer = 1;  // HUD_DRC_APPLICATION

// The players list's menu bank (+0x1000), file 7 (0x1021CAD0)
std::string menuText7(i32 rank) {
    const PlayerManager* pm = PlayerManager::instance();
    StringStruct s;
    s.owner = pm ? pm->localizationMenuBank() : 0;
    s.txtRank = 7;
    s.txdRank = rank;
    s.subRank = 0;

    return s.text();
}

// The first `n` characters of a UTF-8 text (the wide buffers' truncation)
std::string firstCharacters(const std::string& text, size_t n) {
    size_t at = 0;
    for (size_t count = 0; at < text.size() && count < n; count++) {
        at++;
        while (at < text.size() && (u8(text[at]) & 0xC0) == 0x80) at++;
    }

    return text.substr(0, at);
}

i32 addNewNotebookPage(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_AddNewNotebookPage (0x10219030 -> 0x1021A070): a SCR call's stock (class 0xA423B612) gives
    // the page's value in its first word, with the default key (0x102FE250's DAT_10397C98: [I] 0);
    // a trigger its NewNotebookPageParam's _PageId (0x10218FB0); 0 without either
    auto* app = dynamic_cast<APPNotebook*>(instance);
    if (!app) return 0;
    if (const auto stock = methodStock(p); !stock.empty()) return app->pageAcquire(i32(stockWord(stock, 0)), 0) ? 1 : 0;
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const reflx::View id = v->structField("_PageId");

    return app->pageAcquire(id.i32Field("m_value").value_or(0), id.u32Field("m_enumKey").value_or(0)) ? 1 : 0;
}

reflx::Method g_methods[] = {
    {"Exec_AddNewNotebookPage", 0, 0, &addNewNotebookPage},
};

constexpr const char* kListNames[APPNotebook::kLists] = {"m_letterDeeList",     "m_newspapersList",
                                                         "m_queenLettersList",  "m_prophecyNotesList",
                                                         "m_survivorNotesList", "m_variousItemsList"};

}  // namespace

APPNotebook::APPNotebook(const reflx::View& values) : DRCApplication(values) {
    // 0x10219060: the lists empty, the entries {−1, 0x80}, the scrollbar's frame 1, the zones none
    // (0x80), the elements on player 1; the reflected fields (0x1021CE10)
    for (size_t l = 0; l < kLists; l++)
        for (size_t i = 0, n = values.arraySize(kListNames[l]); i < n; i++) {
            const reflx::View e = values.element(kListNames[l], i);
            const reflx::View id = e.structField("m_PageId");
            lists_[l].push_back({id.i32Field("m_value").value_or(0), id.u32Field("m_enumKey").value_or(0),
                                 e.boolField("m_Pageacquired").value_or(false), e.i32Field("m_contentID").value_or(0)});
        }
    m_distanceToSlide = values.f32Field("m_distanceToSlide").value_or(0);
    m_popupTimeToClick = values.f32Field("m_popupTimeToClick").value_or(0);
    m_flipSpeed = values.f32Field("m_flipSpeed").value_or(0);
    m_gotoPageSpeed = values.f32Field("m_gotoPageSpeed").value_or(0);
    summary_ = std::make_unique<HudElement>("dps_notebook_summary", kPlayer);
    for (size_t i = 0; i < entries_.size(); i++) {
        char name[64];
        std::snprintf(name, sizeof name, "dps_notebook_entry_%zu", i + 1);
        entries_[i].element = std::make_unique<HudElement>(name, kPlayer);
    }

    scrollbar_ = std::make_unique<HudElement>("dps_notebook_popup_scrollbar", kPlayer);
    popupContent_ = std::make_unique<HudElement>("dps_notebook_popup_content", kPlayer);
}

APPNotebook::~APPNotebook() = default;

void APPNotebook::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

void APPNotebook::reset() {
    // 0x1021CD70
    summaryZone_ = 0x80;
    for (Entry& e : entries_) e.zone = 0x80;
    DRCApplication::reset();
    ready_ = false;
}

bool APPNotebook::ready() {
    // 0x1021A2D0
    if (!DRCApplication::ready()) return false;
    PlayableActor* actor = player_ ? player_->actor : nullptr;  // (+0x98's +0x44, vt+0x12C)
    if (!actor || !actor->inventory()) return false;
    Hud* hud = gameHud();  // 0x100241F0
    if (!hud) return false;
    hudDrc_ = hud->drcPart();
    if (!hudDrc_) return false;
    manager_ = DRCManager::instance();  // (the AI manager's +0x5C)
    if (!manager_) return false;
    summary_->elementCreate();  // vt+0x14
    scrollbar_->elementCreate();
    popupContent_->elementCreate();
    for (Entry& e : entries_) e.element->elementCreate();
    if (Universe* u = Universe::instance()) u->saves().notebookRestore(this);  // 0x101BE2F0
    page_ = 0;
    side_ = 0;
    sideSent_ = 0;

    return true;
}

bool APPNotebook::pageAcquire(i32 pageId, u32 pageKey) {
    // 0x10219560
    static constexpr i32 kTexts[5] = {0x1A, 0x1B, 0x1C, 0x1D, 0x1E};
    for (size_t l = 0; l < kVarious; l++)
        for (size_t i = 0; i < lists_[l].size(); i++) {
            Page& p = lists_[l][i];
            if (p.pageId != pageId || p.pageKey != pageKey) continue;  // 0x102FE290
            p.acquired = true;
            if (Universe* u = Universe::instance()) u->saves().notebookCapture(this);  // 0x101BFC80
            Hud* hud = gameHud();
            if (!hud || !hud->drcPart()) return true;
            std::string text = menuText7(kTexts[l]);
            if (l == kDee) {
                // "%ls %d" into 0x20 characters, 0x1F at most
                char number[16];
                std::snprintf(number, sizeof number, " %zu", i + 1);
                text = firstCharacters(text + number, 0x1F);
            }

            hud->lootAdd(text, 7, -1, 1);  // 0x1012D4C0
            return true;
        }
    return false;
}

void APPNotebook::pageOfItem(i32 type, i32* pageId, u32* pageKey) {
    // 0x1021A0E0
    *pageKey = kPageEnum;  // (written before the switch)
    *pageId = 0;
    if (0x25A <= type && type <= 0x25F)
        *pageId = type - 0x25A + 0x15;
    else if (0x260 <= type && type <= 0x266)
        *pageId = type - 0x260 + 1;
}

bool APPNotebook::letterAcquired(i32 type) const {
    // 0x1021A260: resolve the inventory type to a page, then search m_letterDeeList only.
    i32 id = 0;
    u32 key = 0;
    pageOfItem(type, &id, &key);
    for (const Page& page : lists_[kDee])
        if (page.pageId == id && page.pageKey == key) return page.acquired;

    return false;
}

std::array<std::vector<std::pair<i32, u32>>, APPNotebook::kLists> APPNotebook::capture() const {
    // 0x1021A540 -> 0x1021A4A0: each list's acquired pages (the byte 1), its saved list emptied first
    std::array<std::vector<std::pair<i32, u32>>, kLists> out;
    for (size_t l = 0; l < kLists; l++)
        for (const Page& p : lists_[l])
            if (p.acquired) out[l].push_back({p.pageId, p.pageKey});

    return out;
}

void APPNotebook::restore(const std::array<std::vector<std::pair<i32, u32>>, kLists>& saved) {
    // 0x1021A420 -> 0x1021A3B0: each saved page, the pages of its list with that id acquired
    for (size_t l = 0; l < kLists; l++)
        for (const auto& s : saved[l])
            for (Page& p : lists_[l])
                if (p.pageId == s.first && p.pageKey == s.second) p.acquired = true;
}

const APPNotebook::Page* APPNotebook::pageAt(i32 index) const {
    return index >= 0 && size_t(index) < pages_.size() ? pages_[size_t(index)] : nullptr;
}

i32 APPNotebook::summaryNext(i32 fallback) const {
    // 0x1021A1F0
    for (i32 i = summarySelection_ + 1; i < 6; i++)
        if (entries_[size_t(i)].firstPage != -1) return i;
    return fallback;
}

i32 APPNotebook::summaryPrevious(i32 fallback) const {
    // 0x1021A230
    for (i32 i = summarySelection_ - 1; i >= 0; i--)
        if (entries_[size_t(i)].firstPage != -1) return i;
    return fallback;
}

}  // namespace rabbids
