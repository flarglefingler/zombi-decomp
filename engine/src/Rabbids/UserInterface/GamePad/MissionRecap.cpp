#include "Rabbids/UserInterface/GamePad/MissionRecap.h"

#include <cstdio>
#include <string>
#include <vector>
#include <cmath>

#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudDrc.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Flow/Universe.h"

// MissionRecap (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   MissionRecap.cpp                  (no class of its own)
//   MissionRecap.cpp             (no class of its own)
//   MissionRecap.cpp           (no class of its own)

namespace Rabbids {

// rabbids::MissionRecap: its elements, readiness, reset and on. docs/gameplay/mission_recap.md.
namespace {

constexpr u32 kPlayer = 2;  // HUD_COMMANDER

}  // namespace

MissionRecap::MissionRecap(const reflx::View& values) : DRCApplication(values) {
    // 0x1020DE90
    soundList_.instances.push_back(0);  // (one slot, 0)
    description_ = std::make_unique<HudElement>("dps_missionRecap_description", kPlayer);
    scrollbar_ = std::make_unique<HudElement>("dps_missionRecap_scrollbar", kPlayer);
}

MissionRecap::~MissionRecap() = default;

void MissionRecap::reset() {
    // 0x1020FAD0
    DRCApplication::reset();  // 0x101CF890
    flags_ &= ~2u;
    field18C_ = 0;
    field130_ = 0;

    // (the counts 0: the items' elements and the zones are left as they are)
    for (auto& item : items_) (void)item.release();
    items_.clear();
    zones_.clear();
    shown_ = 0;
    selection_ = 0;
    rebuilt_ = true;
    remake_ = false;
    lines_ = 0;
    scrollbarZone_ = 0x80;
    scroll_ = 0;
    lastStickY_ = 0;
}

bool MissionRecap::ready() {
    // 0x1020E330
    if (!DRCApplication::ready()) return false;  // 0x101CF0B0
    Hud* hud = gameHud();                   // (the game manager's +0x44, its +0x508)
    if (!hud) return false;
    flags_ &= ~1u;
    field18C_ = 0;
    shown_ = 0;
    selection_ = 0;
    rebuilt_ = true;
    remake_ = false;
    lines_ = 0;
    scrollDrag_ = false;
    scrollbar_->elementCreate();    // vt+0x14

    description_->elementCreate();
    description_->placeRead();      // 0x101258C0
    description_->placeKnow();      // 0x101253C0
    descriptionY_ = description_->y();
    contentHeight_ = (description_->height() + description_->y()) - description_->y();
    scroll_ = 0;
    lastStickY_ = 0;
    sounds_.init(object);  // 0x10039B30
    soundList_ = SoundInstanceList{{-1}, -1};  // 0x10039B10 (+0x11C)
    if (hud->drcPart()) {
        // 0x1012B220(1)
        const char* argv[3] = {"1", "PRIMARY MISSIONS", ""};
        if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface)
            fire->eventCall(kPlayer, "switchMissionTypeEvent", 3, argv);
    }

    return true;
}

void MissionRecap::activeSet(bool on) {
    // 0x1020EC30
    DRCApplication::activeSet(on);  // 0x101CF350
    PlayerManager* c = controller_;
    if (!on) {
        descriptionY_ = 0;
        if (scrollbarZone_ != 0x80) {
            if (c) c->zoneRemove(scrollbarZone_);  // 0x10196BE0
            scrollbarZone_ = 0x80;
        }

        return;
    }

    remake_ = false;

    // (the DRC manager's +0x6D8 cleared: the tutorials' state's, [I] not mirrored, docs/deviations.md T160)
    if (manager_) manager_->elementsShow(this);  // 0x102AF880
    description_->visibleSet(true);  // (inline)
    description_->placeRead();       // 0x101258C0
    scrollbar_->placeRead();
    scrollbar_->placeKnow();         // 0x101253C0
    const f32 x0 = (((scrollbar_->x() + 2.0f) - 18.0f) + 213.0f) / 1280.0f;  // 0x101CF2A0(…, 2)
    const f32 y0 = (((scrollbar_->y() + 46.0f) - 45.5f) + 120.0f) / 720.0f;  // 0x101CF2E0(…, 2)
    const f32 x1 = (scrollbar_->x() + 2.0f + 18.0f + 213.0f) / 1280.0f;
    const f32 y1 = (scrollbar_->y() + 46.0f + 45.5f + 120.0f) / 720.0f;

    if (c) {
        if (scrollbarZone_ != 0x80) c->zoneRemove(scrollbarZone_);
        scrollbarZone_ = c->zoneAdd(x0, y0, x1, y1);  // 0x10196AF0
    }

    scrollFrame_ = 1;
    scrollDrag_ = false;
    descriptionY_ = 164.0f;
    scroll_ = 0;
    scrollbar_->framePlaySet(1, false);  // (inline 0x10096440)
    description_->placeKnow();
    description_->positionSet(description_->x(), 164.0f);  // vt+4
    description_->update(0.0f);                            // vt+0x10
}

