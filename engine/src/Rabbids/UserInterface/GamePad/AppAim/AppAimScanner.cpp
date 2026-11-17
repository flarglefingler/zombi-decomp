#include <cmath>
#include <cstdlib>
#include <cstring>

#include "Rabbids/Camera/BaseCameras.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Loot/PickableObject.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Bunnies/EnemyManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Gear/Logging/DebugSwitches.h"

// AppAimScanner (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   AppAimScanner.cpp                (no class of its own)

namespace Rabbids {

// rabbids::APPAim's scanner (mode 3): its levels, its activation, its look, its opening and closing,
// the focus (docs/gameplay/scanner.md 3).
OBJ* APPAim::Target::object() const { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }

void APPAim::levelsUpdate() {
    // 0x101DCFF0
    const PlayerManager* pm = PlayerManager::instance();
    const Player* gp = pm ? pm->player(0) : nullptr;  // 0x102DBCF0(0)
    const i32 level = gp ? gp->drcLevel : 0;               // 0x1019A070

    m_analysePickUpAndContainers = 2 < level;
    m_analyseZombies = 2 < level;
    m_analyseMessages = 3 < level;
    m_DRCUpgradeLevel = level;
    const bool on = 1 < level;
    m_ScannerEnabled = m_detectCCTV = m_analyseCCTV = m_detectBlockers = on;
    m_analyseBlockers = m_detectPickUpAndContainers = m_detectZombies = m_detectMessages = on;
    m_DoorHackingDevice = 4 < level;
    if (4 < level) {
        levelClass_ = 3;
        m_scannerDistanceDetection = rangeHigh_;
    } else if (level < 3) {
        levelClass_ = 1 < level ? 1 : 0;
        m_scannerDistanceDetection = 1 < level ? m_ScannerRange : 0.0f;
    } else {
        levelClass_ = 2;
        m_scannerDistanceDetection = rangeMedium_;
    }
}

bool APPAim::containerType(i32 type) {
    // 0x101DA4B0
    switch (type) {
        case 5:
        case 6:
        case 7:
        case 8:
        case 9:
        case 0x1B:
        case 0x1C:
        case 0x1D:
        case 0x21:
        case 0x39:
        case 0x55:
            return true;
        default:
            return false;
    }
}

bool APPAim::itemType(i32 type) {
    // 0x101DA530
    if (type == 0xF || (0x22 <= type && type <= 0x34)) return true;
    switch (type) {
        case 2:
        case 3:
        case 4:
        case 10:
        case 0x11:
        case 0x13:
        case 0x15:
        case 0x17:
        case 0x19:
        case 0x1F:
        case 0x20:
        case 0x38:
        case 0x3A:
        case 0x3B:
        case 0x3C:
        case 0x3D:
        case 0x3E:
        case 0x3F:
        case 0x40:
        case 0x41:
        case 0x42:
        case 0x43:
        case 0x44:
        case 0x45:
        case 0x46:
        case 0x47:
        case 0x48:
        case 0x4A:
        case 0x4F:
        case 0x51:
        case 0x54:
        case 0x57:
            return true;
        default:
            return false;
    }
}

bool APPAim::blockerType(i32 type) {
    // 0x101DA430
    switch (type) {
        case 0xE:
        case 0x10:
        case 0x12:
        case 0x14:
        case 0x16:
        case 0x18:
        case 0x1A:
        case 0x35:
        case 0x36:
        case 0x37:
        case 0x52:
        case 0x53:
            return true;
        default:
            return false;
    }
}

bool APPAim::doorHackingDevice(const ScannerPickable* p) const {
    // 0x101DB2D0
    if (!m_DoorHackingDevice) return false;
    return (p && (p->type() == 0x12 || p->type() == 0x16)) || deviceScan_;
}

f32 APPAim::scanDuration(const ScannerPickable* p) const {
    // 0x101DAFF0: an m_ScanDuration of 0 or more gives 1 (fld1), not the duration (docs/known-bugs.md
    // #117)
    if (m_DoorHackingDevice && ((p && (p->type() == 0x12 || p->type() == 0x16)) || deviceScan_))
        return m_DoorHacking_Duration;
    if (p && 0.0f <= p->scanDuration()) return 1.0f;

    return m_targetScanDurationDefault;
}

bool APPAim::analysable(i32 type) {
    // 0x101D8A10
    levelsUpdate();
    if (!m_ScannerEnabled) return false;
    if (blockerType(type)) return m_analyseBlockers;
    switch (type) {
        case ScannerPickable::kZombie:
            return m_analyseZombies;
        case ScannerPickable::kLoot:
        case 0x4D:
        case 0x4E:
            return m_detectMessages;  // (+0x192)
        case ScannerPickable::kCctvHub:
        case ScannerPickable::kCctvHubAnalysed:
            return m_analyseCCTV;
        case 0x4B:
            return m_analyseMessages;
        case ScannerPickable::kMiniMapObjective:
            return true;
        case 0x57:
            return false;
        default:
            return m_analysePickUpAndContainers;
    }
}

bool APPAim::scanOver(const ScannerPickable* p) {
    // 0x101D82E0
    if (p->type() == ScannerPickable::kMiniMapObjective) return true;
    if (!p->scanKnown()) return false;
    const i32 t = p->type();
    levelsUpdate();
    if (m_DoorHackingDevice && (t == 0x12 || t == 0x16)) return false;
    if (p->analysed()) return true;

    return !analysable(t);
}

void APPAim::focusSet(const Target& t) {
    // 0x101DB380
    if (t.pickable != focus_.pickable) focusClear();
    if (t.pickable && !t.pickable->focused()) {
        scannerLog(3, t.pickable->object, t.pickable->type(), t.pickable->state());  // (tools)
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
    // 0x101DB490's mode-3 parts. (Not mirrored, GamePad only: the fade of FIRe's player 2 element
    // (0x101DB420) and the touch zone (0x10196AF0 / 0x10196BE0, rectangle 0.78, 0.63 .. 0.92, 0.88 at
    // +0x3BC), which nothing reads: docs/open-traces/a-player-ui.md OT-0271.)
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
    if (manager_) {
        manager_->elementsShow(this);
        manager_->applicationInputClear();  // 0x102AC460: the pending pull and key requests cleared
    }

    scannerShown_ = true;  // +0x3B9 (never cleared: every later close hides the look again)

    // (+0x3C0 cleared) 0x101D83E0(0, 1): the HUD's blue light button hidden
    scannerLightPage(0, true);
    lootState_ = 0;
    deviceScan_ = false;
}

void APPAim::scannerLook(bool on) {
    // 0x101D8640 / 0x101D88C0: the worlds' post-process modifiers of class 0x28, 0xCB off and 0xCC on
    // (the scanner's), or the other way round
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (MDF* m = ai.WOR_MDFGetByID(0x28, 0xCB)) ai.MDF_ControlApplySet(m, on ? 0 : 1);
    if (MDF* m = ai.WOR_MDFGetByID(0x28, 0xCC)) ai.MDF_ControlApplySet(m, on ? 1 : 0);

    // The blue light (m_BlueLight_Object, ScannerBlueLight.obj: a blue spot and omni) rendered and placed
    // (0x101D8520), or hidden and its matrix the identity (DAT_1035C090); its flares on the pad
    // (VFX_BlueLight_Third(_Flare).obj, resolved by their keys when not held, ai::EngineInterface vt+0x18)
    // rendered or hidden
    if (OBJ* light = blueLight()) {
        ai.OBJ_ControlRenderSet(light, on ? 1 : 0);
        if (on) {
            blueLightPlace();
        } else {
            const Gear::Mat4 identity;
            light->matrixSetM44(&identity);  // (vt+0x40)
        }
    }

    for (u32 key : {kBlueFlare, kBlueFlare2})
        if (OBJ* f = blueFlare(key)) ai.OBJ_ControlRenderSet(f, on ? 1 : 0);

    // (+0x320 cleared)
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

OBJ* APPAim::blueLight() const {
    // (+0x168's object, the kit's the world runs)
    return m_BlueLight_Object && g_ai_EngineInterface ? g_ai_EngineInterface->kitObjectGet(m_BlueLight_Object)
                                                      : nullptr;
}

OBJ* APPAim::blueFlare(u32 key) { return g_ai_EngineInterface ? g_ai_EngineInterface->kitObjectGet(key) : nullptr; }

void APPAim::blueLightPlace() {
    // 0x101D8520
#pragma clang fp contract(off)
    OBJ* light = blueLight();
    OBJ* model = scannerObject();  // (+0x140, which the DLL takes as there)
    if (!light || !model || !object) return;
    Gear::Mat4 pad, view;
    model->matrixGetM44(&pad);  // vt+0x3C
    object->matrixGetM44(&view);
    const Gear::Vec3 z = model->bankingGet();  // vt+0x34
    view.m[12] = pad.m[12] + z.x * 0.03f;
    view.m[13] = pad.m[13] + z.y * 0.03f;
    view.m[14] = pad.m[14] + z.z * 0.03f;
    light->matrixSetM44(&view);  // (OBJ_MatrixSetM44, the object's vt+0x40)
}

void APPAim::scannerOpening() {
    // 0x101D6CF0's mode-3 part, then its common end
    sightViews();  // 0x101D8090
    scanning_.clear();
    if (focus_.pickable) focusClear();  // 0x101DB310(0)

    // (The GamePad's touch zone 0x10196AF0: [I] not mirrored)
    openingZoom_ = m_ScannerFocal;  // +0x2B8 = m_ScannerFocal (+0xEC)
    viewOpen();  // the common part

    // The object's CAM_BaseCamera (0x1001AE70) in the game player's camera slot 1 with that zoom, and
    // the views laid out (0x102DF440)
    camera_ = instanceOf<CAM_BaseCamera>(object);
    if (player_) {
        player_->cameraSet(1, camera_);
        if (player_->cameras[1]) player_->cameras[1]->zoom = openingZoom_;
    }

    if (ViewportManager* views = ViewportManager::instance()) views->layout();

    // After vt+0x98 in the original: the candidates emptied; the zombies alive (the enemy manager's
    // m_type 9, 0x10291E90), dead (0x10291550) and cadavers (0x10291480) that carry the virucide (their
    // body puppet's actor, 0x100974D0) lit green: their body's Shape_Manager (0x100717C0) channels
    // 0x20 (Virucide) and 0x21 (the head's) on in every region (0x1027B550(…, 1, 0x7F)); each of the
    // game manager's pickables that's a pickup with its highlight's third group on (0x10169C50)
    candidates_.clear();
    if (const EnemyManager* em = EnemyManager::instance()) {
        std::vector<Entity*> zombies;
        em->entitiesOfType(9, zombies);
        const size_t aliveCount = zombies.size();
        em->deadActorsAppend(zombies);
        const size_t deadEnd = zombies.size();
        em->cadaverActorsAppend(zombies);
        for (size_t i = 0; i < zombies.size(); i++) {
            Entity* z = zombies[i];
            Puppet* body = z->puppet() ? z->puppet()->puppetOfKind(0) : nullptr;  // +0xBC vt+0x94(0)
            Shape_Manager* shapes = body && body->object ? instanceOf<Shape_Manager>(body->object) : nullptr;

            if (!shapes) continue;
            const BunnyActor* carrier = dynamic_cast<const BunnyActor*>(body->entity());  // the body's +0xBC
            if (carrier && carrier->virucide()) {
                shapes->channelSet(0x20, true, 0x7F);
                shapes->channelSet(0x21, true, 0x7F);
                scannerLog(7, carrier->object, 0);  // (tools)
                scannerLog(11, carrier->object, i < aliveCount ? 0 : i < deadEnd ? 1 : 2);  // (tools: its list)
            }
        }
    }

    if (const GameManager* gm = GameManager::instance())
        for (OBJRef* r : gm->scannables())
            if (OBJ* o = g_AIFunctionTable->SCR_ObjRefResolve(r))
                if (PickableObject* p = instanceOf<PickableObject>(o)) p->display(p->shown34(), p->shown33(), true);
}

void APPAim::scannerClosing() {
    // 0x101D74B0's end: the DRC manager's 0x800000 once the scanner was shown (+0x3B9; +0x3B8 its copy)
    if (scannerShown_ && manager_) manager_->eventSet(0x800000u);

    // Its mode-3 part
    display(false, 1, nullptr, 1);  // 0x101D9960(0, 1, 0, −1, 1)

    // (the HUD part's +0x14 element hidden: [I] its element isn't made here)
    // The zombies alive (m_type 9, 0x10291E90; not the dead nor the cadavers, which keep their green)
    // with their body's Shape_Manager: channels 0x20, 0x1F (Scanner) and 0x21 off
    if (const EnemyManager* em = EnemyManager::instance()) {
        std::vector<Entity*> zombies;
        em->entitiesOfType(9, zombies);
        const size_t aliveCount = zombies.size();

        // Deviation 12: clear the same corpse channels opening enabled. Visible retail parity
        // remains open (#216); this switch restores the DLL's live-list-only close exactly.
        const char* pcCorpses = Gear::switchGet("ZD_PC_SCANNER_CORPSES");
        const bool dllCloseOnly = pcCorpses && std::strcmp(pcCorpses, "1") == 0;
        em->deadActorsAppend(zombies);
        const size_t deadEnd = zombies.size();
        em->cadaverActorsAppend(zombies);
        for (size_t i = 0; i < zombies.size(); i++) {
            Entity* z = zombies[i];
            Puppet* body = z->puppet() ? z->puppet()->puppetOfKind(0) : nullptr;
            if (Shape_Manager* shapes = body && body->object ? instanceOf<Shape_Manager>(body->object) : nullptr) {
                // (tools: which list the zombie came from, and whether its Virucide channel was on)
                const i32 list = i < aliveCount ? 0 : i < deadEnd ? 1 : 2;
                const bool lit = shapes->channelOn(0x20) || shapes->channelOn(0x21);
                const bool cleared = list == 0 || !dllCloseOnly;  // the DLL's loop is the live list (0x101D74B0)

                if (lit) scannerLog(cleared ? 9 : 10, z->object, list);
                if (!cleared) continue;
                shapes->channelSet(0x20, false, 0x7F);
                shapes->channelSet(0x1F, false, 0x7F);
                shapes->channelSet(0x21, false, 0x7F);
            }
        }
    }

    const GameManager* gm = GameManager::instance();
    if (gm)
        for (OBJRef* r : gm->scannables())
            if (OBJ* o = g_AIFunctionTable->SCR_ObjRefResolve(r))
                if (PickableObject* p = instanceOf<PickableObject>(o)) p->display(p->shown34(), p->shown33(), false);
    scanning_.clear();
    if (focus_.pickable) focusClear();

    // The scanned pickables that aren't persistent retired (+0xC3)
    if (gm)
        for (OBJRef* r : gm->scannables())
            if (OBJ* o = g_AIFunctionTable->SCR_ObjRefResolve(r))
                if (ScannerPickable* s = instanceOf<ScannerPickable>(o))
                    if (s->scanKnown() && !s->persistant() && !s->retired()) s->retiredSet(true);
}

}  // namespace Rabbids
