#include "Rabbids/UserInterface/Hud/HudLogs.h"

#include <string>

#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"

// HudLogs (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   hud_loot_log.cpp               (no class of its own)
//   hud_gamertag.cpp               (no class of its own)
//   hud_subtitle.cpp               (no class of its own)
//   hud_hit_screen.cpp             (no class of its own)

namespace Rabbids {

// The HUD's loot log: the lines on the left that name what the player picks up or is given
// (HUD.feu's MessageLoot: logLootAdder, logLootRemover, displaylogLoot), added by the inventory's
// add (docs/gameplay/inventory.md 6.2) and slid down and faded by the HUD's update.
// docs/gameplay/inventory.md 8.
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
    g_FIRe_FIRe_Interface->eventCall(player, name, n, argv);
}

std::string lineName(i32 id) { return formatW(0x20, 0x1F, "logLootLine_%d", id); }
}  // namespace

void Hud::lootAdd(const std::string& text, i32 kind, i32 type, i32 count) {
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
        event(firePlayer_, "DisplayLogLootEvent", {formatW(8, 7, "%d", 1)});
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
          {lineName(id), formatW(0x20, 0x1F, "%d", kind), name, formatW(0x20, 0x1F, "%d", shownCount),
           formatW(0x20, 0x1F, "%d", levelUp)});
    LootLine line;
    line.element = std::make_unique<HudElement>(lineName(id), firePlayer_);
    line.element->elementCreate();  // vt+0x14
    line.element->visibleSet(true);
    line.id = id;
    line.kind = kind;
    lootNextId_++;
    lootLines_.push_back(std::move(line));
    lootTimer_ = 0.0f;
    lootFirst_ = true;
    lootAlpha_ = 1.0f;
    if (HudElement* c = elements_[2].get()) c->alphaSetIfChanged(1.0f);  // dps_logloot_container
    if (100 < lootNextId_) lootNextId_ = 0;
}

void Hud::lootUpdate(f32 dt) {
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
            HudElement& e = *l.element;
            if (e.frame() != i32(f) || (e.flags() & 4)) {
                e.frameSet(i32(f));
                e.flagsSet((e.flags() & ~4u) | 8u);
            }

            // (y steps by 5 from a whole row, so it's never 34: the "2" is never sent,
            // docs/known-bugs.md)
            if (y == kSecondY && lootFirst_) {
                event(firePlayer_, "DisplayLogLootEvent", {formatW(8, 7, "%d", 2)});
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
            if (HudElement* c = elements_[2].get()) c->alphaSetIfChanged(a);
        }

        if (lootAlpha_ <= 0.0f) lootLogClear();
    }
}

void Hud::lootLogClear() {
    // 0x1012E070: DisplayLogLootEvent("0"), the lines removed from the last (RemoveLogLootEvent and
    // the element deleted each), the id, the timer and the two flags reset
    event(firePlayer_, "DisplayLogLootEvent", {formatW(8, 7, "%d", 0)});
    while (!lootLines_.empty()) {
        event(firePlayer_, "RemoveLogLootEvent", {lineName(lootLines_.back().id)});
        lootLines_.pop_back();
    }

    lootNextId_ = 0;
    lootTimer_ = -1.0f;
    lootShown_ = false;
    lootFirst_ = false;
}

std::vector<Hud::LootLineInfo> Hud::lootLines() const {
    std::vector<LootLineInfo> out;
    for (const LootLine& l : lootLines_) out.push_back({l.id, l.row, l.kind, l.ratio});
    return out;
}

// The HUD's survivor name tags (the former survivor's zombie, rabbids::BunnyActor +0xE7A): the part of
// rabbids::Hud that 0x10094640's tail asks for once (the tag) and the zombie's teardown, and the HUD's
// own deletion, ask to remove (docs/gameplay/zombie_actor_fields.md 7).
//
// [V data, 2026-11-13] No shipped FIRe movie draws it: HUD.feu (FIRe's player 4, where the tag's event
// goes) has no listener of gamerTagAdderEvent / gamerTagRemoverEvent and no display object with a
// _fireDPSId "gamertag_<id>" (none of the nine HUD movies holds the string "gamer"), so the event
// reaches no listener, the element's movie element never exists (the element's update sends nothing
// while FIRe holds none) and nothing is drawn. The code runs as the DLL's all the same.
namespace {
constexpr i32 kLabelText = 7;       // 0x10010D10's text file (the menus' bank, as the rebirth log's)
constexpr i32 kLabelEntry = 0x31;   // its entry: the word before the score
}  // namespace

HudElement* Hud::gamerTagAdd(i32 id, const std::string& name, i32 score, bool identity, OBJRef* zombie) {
    // 0x1012D2F0
    const std::string tag = formatW(0x40, 0x3F, "gamertag_%d", id);
    StringStruct label;
    if (PlayerManager* pm = PlayerManager::instance()) label.owner = pm->localizationMenuBank();  // +0x1000
    label.txtRank = kLabelText;
    label.subRank = 0;
    label.txdRank = kLabelEntry;
    const std::string line = formatW(0x40, 0x3F, "%s %d", label.text().c_str(), score);
    const std::string valid = formatW(0x40, 0x3F, "%d", identity ? 1 : 0);
    if (g_FIRe_FIRe_Interface) {
        const char* args[4] = {tag.c_str(), name.c_str(), line.c_str(), valid.c_str()};
        g_FIRe_FIRe_Interface->eventCall(firePlayer_, "gamerTagAdderEvent", 4, args);  // vt+0xC
    }

    GamerTag entry;
    entry.element = std::make_unique<HudElement>(tag, firePlayer_);  // 0x101252B0
    entry.id = id;
    entry.zombie = zombie;
    HudElement* made = entry.element.get();
    tags_.push_back(std::move(entry));  // 0x10131790

    return made;
}

