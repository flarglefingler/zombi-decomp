#include "Rabbids/Gameplay/Scanner/scanner_pickable.h"

#include <cmath>

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/AppAim/app_aim.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Gameplay/Doors/door.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Library/tuning.h"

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
    m_type = t.i("m_type");
    m_messageLdType = t.i("m_messageLdType");
    m_Text_Oasis_ID = t.i("m_Text_Oasis_ID");
    m_Code = t.i("m_Code");
    m_CodeDoor = t.key("m_CodeDoor");
    m_Mask_1000[0] = t.b("m_Mask_1000");
    m_Mask_1000[1] = t.b("m_Mask_0100");
    m_Mask_1000[2] = t.b("m_Mask_0010");
    m_Mask_1000[3] = t.b("m_Mask_0001");
    m_CCTVCameraHub = t.key("m_CCTVCameraHub");
    m_FakeCCTVCameraHub = t.key("m_FakeCCTVCameraHub");
    m_CCTVHubRelatedCameras = keys(values, "m_CCTVHubRelatedCameras");

    m_CCTVHubRelatedMiniMaps = keys(values, "m_CCTVHubRelatedMiniMaps");
    m_Use_Specific_MiniMap_Floor = t.b("m_Use_Specific_MiniMap_Floor");
    m_Specific_MiniMap_Floor_ID = t.i("m_Specific_MiniMap_Floor_ID");
    m_verticalOffset = t.f("m_verticalOffset");
    m_horizontalOffset = t.f("m_horizontalOffset");
    m_YOffset = t.f("m_YOffset");
    m_TvMarkerLocalOffset = t.v("m_TvMarkerLocalOffset");
    m_overrideMinDistance = t.b("m_overrideMinDistance");
    m_minDistance = t.f("m_minDistance");
    m_excludedObjects = keys(values, "m_excludedObjects");
    m_ScanDuration = t.f("m_ScanDuration");
    m_persistant = t.b("m_persistant");
    m_LD_Marked_And_Analyzed = t.b("m_LD_Marked_And_Analyzed");
}

ScannerPickable::~ScannerPickable() = default;

void ScannerPickable::reset() {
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

void ScannerPickable::update(f32 dt) {
    // 0x101E1350
    // The first update, with the AI manager's game manager (+0x44): the object into the game
    // manager's list (0x10288A10), but the Safe House's generator (the object's vt+0x60 key)
    GameManager* gm = GameManager::instance();
    if (firstUpdate_ && gm) {
        firstUpdate_ = false;
        if (object->saveKeyGet() != kGeneratorKey) gm->scannableAdd(object);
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
        if (m_type == kCctvHub || m_type == kCctvHubAnalysed || APPAim::blockerType(m_type)) {
            if (Universe* universe = Universe::instance()) {
                if (const auto record = universe->saves().scannerRead(object->saveKeyGet())) {
                    saved = true;
                    if (*record <= 2) {
                        const i32 previous = state_;
                        state_ = *record == 0 ? kNone : (*record == 1 ? kDetected : kAnalysed);
                        restored_ = *record != 0;
                        if (state_ != previous) scannerLog(4, object, m_type, state_);
                    }
                }
            }
        }

        if (!saved && m_LD_Marked_And_Analyzed) {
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
        } else if (m_type == kCctvHub || m_type == kCctvHubAnalysed) {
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
    if (state_ != state) scannerLog(4, object, m_type, state);
    state_ = state;
    if (!record || !(m_type == kCctvHub || m_type == kCctvHubAnalysed || APPAim::blockerType(m_type))) return;
    if (state != kNone && state != kDetected && state != kAnalysedOnce && state != kAnalysed) return;

    // 0x101E07C0: 0 none, 1 detected, 2 analysed (both transient and persistent).
    const u32 savedState = state == kDetected ? 1 : (analysed() ? 2 : 0);
    if (Universe* universe = Universe::instance()) universe->saves().scannerWrite(object->saveKeyGet(), savedState);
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
    const core::Vec3& o = m_TvMarkerLocalOffset;
    const core::Vec3 x = object->xAxisGet(), y = object->sightGet(), p = object->posGet();
    if (local && 0.01f < std::sqrt(o.x * o.x + o.y * o.y + o.z * o.z)) {
        return {p.x + x.x * o.x + y.x * o.y, p.y + x.y * o.x + y.y * o.y, p.z + o.z + x.z * o.x + y.z * o.y};
    }

    // A door's point is mirrored to the side `from` (the player's position) is on
    f32 sign = 1.0f;
    if (door_ && (from.x != 0.0f || from.y != 0.0f || from.z != 0.0f)) {
        if (0.0f < (from.y - p.y) * y.y + (from.x - p.x) * y.x + (from.z - p.z) * y.z) sign = -1.0f;
    }

    const f32 f = m_YOffset * sign;
    return {p.x + x.x * m_horizontalOffset + f * y.x, p.y + x.y * m_horizontalOffset + y.y * f,
            p.z + m_verticalOffset + x.z * m_horizontalOffset + y.z * f};
}

}  // namespace rabbids
