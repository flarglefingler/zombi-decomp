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

// HudLogs (source): the HUD's text-like overlays. The loot log (the lines on the left that name what the player picks
// up: Hud::lootAdd, lootUpdate, lootLogClear, lootLines), the survivors' name tags (Hud::gamerTagAdd, gamerTagRemove),
// the dialogues' subtitle on the TV (hudSubtitle) and the hit screen's clip (HudHitScreen). All of them send FIRe
// events or movie-element changes through the interface; none of them draws anything itself.
// Was: hud_loot_log.cpp (the loot log), hud_gamertag.cpp (the name tags), hud_subtitle.cpp (hudSubtitle),
// hud_hit_screen.cpp (HudHitScreen).
// Specified in docs/gameplay/inventory.md 6.2 and 8 (the loot log), docs/gameplay/zombie_actor_fields.md 7 (the name
// tags), docs/gameplay/flow/dialogues.md 4 (the subtitle) and docs/formats/fire.md 2.3 (the player ids).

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
constexpr f32 kRowShare = 0.25f;     // 0x1031E734: the share of the frames that one row of the slide covers
constexpr f32 kSecondY = 34.0f;      // 0x1032DB30: DisplayLogLootEvent("2") there
constexpr f32 kFadeAfter = 8.0f;     // the seconds the log stays before it fades
constexpr f32 kFadeStep = 0.02f;     // the alpha it loses a frame while it fades
constexpr i32 kLevelUp = 8, kReplacing = 10;  // the kinds of a line: a level up, a line that replaces the first one

// The HUD's elements and ids the loot log works with.
constexpr size_t kLootContainerElement = 2;  // dps_logloot_container, the HUD's element 2
constexpr i32 kLootIdLimit = 100;            // the line ids count on from 0 and wrap after this one

// The items the achievements are told of when they are picked up (0x1012D4C0 -> 0x102B1310): types 532..534.
constexpr i32 kFirstCheckedItem = 532;
constexpr u32 kCheckedItemCount = 3;

// The sizes formatW is given for the numbers and names put into events: (size, count = size - 1) as the DLL's
// callers pass them to 0x102FDC20.
constexpr size_t kTinySize = 8;
constexpr size_t kTinyCount = 7;
constexpr size_t kShortSize = 0x20;
constexpr size_t kShortCount = 0x1F;
constexpr size_t kLongSize = 0x40;
constexpr size_t kLongCount = 0x3F;

constexpr size_t kMaxEventArguments = 5;  // the most arguments an event of this file carries (AddLogLootEvent)

void event(u32 player, const char* name, std::initializer_list<std::string> args) {
    if (!g_FIRe_FIRe_Interface) return;
    const char* argv[kMaxEventArguments] = {};
    u16 count = 0;
    for (const std::string& argument : args) argv[count++] = argument.c_str();
    g_FIRe_FIRe_Interface->eventCall(player, name, count, argv);
}

std::string lineName(i32 id) { return formatW(kShortSize, kShortCount, "logLootLine_%d", id); }
}  // namespace