void Hud::gamerTagRemove(i32 id, bool partsDelete) {
    // 0x1012FBC0
    const std::string tag = formatW(0x20, 0x1F, "gamertag_%d", id);
    if (g_FIRe_FIRe_Interface) {
        const char* args[1] = {tag.c_str()};
        g_FIRe_FIRe_Interface->eventCall(firePlayer_, "gamerTagRemoverEvent", 1, args);  // vt+0xC
    }

    for (size_t i = 0; i < tags_.size(); i++) {
        GamerTag& entry = tags_[i];
        if (entry.id != id || !entry.element) continue;
        entry.element.reset();  // the element's destructor (vt+0), 0x10125350
        if (!partsDelete) {
            tags_.erase(tags_.begin() + i);  // 0x10131290
            return;
        }

        // The zombie, if its reference still resolves, no longer holds the element (+0xEB4)
        if (entry.zombie && g_AIFunctionTable)
            if (OBJ* object = g_AIFunctionTable->SCR_ObjRefResolve(entry.zombie))
                if (BunnyActor* actor = instanceOf<BunnyActor>(object)) actor->gamerTagForget();  // 0x10049490

        return;
    }
}

namespace {
constexpr u32 kVideoPlayer = 9;  // HUD_VIDEO (docs/formats/fire.md 2.3)

void videoEvent(const char* name, const std::string& a, const std::string& b, const std::string* c = nullptr) {
    if (!g_FIRe_FIRe_Interface) return;
    const char* argv[3] = {a.c_str(), b.c_str(), c ? c->c_str() : nullptr};
    g_FIRe_FIRe_Interface->eventCall(kVideoPlayer, name, c ? 3 : 2, argv);
}

// The UTF-8 text's characters from `first`, at most `count` of them (the wide string's 0x102FDC20 with
// L"%ls" into 0xFF). [I] A character is a code point here where the original counts UTF-16 units
std::string piece(const std::string& text, size_t first, size_t count, size_t& next) {
    size_t i = 0, chars = 0;
    while (i < text.size() && chars < first) {
        i++;
        while (i < text.size() && (u8(text[i]) & 0xC0) == 0x80) i++;
        chars++;
    }

    size_t j = i, taken = 0;
    while (j < text.size() && taken < count) {
        j++;
        while (j < text.size() && (u8(text[j]) & 0xC0) == 0x80) j++;
        taken++;
    }

    next = first + taken;
    return text.substr(i, j - i);
}

size_t characters(const std::string& text) {
    size_t n = 0;
    for (char c : text) n += (u8(c) & 0xC0) != 0x80;
    return n;
}
}  // namespace

void hudSubtitle(bool show, const char* text, f32 duration) {
    // 0x1012ED30
    const std::string flag = formatW(8, 7, "%d", show ? 1 : 0);
    videoEvent("pushSubtitleTextEvent", "0", "");
    if (text) {
        const std::string t = text;

        // (each round's test reads the text's length again: pieces of 0xFE while the start is below it)
        for (size_t first = 0; first < characters(t);) {
            size_t next = 0;
            const std::string p = piece(t, first, 0xFE, next);
            videoEvent("pushSubtitleTextEvent", flag, p);
            first += 0xFE;
        }
    }

    const std::string ms = formatW(0x40, 0x3F, "%f", f64(duration * 1000.0f));  // (the float 0x1032BC00)
    const i32 language = g_TeXTs_DialogSDK_Interface ? g_TeXTs_DialogSDK_Interface->textLanguageGet() : 0;
    const std::string japanese = formatW(8, 7, "%d", language == 0x1A ? 1 : 0);

    videoEvent("displaySubtitleEvent", flag, ms, &japanese);
}

HudHitScreen::HudHitScreen(const std::string& dpsId, i32 frame, u32 player)
    : player_(player), dpsId_(dpsId), frame_(frame) {}

HudHitScreen::~HudHitScreen() {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (element_ != -1 && fire && fire->playerActiveGet(player_)) {
        fire->movieElementRemove(player_, element_);
        element_ = -1;
    }
}

void HudHitScreen::update() {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || !fire->isMovieElementValid(player_, element_)) return;
    fire->movieElementSetAlpha(player_, element_, alpha_);
    fire->movieElementSetVisible(player_, element_, (bits_ & 1) != 0);
    fire->movieElementGotoFrame(player_, element_, frame_, false);
}

void HudHitScreen::elementCreate() {
    if (g_FIRe_FIRe_Interface) element_ = g_FIRe_FIRe_Interface->movieElementCreate(player_, dpsId_.c_str());
}

}  // namespace Rabbids