// rabbids::MissionRecap's list: the active missions' items and the selected one's description and
// objectives on FIRe's player 2 (0x1020E200, 0x1020E4B0). docs/gameplay/mission_recap.md.
namespace {

void event(const char* name, const std::vector<std::string>& args) {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    fire->eventCall(kPlayer, name, u16(argv.size()), argv.data());  // vt+0xC
}

std::string itemName(u32 index) { return formatW(0x104, 0x103, "missionItem_%d", i32(index)); }

std::string number(i32 v) { return formatW(8, 7, "%d", v); }

// The HUD's GamePad part (the game HUD's +0xD8)
bool drcHud() {
    Hud* hud = gameHud();
    return hud && hud->drcPart();
}

}  // namespace

void MissionRecap::clear() {
    // 0x1020E200
    if (drcHud())
        for (u32 i = 0; i < items_.size(); i++) event("RemoveMissionRecapItemEvent", {itemName(i)});  // 0x1012AF10
    items_.clear();  // (each deleted, vt+0)
    shown_ = 0;
    PlayerManager* c = controller_;
    for (u32& zone : zones_)
        if (zone != 0x80) {
            if (c) c->zoneRemove(zone);  // 0x10196BE0
            zone = 0x80;
        }
    zones_.clear();
    for (u32 i = 0; i < lines_; i++) event("RemoveRecapObjectiveEvent", {number(i32(i))});  // 0x1012AF70
    lines_ = 0;
}

void MissionRecap::listUpdate(f32 dt) {
    // 0x1020E4B0
    if (!drcHud()) return;
    if (remake_) {
        remake_ = false;
        clear();  // 0x1020E200
    }

    MissionManager* mm = MissionManager::instance();  // DAT_1039602C
    const u32 count = mm ? mm->activeCount() : 0;     // 0x102E6A50 (+0xC0)
    PlayerManager* c = controller_;

    auto heightRead = [&] {
        description_->placeRead();  // 0x101258C0
        description_->placeKnow();  // 0x101253C0
        contentHeight_ = (description_->height() + description_->y()) - description_->y();
    };

    if (shown_ < count) {
        // The new active missions' items, each with its touch zone
        for (u32 i = shown_; i < count; i++) {
            const s_mission* m = mm->missionAt(u32(mm->activeIndexAt(i)));  // 0x102E6A20, 0x102E6B80
            std::string name = m ? MissionManager::text(m->oasisRankName) : std::string{};  // 0x102E6C80
            if (name.empty()) name = "(.. missing MISSION NAME)";  // ([I] an empty text taken as none)

            // 0x10129F30: AddMissionRecapItemEvent(name of the item, "1", the mission's name) and its element
            event("AddMissionRecapItemEvent", {itemName(i), "1", name});
            auto item = std::make_unique<HudElement>(itemName(i), kPlayer);
            item->elementCreate();  // vt+0x14
            item->positionSetRatio(0.0f, 0.0f, 1, true);  // 0x10125570
            item->visibleSet(true);  // (inline)
            item->alphaSetIfChanged(1.0f);  // (inline)
            item->rotationSet(0.0f);  // vt+0xC
            items_.push_back(std::move(item));
            rebuilt_ = true;
            const f32 y = f32(f64(i) * 0.112500004 + 0.36805555);
            zones_.push_back(c ? c->zoneAdd(0.0f, y, 0.45f, y + 0.08472222f) : 0x80);  // 0x10196AF0
        }

        heightRead();
    } else if (count < shown_) {
        // Fewer: the first item removed (only it, whichever mission went)
        event("RemoveMissionRecapItemEvent", {itemName(0)});  // 0x1012AF10(0)
        if (!items_.empty()) items_.erase(items_.begin());  // (deleted, 0x1020FA60)
        rebuilt_ = true;
        heightRead();
    }

    shown_ = count;
    u32 lines = 0;
    if (items_.empty()) {
        if (!rebuilt_) {
            rebuilt_ = false;
            return;
        }

        event("updateMissionDescriptionEvent", {"", "", "", "0"});  // 0x1012BDB0
    } else {
        for (u32 i = 0; i < items_.size(); i++) {
            HudElement& item = *items_[i];
            item.positionSet(0.0f, f32(f64(i) * 81.0));  // vt+4
            if (i == selection_ && rebuilt_) {
                event("selectRecapItemEvent", {number(i32(i))});
                const i32 index = mm ? mm->activeIndexAt(selection_) : -1;  // 0x102E6A20
                s_mission* m = mm ? mm->missionAt(u32(index)) : nullptr;  // 0x102E6B80

                // The objectives' lines, last first, each its text and a line feed into the text
                // (begun " ", 0x10009CF0), and its updateRecapObjectiveDescriptionEvent (0x1012BE10)
                std::string text = " ";
                auto line = [&](const std::string& t, bool validated) {
                    text += t;
                    text += "\n";
                    event("updateRecapObjectiveDescriptionEvent", {number(i32(lines)), t, number(validated ? 1 : 0)});
                    lines++;
                    heightRead();
                };

                if (m && !m->hasGenericObjective) {
                    for (i32 j = i32(m->objectives.size()) - 1; j >= 0; j--) {
                        const s_objective& o = m->objectives[size_t(j)];  // 0x102E6E00

                        // Active, or done but for mission 5's second and eighth
                        if (o.active || (o.validated && (index != 5 || (j != 1 && j != 7))))
                            line(MissionManager::text(o.oasisRankText), o.validated);  // 0x102E6D20
                    }
                } else if (m) {
                    // The generic objective's line (the menus' file 2, entry 1), then the done ones
                    const std::string generic = MissionManager::text(1);
                    if (!generic.empty()) line(generic, false);
                    for (i32 j = i32(m->objectives.size()) - 1; j >= 0; j--) {
                        if (index == 5 && (j == 1 || j == 7)) continue;
                        const s_objective& o = m->objectives[size_t(j)];
                        if (o.validated) line(MissionManager::text(o.oasisRankText), true);
                    }
                }

                // 0x102E6C80
                const std::string name = m ? MissionManager::text(m->oasisRankName) : std::string{};

                // 0x102E6A60
                const std::string description = m ? MissionManager::text(m->oasisRankDescription) : std::string{};
                event("updateMissionDescriptionEvent", {name, text, description, "1"});  // 0x1012BDB0
            }

            item.update(dt);  // vt+0x10
        }
    }

    if (rebuilt_) {
        for (u32 j = lines; j < lines_; j++) event("RemoveRecapObjectiveEvent", {number(i32(j))});  // 0x1012AF70
        lines_ = lines;
    }

    rebuilt_ = false;
}