void Hud::lootAdd(const std::string& text, i32 kind, i32 type, i32 count) {
    // 0x1012D4C0
    const i32 levelUp = kind == kLevelUp ? 1 : kind == kReplacing ? count : 0;
    std::string name = text;

    // 0x1012D4C0 -> 0x102B1310: items 532..534, before resolving the name.
    if (type != -1) {
        if (u32(type - kFirstCheckedItem) < kCheckedItemCount)
            if (AchievementManager* manager = AchievementManager::instance()) manager->itemCheck(type);
        name = GameManager::itemName(type);
    }

    if (!lootShown_) {
        event(firePlayer_, "DisplayLogLootEvent", {formatW(kTinySize, kTinyCount, "%d", 1)});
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

    for (LootLine& line : lootLines_) {
        line.ratio = 0.0f;
        line.row++;
    }

    // 0x1012D210: AddLogLootEvent(the line's name, the kind, the text, the count, the level up), the
    // line's element (0x101252B0) made and shown
    const i32 id = lootNextId_;
    const i32 shownCount = levelUp != 0 ? 1 : count;
    event(firePlayer_, "AddLogLootEvent",
          {lineName(id), formatW(kShortSize, kShortCount, "%d", kind), name,
           formatW(kShortSize, kShortCount, "%d", shownCount), formatW(kShortSize, kShortCount, "%d", levelUp)});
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
    if (HudElement* container = elements_[kLootContainerElement].get())
        container->alphaSetIfChanged(1.0f);  // dps_logloot_container
    if (kLootIdLimit < lootNextId_) lootNextId_ = 0;
}

void Hud::lootUpdate(f32 dt) {
    // 0x10130020's loot part
    if (lootTimer_ < 0.0f) return;
    for (size_t i = 0; i < lootLines_.size();) {
        LootLine& line = lootLines_[i];
        if (size_t(line.row) < kRows) {
            line.ratio = line.ratio + kSlide;
            if (1.0f <= line.ratio) line.ratio = 1.0f;
            const f32 y = (f32(line.row) + line.ratio) * kRowHeight;
            line.element->positionSet(0.0f, y);  // vt+4
            f32 frame = (f32(line.row) + line.ratio) * kRowShare * kFrames;
            frame = frame <= 0.0f ? frame - 0.5f : frame + 0.5f;
            HudElement& element = *line.element;
            if (element.frame() != i32(frame) || (element.flags() & HudElement::kFlagFramePlays)) {
                element.frameSet(i32(frame));
                element.flagsSet((element.flags() & ~HudElement::kFlagFramePlays) | HudElement::kFlagFrameToSend);
            }

            // (y steps by 5 from a whole row, so it's never 34: the "2" is never sent,
            // docs/known-bugs.md)
            if (y == kSecondY && lootFirst_) {
                event(firePlayer_, "DisplayLogLootEvent", {formatW(kTinySize, kTinyCount, "%d", 2)});
                lootFirst_ = false;
            }

            i++;
        } else {
            event(firePlayer_, "RemoveLogLootEvent", {lineName(line.id)});
            lootLines_.erase(lootLines_.begin() + std::ptrdiff_t(i));  // its element deleted
        }
    }

    lootTimer_ = dt + lootTimer_;
    if (kFadeAfter <= lootTimer_) {
        if (0.0f < lootAlpha_) {
            f32 alpha = lootAlpha_ - kFadeStep;
            lootAlpha_ = alpha;
            if (alpha <= 0.0f) alpha = 0.0f;
            if (HudElement* container = elements_[kLootContainerElement].get()) container->alphaSetIfChanged(alpha);
        }

        if (lootAlpha_ <= 0.0f) lootLogClear();
    }
}

void Hud::lootLogClear() {
    // 0x1012E070: DisplayLogLootEvent("0"), the lines removed from the last (RemoveLogLootEvent and
    // the element deleted each), the id, the timer and the two flags reset
    event(firePlayer_, "DisplayLogLootEvent", {formatW(kTinySize, kTinyCount, "%d", 0)});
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
    for (const LootLine& line : lootLines_) out.push_back({line.id, line.row, line.kind, line.ratio});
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
constexpr u16 kGamerTagAddArguments = 4;     // gamerTagAdderEvent: the tag, the name, the line, whether it is valid
constexpr u16 kGamerTagRemoveArguments = 1;  // gamerTagRemoverEvent: the tag
}  // namespace

HudElement* Hud::gamerTagAdd(i32 id, const std::string& name, i32 score, bool identity, OBJRef* zombie) {
    // 0x1012D2F0
    const std::string tag = formatW(kLongSize, kLongCount, "gamertag_%d", id);
    StringStruct label;
    if (PlayerManager* players = PlayerManager::instance()) label.owner = players->localizationMenuBank();  // +0x1000
    label.txtRank = kLabelText;
    label.subRank = 0;
    label.txdRank = kLabelEntry;
    const std::string line = formatW(kLongSize, kLongCount, "%s %d", label.text().c_str(), score);
    const std::string valid = formatW(kLongSize, kLongCount, "%d", identity ? 1 : 0);
    if (g_FIRe_FIRe_Interface) {
        const char* args[kGamerTagAddArguments] = {tag.c_str(), name.c_str(), line.c_str(), valid.c_str()};
        g_FIRe_FIRe_Interface->eventCall(firePlayer_, "gamerTagAdderEvent", kGamerTagAddArguments, args);  // vt+0xC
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
    const std::string tag = formatW(kShortSize, kShortCount, "gamertag_%d", id);
    if (g_FIRe_FIRe_Interface) {
        const char* args[kGamerTagRemoveArguments] = {tag.c_str()};
        g_FIRe_FIRe_Interface->eventCall(firePlayer_, "gamerTagRemoverEvent", kGamerTagRemoveArguments,
                                         args);  // vt+0xC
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

// The subtitle: the text goes to FIRe in pieces of 254 characters; the text language 0x1A is Japanese (TeXTs vt+0x18).
constexpr size_t kSubtitlePieceLength = 0xFE;
constexpr i32 kJapaneseLanguage = 0x1A;
constexpr f32 kMillisecondsPerSecond = 1000.0f;  // (the float 0x1032BC00)

// The arguments of the video player's events: two, or three with the third given.
constexpr u16 kVideoEventArguments = 2;
constexpr u16 kVideoEventArgumentsWithThird = 3;

// UTF-8: a byte 10xxxxxx continues a character that an earlier byte began.
constexpr u8 kUtf8ContinuationMask = 0xC0;
constexpr u8 kUtf8ContinuationTag = 0x80;

void videoEvent(const char* name, const std::string& first, const std::string& second,
                const std::string* third = nullptr) {
    if (!g_FIRe_FIRe_Interface) return;
    const char* argv[kVideoEventArgumentsWithThird] = {first.c_str(), second.c_str(), third ? third->c_str() : nullptr};
    g_FIRe_FIRe_Interface->eventCall(kVideoPlayer, name, third ? kVideoEventArgumentsWithThird : kVideoEventArguments,
                                     argv);
}

// The UTF-8 text's characters from `first`, at most `count` of them (the wide string's 0x102FDC20 with
// L"%ls" into 0xFF). [I] A character is a code point here where the original counts UTF-16 units
std::string piece(const std::string& text, size_t first, size_t count, size_t& next) {
    size_t begin = 0, skipped = 0;
    while (begin < text.size() && skipped < first) {
        begin++;
        while (begin < text.size() && (u8(text[begin]) & kUtf8ContinuationMask) == kUtf8ContinuationTag) begin++;
        skipped++;
    }

    size_t end = begin, taken = 0;
    while (end < text.size() && taken < count) {
        end++;
        while (end < text.size() && (u8(text[end]) & kUtf8ContinuationMask) == kUtf8ContinuationTag) end++;
        taken++;
    }

    next = first + taken;
    return text.substr(begin, end - begin);
}

size_t characters(const std::string& text) {
    size_t count = 0;
    for (char byte : text) count += (u8(byte) & kUtf8ContinuationMask) != kUtf8ContinuationTag;
    return count;
}
}  // namespace

void hudSubtitle(bool show, const char* text, f32 duration) {
    // 0x1012ED30
    const std::string flag = formatW(kTinySize, kTinyCount, "%d", show ? 1 : 0);
    videoEvent("pushSubtitleTextEvent", "0", "");
    if (text) {
        const std::string subtitle = text;

        // (each round's test reads the text's length again: pieces of 0xFE while the start is below it)
        for (size_t first = 0; first < characters(subtitle);) {
            size_t next = 0;
            const std::string chunk = piece(subtitle, first, kSubtitlePieceLength, next);
            videoEvent("pushSubtitleTextEvent", flag, chunk);
            first += kSubtitlePieceLength;
        }
    }

    const std::string milliseconds =
        formatW(kLongSize, kLongCount, "%f", f64(duration * kMillisecondsPerSecond));  // (the float 0x1032BC00)
    const i32 language = g_TeXTs_DialogSDK_Interface ? g_TeXTs_DialogSDK_Interface->textLanguageGet() : 0;
    const std::string japanese = formatW(kTinySize, kTinyCount, "%d", language == kJapaneseLanguage ? 1 : 0);

    videoEvent("displaySubtitleEvent", flag, milliseconds, &japanese);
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
    fire->movieElementSetVisible(player_, element_, (bits_ & kBitShown) != 0);
    fire->movieElementGotoFrame(player_, element_, frame_, false);
}

void HudHitScreen::elementCreate() {
    if (g_FIRe_FIRe_Interface) element_ = g_FIRe_FIRe_Interface->movieElementCreate(player_, dpsId_.c_str());
}

}  // namespace Rabbids
