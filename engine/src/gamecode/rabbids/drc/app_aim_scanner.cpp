// rabbids::APPAim's scanner (mode 3): its levels, its activation, its look, its opening and closing,
// the focus (docs/gameplay/scanner.md 3).
#include <cmath>

#include "rabbids/camera/cam_base_camera.h"
#include "rabbids/camera/cam_playable_actor_camera.h"
#include "rabbids/class_registration.h"
#include "rabbids/drc/app_aim.h"
#include "rabbids/flow/flow_log.h"
#include "rabbids/gpe/pickable_object.h"
#include "rabbids/gpe/scanner/scanner_pickable.h"
#include "rabbids/hud/hud_element.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/managers/viewport_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/puppet/human_puppet.h"

namespace rabbids {

zd_OBJ* APPAim::Target::object() const { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }

void APPAim::levelsUpdate() {
    // 0x101DCFF0
    const PlayerManager* pm = PlayerManager::instance();
    const zd_Player* gp = pm ? pm->player(0) : nullptr;  // 0x102DBCF0(0)
    const i32 level = gp ? gp->drcLevel : 0;               // 0x1019A070
    analysePickUps_ = 2 < level;
    analyseZombies_ = 2 < level;
    analyseMessages_ = 3 < level;
    drcLevel_ = level;
    const bool on = 1 < level;
    scannerEnabled_ = detectCctv_ = analyseCctv_ = detectBlockers_ = on;
    analyseBlockers_ = detectPickUps_ = detectZombies_ = detectMessages_ = on;
    doorHackingDevice_ = 4 < level;
    if (4 < level) {
        levelClass_ = 3;
        distanceDetection_ = rangeHigh_;
    } else if (level < 3) {
        levelClass_ = 1 < level ? 1 : 0;
        distanceDetection_ = 1 < level ? rangeShort_ : 0.0f;
    } else {
        levelClass_ = 2;
        distanceDetection_ = rangeMedium_;
    }
}

bool APPAim::blockerType(i32 type) {
    // 0x101DA430
    switch (type) {
        case 0xE: case 0x10: case 0x12: case 0x14: case 0x16: case 0x18: case 0x1A:
        case 0x35: case 0x36: case 0x37: case 0x52: case 0x53:
            return true;
        default:
            return false;
    }
}

bool APPAim::doorHackingDevice(const ScannerPickable* p) const {
    // 0x101DB2D0
    if (!doorHackingDevice_) return false;
    return (p && (p->type() == 0x12 || p->type() == 0x16)) || deviceScan_;
}

f32 APPAim::scanDuration(const ScannerPickable* p) const {
    // 0x101DAFF0: an m_ScanDuration of 0 or more gives 1 (fld1), not the duration (docs/known-bugs.md
    // #117)
    if (doorHackingDevice_ && ((p && (p->type() == 0x12 || p->type() == 0x16)) || deviceScan_)) return doorHackingDuration_;
    if (p && 0.0f <= p->scanDuration()) return 1.0f;
    return scanDurationDefault_;
}

bool APPAim::analysable(i32 type) {
    // 0x101D8A10
    levelsUpdate();
    if (!scannerEnabled_) return false;
    if (blockerType(type)) return analyseBlockers_;
    switch (type) {
        case ScannerPickable::kZombie: return analyseZombies_;
        case ScannerPickable::kLoot: case 0x4D: case 0x4E: return detectMessages_;  // (+0x192)
        case ScannerPickable::kCctvHub: case ScannerPickable::kCctvHubAnalysed: return analyseCctv_;
        case 0x4B: return analyseMessages_;
        case ScannerPickable::kMiniMapObjective: return true;
        case 0x57: return false;
        default: return analysePickUps_;
    }
}

bool APPAim::scanOver(const ScannerPickable* p) {
    // 0x101D82E0
    if (p->type() == ScannerPickable::kMiniMapObjective) return true;
    if (!p->scanKnown()) return false;
    const i32 t = p->type();
    levelsUpdate();
    if (doorHackingDevice_ && (t == 0x12 || t == 0x16)) return false;
    if (p->analysed()) return true;
    return !analysable(t);
}

void APPAim::focusSet(const Target& t) {
    // 0x101DB380
    if (t.pickable != focus_.pickable) focusClear();
    if (t.pickable && !t.pickable->focused()) {
        zd_ScannerLog(3, t.pickable->object, t.pickable->type(), t.pickable->state());  // (tools)
        t.pickable->focusedSet(true);
        if (scanOver(t.pickable)) focusOver_ = true;
    }
    focus_ = t;
}

void APPAim::focusClear() {
    // 0x101DB310(0) / 0x101DB380's release (with the pickable changing)
    linesClear(4);  // 0x101DB180(4)
    if (focus_.pickable) focus_.pickable->focusRelease();  // 0x101E0890
    focusOver_ = false;  // +0x380
    revealTime_ = 0.0f;  // +0x384
    focus_.clear();
    lootState_ = 0;
    deviceScan_ = false;
}

void APPAim::scannerActiveSet(bool on) {
    // 0x101DB490's mode-3 parts. ([I] Not mirrored: the GamePad's fade (0x101DB420), its touch zones
    // (0x10196AF0 / 0x10196BE0), the pad's model (0x102B8A60), the DRC manager's touch requests
    // (0x102AC460).)
    if (!on) {
        // The ambient and the scan's loop stopped (0x1003A440 on +0x528 and +0x53C), the look off
        if (ambientPlaying_) {
            soundListStop(ambient_);
            ambientPlaying_ = false;
        }
        if (scanPlaying_) {
            soundListStop(scanLoop_);
            scanPlaying_ = false;
        }
        if (scannerShown_) scannerLook(false);  // 0x101D88C0
        return;
    }
    // On: the main puppet out of viewport 0 (0x101D8090, the time on not counted yet)
    sightViews();
    // The ambient (item 1 into +0x528) and the look (0x101D8640), once (+0x55C's 8)
    if (!ambientPlaying_) {
        sounds_.play(ambient_, 1, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);  // 0x10039F00
        scannerLook(true);
        ambientPlaying_ = true;
    }
    if (focus_.pickable) focusClear();  // 0x101DB310(0)
    bestDistance_ = 1e6f;
    bestScreen_ = 99.9f;  // (0x42C7CCCD)
    previousFocus_.clear();
    scanning_.clear();
    // The DRC manager's elements (0x102AF880 with this one)
    if (manager_) manager_->elementsShow(this);
    scannerShown_ = true;  // +0x3B9 (never cleared: every later close hides the look again)
    // (+0x3C0 cleared; 0x101D83E0(0, 1): the HUD's scanner page 0, [I] its GamePad part's 0x1000A660)
    lootState_ = 0;
    deviceScan_ = false;
}

void APPAim::scannerLook(bool on) {
    // 0x101D8640 / 0x101D88C0: the worlds' post-process modifiers of class 0x28, 0xCB off and 0xCC on
    // (the scanner's), or the other way round
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (zd_MDF* m = ai.WOR_MDFGetByID(0x28, 0xCB)) ai.MDF_ControlApplySet(m, on ? 0 : 1);
    if (zd_MDF* m = ai.WOR_MDFGetByID(0x28, 0xCC)) ai.MDF_ControlApplySet(m, on ? 1 : 0);
    // (The blue light (m_BlueLight_Object, ScannerBlueLight.obj, placed 3 cm along its sight, 0x101D8520)
    // and its third-person flares (VFX_BlueLight_Third(_Flare).obj) shown or hidden: [I] not loaded
    // here, docs/deviations.md T90)
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    if (on) {
        // The torch's state kept (+0x950 into +0x3C1) and the torch off (0x100E2470(0, 0, 1))
        torchWasOn_ = actor && actor->flashLightOn();
        if (actor) actor->flashLightSetOn(false, false);
    } else if (actor) {
        actor->flashLightSetOn(torchWasOn_, false);  // 0x100E2470(+0x3C1, 0, 0)
    }
    if (manager_) manager_->eventSet(on ? 0x400000u : 0x800000u);
}

void APPAim::scannerOpening() {
    // 0x101D6CF0's mode-3 part, then its common end
    sightViews();  // 0x101D8090
    scanning_.clear();
    if (focus_.pickable) focusClear();  // 0x101DB310(0)
    // (The GamePad's touch zone 0x10196AF0: [I] not mirrored)
    openingZoom_ = scannerFocal_;  // +0x2B8 = m_ScannerFocal (+0xEC)
    // The view's base (the common part, once an activation, +0x55C's 2): the player camera's matrix
    // (its view object, vt+0x54 -> vt+0x3C, +0x2BC), the yaw 0, the pitch the actor's puppet's
    // (vt+0x94(0)'s vt+0x104, +0x2B0), the base levelled by it (its Y and Z turned by −pitch)
    if (player_ && player_->camera() && player_->camera()->viewObject()) {
        player_->camera()->viewObject()->zd_MatrixGetM44(&viewBase_);
        const HumanPuppet* p = player_->actor ? player_->actor->puppet() : nullptr;
        viewPitch_ = p ? p->pitch() : 0.0f;
        viewYaw_ = 0.0f;
        viewTurnPitch(viewBase_, -viewPitch_);
    }
    // The object's CAM_BaseCamera (0x1001AE70) in the game player's camera slot 1 with that zoom, and
    // the views laid out (0x102DF440)
    camera_ = instanceOf<CAM_BaseCamera>(object);
    if (player_) {
        player_->cameraSet(1, camera_);
        if (player_->cameras[1]) player_->cameras[1]->zoom = openingZoom_;
    }
    if (ViewportManager* views = ViewportManager::instance()) views->layout();
    scopeViewUpdate();
    // After vt+0x98 in the original: the candidates emptied; the zombies' virucide channels
    // (0x10291E90(9), 0x1027B550(0x20 / 0x21, 1, 0x7F): [I] the virucide isn't mirrored); each of the
    // game manager's pickables that's a pickup with its highlight's third group on (0x10169C50)
    candidates_.clear();
    if (const GameManager* gm = GameManager::instance())
        for (zd_OBJRef* r : gm->scannables())
            if (zd_OBJ* o = g_AIFunctionTable->SCR_ObjRefResolve(r))
                if (PickableObject* p = instanceOf<PickableObject>(o)) p->display(p->shown34(), p->shown33(), true);
}

void APPAim::scannerViewUpdate() {
    // 0x101D6100, mode 3: the look's input (action 0x11's: the mouse through the input map's
    // +0x2CF8 / +0x2CFC, doubled and smoothed over m_Gyro_ScannerValueMaxStore_ForSmooth samples, or
    // the stick × m_Pad_CoefRotationFromAimView_Scanner), by dt, turns the base: the yaw (+0x2B4,
    // unlimited in this mode) about Z, then the pitch (+0x2B0, within m_MaxVerticalAngle) about X.
    // [I] The input stands as the actor's look this frame (its yaw and pitch, +0x880 / +0x894: the
    // mouse's and the stick's as the player's camera takes them, docs/deviations.md T90). Then the
    // translation: the actor's puppet's head (vt+0x94(0)'s vt+0xF0) 0.17 m along the sight
#pragma clang fp contract(off)
    const PlayableActor* a = player_ ? player_->actor : nullptr;
    if (!a || !object) return;
    viewYaw_ = viewYaw_ + a->yawInput();
    const f32 limit = maxVerticalAngle_ * 0.017453292f;
    const f32 pitch = a->pitchInput() + viewPitch_;
    if (limit <= std::fabs(pitch))
        viewPitch_ = (pitch < 0.0f ? -1.0f : 1.0f) * limit;
    else
        viewPitch_ = pitch;
    core::Mat4 m = viewBase_;
    viewTurnYaw(m, viewYaw_);
    viewTurnPitch(m, viewPitch_);
    const core::Vec3 head = a->eye();
    m.m[12] = m.m[4] * 0.17f + head.x;
    m.m[13] = head.y + m.m[5] * 0.17f;
    m.m[14] = head.z + m.m[6] * 0.17f;
    object->zd_MatrixSetM44(&m);  // (the object's vt+0x40)
}

void APPAim::viewTurnYaw(core::Mat4& m, f32 angle) {
    // 0x101D6100: the X, Y and Z rows' x and y turned by the angle about Z
#pragma clang fp contract(off)
    const f32 c = std::cos(angle), s = std::sin(angle);
    for (int r = 0; r < 3; r++) {
        f32* v = &m.m[r * 4];
        const f32 x = v[0], y = v[1];
        v[1] = c * y + x * s;
        v[0] = x * c - s * y;
    }
}

void APPAim::viewTurnPitch(core::Mat4& m, f32 angle) {
    // 0x101D6100 / 0x101D6CF0: the Y row turned toward Z by the angle (Y c + Z s, Z c − Y s)
#pragma clang fp contract(off)
    const f32 c = std::cos(angle), s = std::sin(angle);
    for (int i = 0; i < 3; i++) {
        const f32 y = m.m[4 + i], z = m.m[8 + i];
        m.m[4 + i] = s * z + y * c;
        m.m[8 + i] = c * z - y * s;
    }
}

void APPAim::scannerClosing() {
    // 0x101D74B0's end: the DRC manager's 0x800000 once the scanner was shown (+0x3B9; +0x3B8 its copy)
    if (scannerShown_ && manager_) manager_->eventSet(0x800000u);
    // Its mode-3 part
    display(false, 1, nullptr, 1);  // 0x101D9960(0, 1, 0, −1, 1)
    // (the HUD part's +0x14 element hidden: [I] its element isn't made here)
    const GameManager* gm = GameManager::instance();
    if (gm)
        for (zd_OBJRef* r : gm->scannables())
            if (zd_OBJ* o = g_AIFunctionTable->SCR_ObjRefResolve(r))
                if (PickableObject* p = instanceOf<PickableObject>(o)) p->display(p->shown34(), p->shown33(), false);
    scanning_.clear();
    if (focus_.pickable) focusClear();
    // The scanned pickables that aren't persistent retired (+0xC3)
    if (gm)
        for (zd_OBJRef* r : gm->scannables())
            if (zd_OBJ* o = g_AIFunctionTable->SCR_ObjRefResolve(r))
                if (ScannerPickable* s = instanceOf<ScannerPickable>(o))
                    if (s->scanKnown() && !s->persistant() && !s->retired()) s->retiredSet(true);
}

}  // namespace rabbids
