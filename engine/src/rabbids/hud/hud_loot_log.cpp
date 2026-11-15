// The HUD's loot log: the lines on the left that name what the player picks up or is given
// (HUD.feu's MessageLoot: logLootAdder, logLootRemover, displaylogLoot), added by the inventory's
// add (docs/gameplay/inventory.md 6.2) and slid down and faded by the HUD's update.
// docs/gameplay/inventory.md 8.

#include "rabbids/hud/hud.h"
#include "rabbids/managers/achievement_manager/achievement_manager.h"
#include "rabbids/hud/hud_element.h"
#include "rabbids/hud/string_format.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/game_manager.h"

namespace rabbids {

namespace {
constexpr size_t kRows = 4;          // a line at row 4 goes
constexpr f32 kSlide = 0.1f;         // 0x1031DC50: a row's share a frame
constexpr f32 kRowHeight = 50.0f;    // 0x10328F50
constexpr f32 kFrames = 45.0f;       // 0x1032DB34, with 0.25 (0x1031E734)
constexpr f32 kSecondY = 34.0f;      // 0x1032DB30: DisplayLogLootEvent("2") there
constexpr f32 kFadeAfter = 8.0f;
constexpr f32 kFadeStep = 0.02f;
constexpr i32 kLevelUp = 8, kReplacing = 10;

void event(u32 player, const char* name, std::initializer_list<std::string> args) {
    if (!g_FIRe_FIRe_Interface) return;
    const char* argv[5] = {};
    u16 n = 0;
    for (const std::string& a : args) argv[n++] = a.c_str();
    g_FIRe_FIRe_Interface->zd_EventCall(player, name, n, argv);
}

std::string lineName(i32 id) { return zd_FormatW(0x20, 0x1F, "logLootLine_%d", id); }
}  // namespace

void zd_Hud::lootAdd(const std::string& text, i32 kind, i32 type, i32 count) {
    // 0x1012D4C0
    const i32 levelUp = kind == kLevelUp ? 1 : kind == kReplacing ? count : 0;
    std::string name = text;

    // 0x1012D4C0 -> 0x102B1310: items 532..534, before resolving the name.
    if (type != -1) {
        if (u32(type - 532) < 3)
            if (AchievementManager* manager = AchievementManager::instance()) manager->itemCheck(type);
        name = GameManager::itemName(type);
    }

    if (!lootShown_) {
        event(firePlayer_, "DisplayLogLootEvent", {zd_FormatW(8, 7, "%d", 1)});
        lootShown_ = true;
    }

    if (kind == kReplacing) {
        // The first line of kind 10 removed from the movie and the list (0x1012C920 shifts the
        // others over it: its element isn't deleted)
        for (auto it = lootLines_.begin(); it != lootLines_.end(); ++it) {
            if (it->kind != kReplacing) continue;
            event(firePlayer_, "RemoveLogLootEvent", {lineName(it->id)});
            (void)it->element.release();
            lootLines_.erase(it);

            break;
        }
    }

    for (LootLine& l : lootLines_) {
        l.ratio = 0.0f;
        l.row++;
    }

    // 0x1012D210: AddLogLootEvent(the line's name, the kind, the text, the count, the level up), the
    // line's element (0x101252B0) made and shown
    const i32 id = lootNextId_;
    const i32 shownCount = levelUp != 0 ? 1 : count;
    event(firePlayer_, "AddLogLootEvent",
          {lineName(id), zd_FormatW(0x20, 0x1F, "%d", kind), name, zd_FormatW(0x20, 0x1F, "%d", shownCount),
           zd_FormatW(0x20, 0x1F, "%d", levelUp)});
    LootLine line;
    line.element = std::make_unique<zd_HudElement>(lineName(id), firePlayer_);
    line.element->elementCreate();  // vt+0x14
    line.element->visibleSet(true);
    line.id = id;
    line.kind = kind;
    lootNextId_++;
    lootLines_.push_back(std::move(line));
    lootTimer_ = 0.0f;
    lootFirst_ = true;
    lootAlpha_ = 1.0f;
    if (zd_HudElement* c = elements_[2].get()) c->alphaSetIfChanged(1.0f);  // dps_logloot_container
    if (100 < lootNextId_) lootNextId_ = 0;
}

void zd_Hud::lootUpdate(f32 dt) {
    // 0x10130020's loot part
    if (lootTimer_ < 0.0f) return;
    for (size_t i = 0; i < lootLines_.size();) {
        LootLine& l = lootLines_[i];
        if (size_t(l.row) < kRows) {
            l.ratio = l.ratio + kSlide;
            if (1.0f <= l.ratio) l.ratio = 1.0f;
            const f32 y = (f32(l.row) + l.ratio) * kRowHeight;
            l.element->positionSet(0.0f, y);  // vt+4
            f32 f = (f32(l.row) + l.ratio) * 0.25f * kFrames;
            f = f <= 0.0f ? f - 0.5f : f + 0.5f;
            zd_HudElement& e = *l.element;
            if (e.frame() != i32(f) || (e.flags() & 4)) {
                e.frameSet(i32(f));
                e.flagsSet((e.flags() & ~4u) | 8u);
            }

            // (y steps by 5 from a whole row, so it's never 34: the "2" is never sent,
            // docs/known-bugs.md)
            if (y == kSecondY && lootFirst_) {
                event(firePlayer_, "DisplayLogLootEvent", {zd_FormatW(8, 7, "%d", 2)});
                lootFirst_ = false;
            }

            i++;
        } else {
            event(firePlayer_, "RemoveLogLootEvent", {lineName(l.id)});
            lootLines_.erase(lootLines_.begin() + std::ptrdiff_t(i));  // its element deleted
        }
    }

    lootTimer_ = dt + lootTimer_;
    if (kFadeAfter <= lootTimer_) {
        if (0.0f < lootAlpha_) {
            f32 a = lootAlpha_ - kFadeStep;
            lootAlpha_ = a;
            if (a <= 0.0f) a = 0.0f;
            if (zd_HudElement* c = elements_[2].get()) c->alphaSetIfChanged(a);
        }

        if (lootAlpha_ <= 0.0f) lootLogClear();
    }
}

void zd_Hud::lootLogClear() {
    // 0x1012E070: DisplayLogLootEvent("0"), the lines removed from the last (RemoveLogLootEvent and
    // the element deleted each), the id, the timer and the two flags reset
    event(firePlayer_, "DisplayLogLootEvent", {zd_FormatW(8, 7, "%d", 0)});
    while (!lootLines_.empty()) {
        event(firePlayer_, "RemoveLogLootEvent", {lineName(lootLines_.back().id)});
        lootLines_.pop_back();
    }

    lootNextId_ = 0;
    lootTimer_ = -1.0f;
    lootShown_ = false;
    lootFirst_ = false;
}

std::vector<zd_Hud::zd_LootLineInfo> zd_Hud::lootLines() const {
    std::vector<zd_LootLineInfo> out;
    for (const LootLine& l : lootLines_) out.push_back({l.id, l.row, l.kind, l.ratio});
    return out;
}

}  // namespace rabbids
