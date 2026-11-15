#include "rabbids/gpe/scanner/scanner_pickable.h"

#include <cmath>

#include "rabbids/class_registration.h"
#include "rabbids/drc/app_aim.h"
#include "rabbids/flow/flow_log.h"
#include "rabbids/flow/universe.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/gpe/door.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/ai_manager.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/tuning.h"

namespace rabbids {

namespace {

// The object 0x101E1350 leaves out of the game manager's list: the Safe House's generator
// (GPE_Generator.obj, its key)
constexpr u32 kGeneratorKey = 0x51114878;

std::vector<u32> keys(const reflx::View& v, const char* name) {
    std::vector<u32> out;
    for (size_t i = 0, n = v.arraySize(name); i < n; i++) out.push_back(v.keyElement(name, i).value_or(0));
    return out;
}

}  // namespace

ScannerPickable::ScannerPickable(const reflx::View& values) {
    // 0x101DED40 (the lists empty) with the reflected fields (0x101E1900)
    Tuning t(values, kClassName);
    type_ = t.i("m_type");
    messageLdType_ = t.i("m_messageLdType");
    textOasisId_ = t.i("m_Text_Oasis_ID");
    code_ = t.i("m_Code");
    codeDoor_ = t.key("m_CodeDoor");
    masks_[0] = t.b("m_Mask_1000");
    masks_[1] = t.b("m_Mask_0100");
    masks_[2] = t.b("m_Mask_0010");
    masks_[3] = t.b("m_Mask_0001");
    cctvCameraHub_ = t.key("m_CCTVCameraHub");
    fakeCctvCameraHub_ = t.key("m_FakeCCTVCameraHub");
    cctvHubRelatedCameras_ = keys(values, "m_CCTVHubRelatedCameras");

    cctvHubRelatedMiniMaps_ = keys(values, "m_CCTVHubRelatedMiniMaps");
    useSpecificFloor_ = t.b("m_Use_Specific_MiniMap_Floor");
    floor_ = t.i("m_Specific_MiniMap_Floor_ID");
    verticalOffset_ = t.f("m_verticalOffset");
    horizontalOffset_ = t.f("m_horizontalOffset");
    yOffset_ = t.f("m_YOffset");
    tvMarkerLocalOffset_ = t.v("m_TvMarkerLocalOffset");
    overrideMinDistance_ = t.b("m_overrideMinDistance");
    minDistance_ = t.f("m_minDistance");
    excludedObjects_ = keys(values, "m_excludedObjects");
    scanDuration_ = t.f("m_ScanDuration");
    persistant_ = t.b("m_persistant");
    ldMarkedAndAnalyzed_ = t.b("m_LD_Marked_And_Analyzed");
}

ScannerPickable::~ScannerPickable() = default;

void ScannerPickable::zd_Reset() {
    // 0x101E1880 (+0xC0 as a word: the first update to come, +0xC1 clear)
    firstUpdate_ = true;
    scanning_ = false;
    retired_ = false;
    state_ = kNone;
    hasScanner_ = false;
    classified_ = false;
    door_ = nullptr;
    restoreRead_ = false;
    time_ = 0;
    destructible_ = false;
    destructibleAlt_ = restored_ = flagE6_ = flagE7_ = false;  // +0xE4 as a dword
}

void ScannerPickable::zd_Update(f32 dt) {
    // 0x101E1350
    // The first update, with the AI manager's game manager (+0x44): the object into the game
    // manager's list (0x10288A10), but the Safe House's generator (the object's vt+0x60 key)
    GameManager* gm = GameManager::instance();
    if (firstUpdate_ && gm) {
        firstUpdate_ = false;
        if (object->zd_SaveKeyGet() != kGeneratorKey) gm->scannableAdd(object);
    }

    // Nothing more until the DRC manager has its application 18, the scanner's (0x102AABF0(0x12))
    if (!hasScanner_) {
        DRCManager* drc = DRCManager::instance();
        if (drc && drc->applicationAt(DRCManager::kAim)) hasScanner_ = true;
        if (!hasScanner_) return;
    }

    time_ = time_ + dt;
    classify();  // 0x101E08D0

    // 0x101DF590 -> 0x101BE5D0 -> 0x101E0770. A saved zero also overrides the LD default.
    if (!restoreRead_) {
        bool saved = false;
        if (type_ == kCctvHub || type_ == kCctvHubAnalysed || APPAim::blockerType(type_)) {
            if (Universe* universe = Universe::instance()) {
                if (const auto record = universe->saves().scannerRead(object->zd_SaveKeyGet())) {
                    saved = true;
                    if (*record <= 2) {
                        const i32 previous = state_;
                        state_ = *record == 0 ? kNone : (*record == 1 ? kDetected : kAnalysed);
                        restored_ = *record != 0;
                        if (state_ != previous) zd_ScannerLog(4, object, type_, state_);
                    }
                }
            }
        }

        if (!saved && ldMarkedAndAnalyzed_) {
            state_ = kAnalysed;
            restored_ = true;
        }

        restoreRead_ = true;
    }

    if (restored_) {
        flagE6_ = flagE7_ = true;  // (+0xE6 as the word 0x101)
        if (door_ && state_ == kAnalysed && (door_->initialState() == 1 || door_->initialState() == 2)) {
            retired_ = true;
            restored_ = false;
        } else if (type_ == kCctvHub || type_ == kCctvHubAnalysed) {
            // The hub's result (0x101DFB80), then, done, its mark (0x101DF190(its object, −1, none, 0, 0):
            // the game manager's markers)
            if (result(object)) {
                restored_ = false;
                mark(object, -1, nullptr, 0, 0);
            }
        } else {
            mark(object, -1, nullptr, 0, 0);  // 0x101DF190
            restored_ = false;
        }
    }
    // (A zombie (type 1) with the scanner's m_DBG_Display_Virucide (+0x1D9): its puppet's
    // EXTRACTION / VIRUCIDE debug text over its head, STR_DisplayViewport_W: [I] not mirrored)
}

void ScannerPickable::stateSet(i32 state, bool record) {
    // 0x101E0800: only hubs and blocker types, and only stable scan states, write a record.
    if (state_ != state) zd_ScannerLog(4, object, type_, state);
    state_ = state;
    if (!record || !(type_ == kCctvHub || type_ == kCctvHubAnalysed || APPAim::blockerType(type_))) return;
    if (state != kNone && state != kDetected && state != kAnalysedOnce && state != kAnalysed) return;

    // 0x101E07C0: 0 none, 1 detected, 2 analysed (both transient and persistent).
    const u32 savedState = state == kDetected ? 1 : (analysed() ? 2 : 0);
    if (Universe* universe = Universe::instance()) universe->saves().scannerWrite(object->zd_SaveKeyGet(), savedState);
}

void ScannerPickable::focusRelease() {
    // 0x101E0890
    if (!focused_) return;
    if (state_ == kDetecting || state_ == kAnalysing) {
        stateSet(kNone, true);
        scanning_ = false;
    }

    focused_ = false;
}

core::Vec3 ScannerPickable::point(bool local, const core::Vec3& from) const {
    // 0x101E0000
#pragma clang fp contract(off)
    const core::Vec3& o = tvMarkerLocalOffset_;
    const core::Vec3 x = object->zd_XAxisGet(), y = object->zd_SightGet(), p = object->zd_PosGet();
    if (local && 0.01f < std::sqrt(o.x * o.x + o.y * o.y + o.z * o.z)) {
        return {p.x + x.x * o.x + y.x * o.y, p.y + x.y * o.x + y.y * o.y, p.z + o.z + x.z * o.x + y.z * o.y};
    }

    // A door's point is mirrored to the side `from` (the player's position) is on
    f32 sign = 1.0f;
    if (door_ && (from.x != 0.0f || from.y != 0.0f || from.z != 0.0f)) {
        if (0.0f < (from.y - p.y) * y.y + (from.x - p.x) * y.x + (from.z - p.z) * y.z) sign = -1.0f;
    }

    const f32 f = yOffset_ * sign;
    return {p.x + x.x * horizontalOffset_ + f * y.x, p.y + x.y * horizontalOffset_ + y.y * f,
            p.z + verticalOffset_ + x.z * horizontalOffset_ + y.z * f};
}

}  // namespace rabbids