// rabbids::MissionRecap's update (0x1020EF20): the list shown at the carousel's slide, the selection by
// the touch and the stick, the description scrolled by the right stick and its scrollbar.
// docs/gameplay/mission_recap.md.
namespace {

// The scroll's place, 0..172
f32 clampScroll(f32 v) { return v < 0.0f ? 0.0f : 172.0f < v ? 172.0f : v; }

}  // namespace

void MissionRecap::update(f32 dt) {
    // 0x1020EF20
    if (!(flags_ & 2u)) {
        if (ready())
            flags_ |= 2u;  // vt+0x80 (its result into +0xD0's 2)
        else
            flags_ &= ~2u;
    }

    iconsUpdate();  // vt+0x64 (the base's, 0x101CF600)
    const bool hidden = !on_ && !(manager_ && manager_->askedIs(type_));  // 0x102ABF60
    Hud* hud = gameHud();
    if (!(flags_ & 2u) || hidden) {
        clear();  // 0x1020E200
        scrollDrag_ = false;
        return;
    }

    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (hud && hud->drcPart() && fire)
        if (const HudElement* recap = hud->drcPart()->element(4))  // dps_missionRecap (the part's +0x18)
            fire->movieElementSetPosXY(kPlayer, recap->element(), 0.0f, (1.0f - 1.0f) * 480.0f);  // 0x102AAF80: 1
    PlayerManager* c = controller_;

    // An item's zone released: its mission selected
    for (u32 i = 0; i < zones_.size(); i++)
        if (c && c->zoneReleased(zones_[i]) && selection_ != i) {  // (+0x2A6 free, 0x10288D60, +0x2A3)
            selection_ = i;
            rebuilt_ = true;
        }
    if (!rebuilt_) {
        // The menus' stick (action 0x110 in set 1): up the previous mission, down the next one
        Gear::Vec3 stick{};
        if (c) c->menuStick(&stick);
        if (selection_ == 0 || stick.y < 0.5f) {
            MissionManager* mm = MissionManager::instance();
            if (stick.y <= -0.5f && -0.5f < lastStickY_ && mm && selection_ < mm->activeCount() - 1u) {
                selection_++;
                rebuilt_ = true;
            }
        } else if (lastStickY_ < 0.5f) {
            selection_--;
            rebuilt_ = true;
        }

        lastStickY_ = stick.y;
    }

    if (rebuilt_) {
        // A new selection: the scrollbar's zone back at its top, the scroll 0, the description at 164
        scrollbar_->placeKnow();  // 0x101253C0
        const f32 x0 = (((scrollbar_->x() + 2.0f) - 18.0f) + 213.0f) / 1280.0f;
        const f32 y0 = (((scrollbar_->y() + 46.0f) - 45.5f) + 120.0f) / 720.0f;
        const f32 x1 = (scrollbar_->x() + 2.0f + 18.0f + 213.0f) / 1280.0f;
        const f32 y1 = (scrollbar_->y() + 46.0f + 45.5f + 120.0f) / 720.0f;

        if (c) c->zoneMove(scrollbarZone_, x0, y0, x1, y1);  // 0x10197DE0
        scroll_ = 0;
        scrollbar_->framePlaySet(1, false);  // (inline 0x10096440)
        scrollFrame_ = 1;
        scrollDrag_ = false;
        description_->placeKnow();
        description_->positionSet(description_->x(), 164.0f);  // vt+4
    }

    description_->placeRead();  // 0x101258C0
    description_->placeKnow();
    contentHeight_ = (description_->height() + description_->y()) - description_->y();
    bool place = true;
    f32 y = descriptionY_;
    if (294.0f < contentHeight_) {
        scrollbar_->visibleSet(true);  // (inline)
        if (c && scrollbarZone_ < 0x80 && c->zonePressed(scrollbarZone_)) {
            scrollDrag_ = true;  // (+0x2A6 free, 0x10288D60, +0x2A1)
        } else if (c && (c->touchFlags() & 0x20) && scrollDrag_) {
            // The scrollbar let go: the scroll at its frame's place
            scrollDrag_ = false;
            scroll_ = f32(f64(u32(scrollFrame_ - 1)) * 1.7373737);
        }

        bool scrolled = false;
        if (!scrollDrag_) {
            // Action 0x107's vector (the right stick), up unless the options invert it (the
            // universe's +0x10D0), 200 a second
            Gear::Vec3 right{};
            if (c) c->menuStickRight(&right);
            if (0.5f < std::fabs(right.y)) {
                if (!(c && c->options.invertY)) right.y = -right.y;
                scroll_ = clampScroll(right.y * dt * 200.0f + scroll_);
                scrolled = true;
            }
        }

        if (!scrollDrag_ && !scrolled) {
            place = false;
        } else {
            // The drag's move on 720 lines (0x101CF200(…, 2)) over the scroll; the scrollbar's frame
            // (1..100), its zone, and the description's place
            f32 dy = 0;
            if (scrollDrag_ && c) dy = c->touchPosition().y - c->touchStart().y;  // +0x2C6C − +0x3378
            const f32 v = clampScroll(dy * 720.0f + scroll_);
            const f32 f = v * 0.57558143f;
            f32 whole = f32(i32(f));

            if (whole != f && 0.0f <= f) whole = whole + 1.0f;
            const i32 frame = i32(std::lrint(whole)) + 1;  // (FISTP, rounded)
            if (frame == scrollFrame_) {
                place = false;
            } else {
                scrollbar_->placeKnow();
                const f32 zx0 = (((scrollbar_->x() + 2.0f) - 18.0f) + 213.0f) / 1280.0f;
                const f32 zy0 =
                    (f32(f64(u32(i32(std::lrint(whole)))) * 1.7373737) + ((scrollbar_->y() + 46.0f) - 45.5f) + 120.0f) /
                    720.0f;
                const f32 zx1 = (scrollbar_->x() + 2.0f + 18.0f + 213.0f) / 1280.0f;

                if (c) c->zoneMove(scrollbarZone_, zx0, zy0, zx1, 91.0f / 720.0f + zy0);
                scrollbar_->framePlaySet(frame, false);
                scrollFrame_ = frame;
                description_->placeKnow();
                y = v * 0.0058139535f * (264.0f - contentHeight_) + 164.0f;
            }
        }
    } else {
        scrollbar_->visibleSet(false);  // (inline)
        scrollbar_->framePlaySet(1, false);
        description_->placeKnow();
    }

    if (place) description_->positionSet(description_->x(), y);  // vt+4
    listUpdate(dt);  // 0x1020E4B0
    scrollbar_->update(dt);  // vt+0x10
    description_->update(dt);
}

}  // namespace Rabbids
