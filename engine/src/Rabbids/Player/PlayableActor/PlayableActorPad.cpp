#include <algorithm>
#include <cmath>

#include "Abi/Input.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayableActor/HandArms.h"
#include "Rabbids/Player/PlayableActor/HandsHeld.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"

// PlayableActor's Prepper pad on the player's left hip and in the left hand (ZD_VR builds, docs/after-finishing/vr.md). Ours,
// not the game's: the model is the scanner's, the screen shows the minimap.
#ifdef ZD_VR

namespace Rabbids {
namespace {

// The pad on the hip from the head, in metres, and how near a hand takes it
constexpr f32 kHipLeft = 0.24f, kHipDown = 0.66f, kHipNear = 0.24f;
constexpr f32 kEdgeNear = 0.18f;  // the right hand from the free edge
constexpr f32 kLeanKept = 0.08f;  // seconds in which it comes to the left hand, left to it by the right one
constexpr f32 kHipFacesUp = 0.7f;  // of its screen's direction: seen from above

// The hips' heading: the head turns so far without them, and they come after it when it looks no further down than this
// (the sine), at so many of the difference a second. Looking down at the pad does not move it away
constexpr f32 kHeadAlone = 1.0f, kHeadLevel = -0.45f, kHipsFollow = 4.0f;

// The DRC manager's own sounds for a pocket (Mng_DRC_0.skm: HUD_DRC_Mng_Inventory_Pocket_Drag and _Drop)
constexpr i32 kTakenSound = 13, kStowedSound = 14;
// And its backpack's (_Bag_Drag, _Inventory_Out; the game plays _Inventory_In, 9, as it opens)
constexpr i32 kPulledSound = 3, kClosedSound = 10;

// The finger's tip from the screen, in metres: how near it makes the hand point and how far it stops, how far beside it and
// through it, and how near it touches and how far it stops
constexpr f32 kPointNear = 0.12f, kPointLeft = 0.17f, kPointAside = 0.03f, kPointThrough = 0.1f;
constexpr f32 kTouchNear = 0.004f, kTouchLeft = 0.015f;

// The tab, in parts of the screen: half its width for a finger, how little it moves in a tap, how far it is pulled for the
// backpack to go on by itself when let go, and how far for it to be there; the seconds in which it goes, and those the game
// has to open it
constexpr f32 kTabHalfWidth = 0.16f, kTabTap = 0.03f, kTabPulled = 0.3f, kTabThere = 0.85f;
constexpr f32 kTabSlides = 0.07f, kTabAsked = 0.5f;

void soundPlay(i32 item) {
    if (DRCManager* drc = DRCManager::instance()) drc->soundPlay(item);
}

f32 turnBetween(f32 from, f32 to) { return std::remainder(to - from, 2.0f * f32(M_PI)); }

Gear::Mat4 padAtHip(Gear::Vec3 head, f32 heading) {
    const Gear::Vec3 left{-std::sin(heading), std::cos(heading), 0};
    const Gear::Vec3 ahead = Gear::normalize(left * -1.0f - Gear::Vec3{0, 0, kHipFacesUp});
    const Gear::Vec3 right{-std::cos(heading), -std::sin(heading), 0};
    Gear::Mat4 pad;
    axisSet(pad, kAxisRight, right);
    axisSet(pad, kAxisAhead, ahead);
    axisSet(pad, kAxisUp, Gear::cross(right, ahead));
    axisSet(pad, kAxisPlace, head + left * kHipLeft - Gear::Vec3{0, 0, kHipDown});
    return pad;
}

}  // namespace

void PlayableActor::handPadUpdate(HandsHeld& hands, APPAim& application, f32 dt) {
    const Gear::Vec3 right = axisOf(hands.head, kAxisRight);
    const f32 heading = std::atan2(right.x, -right.y);  // of what is ahead: the right, turned a quarter to the left
    if (!handBodySet_) handBody_ = heading;
    handBodySet_ = true;
    const f32 turned = turnBetween(handBody_, heading);
    const bool level = axisOf(hands.head, kAxisAhead).z > kHeadLevel;
    handBody_ += turned - std::clamp(turned, -kHeadAlone, kHeadAlone);
    if (level) handBody_ += turnBetween(handBody_, heading) * (1.0f - std::exp(-kHipsFollow * dt));

    const Gear::Mat4 hip = padAtHip(axisOf(hands.head, kAxisPlace), handBody_);
    const Gear::Vec3 away = hands.at[kLeftHand] - axisOf(hip, kAxisPlace);
    if (hands.leftCloses && !handSupports_ && Gear::dot(away, away) < kHipNear * kHipNear) {
        handPad_ = true;
        handLeftLean_ = {};
        soundPlay(kTakenSound);
    }

    if (OBJ* model = application.scannerObject(); model && !model->controlRenderGet()) model->controlRenderSet(true);
    handPadShown_ = true;
    if (!handPad_) {
        application.padPlace(hip);
        return;
    }

    if (!hands.leftTracked) return;  // where it was
    Gear::Mat4 pad = handPadEdge(hands, dt);
    const Gear::Vec3 edge = axisOf(pad, kAxisPlace);
    const Gear::Vec3 leftEdge = edge - axisOf(pad, kAxisRight) * APPAim::handSpan();
    axisSet(pad, kAxisPlace, APPAim::padMiddle(pad, leftEdge));
    application.padPlace(pad);
    io::HandScreen screen = APPAim::padScreen(pad);
    handPadPoint(hands, screen.screen, screen.width, screen.height, dt);
    handPadTab(screen, dt);
    g_io_Interface->handScreenSet(screen);

    hands.bone[kLeftHand] = HandArms::padHand(kLeftHand, pad, leftEdge);

    const Gear::Vec3 toEdge = hands.at[kRightHand] - edge;
    hands.rightAtPad = Gear::dot(toEdge, toEdge) < kEdgeNear * kEdgeNear;
    hands.rightOnPad = hands.rightAtPad && scannerRaised_;
    if (hands.rightOnPad) hands.bone[kRightHand] = HandArms::padHand(kRightHand, pad, edge);
}

// The free edge of the pad in the left hand, with the pad's axes
Gear::Mat4 PlayableActor::handPadEdge(const HandsHeld& hands, f32 dt) {
    handLeftLean_ = HandArms::eased(handLeftLean_, std::exp(-dt / kLeanKept));
    Gear::Mat4 edge = hands.leftAim;
    axisSet(edge, kAxisPlace, hands.at[kLeftHand] + axisOf(edge, kAxisRight) * APPAim::handSpan());
    return edge * handLeftLean_;
}

// The right hand has something else, `held`. The scanner is the pad: up, it takes the left hand with it, and lowered it stays
// in that hand
void PlayableActor::handPadFromScanner(const void* held, const APPAim* scanner) {
    const bool leftOnScanner = handSupports_ && handScans_;
    handSupports_ = false;
    if (scanner) {
        handSupports_ = handPad_;
        handSupportSpot_ = handSupportAt_ = {-APPAim::handSpan(), 0, 0};
        handPadJoins_ = handPad_;
        handRightLean_ = {};
        handPad_ = handPadShown_ = false;
    } else if (leftOnScanner) {
        handPad_ = true;
    }

    handScans_ = scanner != nullptr;
    handHeld_ = held;
}

// The right hand by the screen is a finger, which touches it where its tip is on it and does not go through
void PlayableActor::handPadPoint(HandsHeld& hands, const Gear::Mat4& screen, f32 width, f32 height, f32) {
    const Gear::Vec3 tip = screen.inverse().transformPoint(hands.fingertip);
    const f32 reach = handPoints_ ? kPointLeft : kPointNear;
    handPoints_ = !scannerRaised_ && std::fabs(tip.x) < width * 0.5f + kPointAside &&
                  std::fabs(tip.z) < height * 0.5f + kPointAside && tip.y > -reach && tip.y < kPointThrough;
    if (!handPoints_) {
        handTouches_ = false;
        return;
    }

    const auto inside = [](f32 part) { return (part - APPAim::kPadMargin) / (1 - 2 * APPAim::kPadMargin); };
    const Gear::Vec3 at{inside(0.5f + tip.x / width), inside(0.5f - tip.z / height), 0};
    const bool over = at.x >= 0 && at.x <= 1 && at.y >= 0 && at.y <= 1;
    // Once on it, it stays on over the edge
    handTouches_ = tip.y > (handTouches_ ? -kTouchLeft : -kTouchNear) && (over || handTouches_);
    handTouch_ = {std::clamp(at.x, 0.0f, 1.0f), std::clamp(at.y, 0.0f, 1.0f), 0};

    Gear::Mat4 hand = HandArms::handPointing(hands.grip, handAim_);
    if (tip.y > 0) axisSet(hand, kAxisPlace, axisOf(hand, kAxisPlace) - axisOf(screen, kAxisAhead) * tip.y);
    hands.bone[kRightHand] = hand;
}

// The backpack's tab: at the top of the map, pulled down it brings the backpack with it, which the finger moves; all the way
// in, the tab turns over to the one that closes it, at the bottom, pushed up again. A touch that does not move does either
// too. The Wii U's own is cut from the PC's movie: its zones are left in the DRC manager (0x102AB000: +0x5C8 and +0x610, the
// middle of the two edges)
void PlayableActor::handPadTab(io::HandScreen& screen, f32 dt) {
    DRCManager* drc = DRCManager::instance();
    if (!drc) return;
    PadTab& tab = handTab_;
    const bool open = drc->currentGroupOne();
    if (tab.open != open) {
        if (!open)
            tab = {};  // closed, by whatever
        else if (tab.asked <= 0)
            tab.wanted = true;  // opened by the button
        tab.asked = 0;
        tab.open = open;
    }

    const bool began = handTouches_ && !tab.touched;
    tab.touched = handTouches_;
    if (!handTouches_) tab.spent = false;
    if (!open && tab.asked <= 0 && !drc->padOpens()) {
        tab = {};
        tab.touched = handTouches_;
        return;
    }

    const auto ask = [&] {
        if (open || tab.asked > 0) return;
        drc->padOpen();
        tab.asked = kTabAsked;
    };

    if (began && std::fabs(handTouch_.x - 0.5f) < kTabHalfWidth &&
        std::fabs(handTouch_.y - tab.middle()) < io::kPadTabHeight) {
        tab.pulled = true;
        tab.from = handTouch_.y - tab.slide;
        tab.moved = 0;
        soundPlay(kPulledSound);
    }

    if (tab.pulled) {
        const f32 rest = tab.back ? 1.0f : 0.0f;
        const f32 slide = std::clamp(handTouch_.y - tab.from, 0.0f, 1.0f);
        if (handTouches_) tab.slide = slide;
        tab.moved = std::max(tab.moved, std::fabs(tab.slide - rest));
        if (tab.moved > kTabTap) ask();

        // The finger cannot take it quite to the other edge
        const bool there = std::fabs(tab.slide - rest) > kTabThere;
        if (there || !handTouches_) {
            const bool turned = tab.moved <= kTabTap || std::fabs(tab.slide - rest) > kTabPulled;
            tab.wanted = turned != tab.back;
            if (tab.wanted) ask();
            if (!tab.wanted && tab.back) soundPlay(kClosedSound);
            tab.pulled = false;
            tab.spent = handTouches_;  // the rest of this touch is nothing's
        }
    } else {
        const f32 to = tab.wanted ? 1.0f : 0.0f;
        tab.slide = to + (tab.slide - to) * std::exp(-dt / kTabSlides);
        if (std::fabs(tab.slide - to) < 0.004f) tab.slide = to;
        if (tab.back != tab.wanted && tab.slide == to) {
            tab.back = tab.wanted;
            tab.out = 0;
        }

        if (open && !tab.wanted && tab.slide == 0) drc->closeAsk();
    }

    // The game may not have let it open
    if (tab.asked > 0 && (tab.asked -= dt) <= 0) tab.wanted = tab.pulled = false;

    tab.out = 1 + (tab.out - 1) * std::exp(-dt / kTabSlides);
    screen.slide = tab.slide;
    screen.tab = tab.middle();
    screen.tabBack = tab.back;
}

void PlayableActor::handPadMenuStart() {
    if (!handPad_ || !g_io_Interface) return;
    handState_.padMenu = true;  // before the frame's end, for the host not to take it for a menu of the window's
    g_io_Interface->handStateSet(handState_);
}

void PlayableActor::handPadDrop() {
    if (handPad_) soundPlay(kStowedSound);
    handPad_ = false;
}

void PlayableActor::handPadLeave() {
    handPadDrop();
    handBodySet_ = false;
    if (!handPadShown_) return;
    handPadShown_ = false;
    const DRCManager* drc = DRCManager::instance();
    const auto* application = drc ? dynamic_cast<const APPAim*>(drc->applicationAt(DRCManager::kAim)) : nullptr;
    if (OBJ* model = application ? application->scannerObject() : nullptr) model->controlRenderSet(false);
}

}  // namespace Rabbids

#endif
