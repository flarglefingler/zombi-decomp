#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/UserInterface/GamePad/MountedWeapon/AppMountedWeapon.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Camera/BaseCameras.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/MountedWeapon.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Effects/WeatherManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Rabbids/Puppet/HumanPuppet.h"

// The mounted gun's GamePad application (rabbids::AppMountedWeapon, DRC manager application 19, vtable 0x1033D9E8):
// the screen that runs while the survivor stands at a placed gun. This file holds its construction (the reflected
// tuning), its three phases (opening 0x1020B220, shown 0x1020B4B0, closing 0x1020B7A0), the input (fire and reload
// are held actions, 0x1020C6B0), the reload (0x1020C860), the HUD (0x1020B970), the camera (0x10209BD0) and the look
// (0x1020A1D0: the stick, the mouse and the gyro turn the gun's root and barrel bones). The firing, the casings, the
// shake and the body's blend are in AppMountedWeaponFire.cpp.
// Was: app_mounted_weapon.cpp, app_mounted_weapon_camera.cpp, app_mounted_weapon_control.cpp,
// app_mounted_weapon_hud.cpp, app_mounted_weapon_look.cpp.
// Specified by docs/gameplay/firearms.md (Mounted-gun live fixes) and docs/player.md.

namespace Rabbids {

namespace {

// The actor and its camera while the app is up (0x1020B220, 0x1020B7A0)
constexpr u32 kWeaponFlagMounted = 0x20;   // PlayableActor::weaponFlagsSet: the actor stands at the gun
constexpr i32 kMountedCameraContext = 5;   // [I] the context CAM_BaseCamera::contextSet takes for the gun
constexpr f32 kCameraSnapDelta = 1000.0f;  // the opening's cameraUpdate: a step long enough to land at once
constexpr u32 kHudFlagsRestored = 6;       // the player manager's HUD flags 2 and 4 (MapOverwriter's), set again

// The prompt shown while the app is on (0x1020C3C0; the ranks are visible in the assembly at 0x1020C402) and what the
// activation posts and switches
constexpr i32 kActivePromptFile = 5;                 // the menu bank's file
constexpr i32 kActivePromptEntry = 0x12E;            // its entry
constexpr i32 kActivePromptIcon = 4;                 // [I] the icon frame the prompt shows
constexpr i32 kGameFlowEventMountedWeapon = 0xA7;    // [I] the game flow's event posted at the on (0x1020C3C0)
constexpr i64 kRenderParameterClass = 0x28;          // the worlds' modifier class that WOR_MDFGetByID looks up
constexpr i64 kMountedWeaponRenderParameter = 0xE0;  // the render parameter turned on with the app (0x1020C3C0)

// The reload prompt (0x1020B970): the menu bank's file and entry, shown below this many rounds in the gun
constexpr i32 kReloadPromptFile = 7;
constexpr i32 kReloadPromptEntry = 0x11;
constexpr i32 kReloadPromptAmmunition = 30;

// The gun's sound item of a trigger pulled on an empty or overheated gun (weapon_->shots_, 0x1020C6B0)
constexpr i32 kEmptyClickSoundItem = 4;

// The third-person puppet's view bits (0x1020B4B0 / 0x1020C860): the first view's bit and the four views' mask
constexpr u32 kViewportFirstView = 1;
constexpr u32 kViewportAllViews = 0xF;

// The camera's blend (0x10209BD0): the reload's offset of the old position and the rate the sight follows its target at
constexpr f32 kReloadCameraOffset = 3.0f;
constexpr f32 kSightBlendRate = 15.0f;

// The crosshair's frame follows the movement at this rate (0x1020B970)
constexpr f32 kCrosshairBlendRate = 4.0f;

// The look (0x1020A1D0)
constexpr f32 kRadians = 0.017453292f;         // a degree in radians
constexpr f32 kDegrees = 57.295776f;           // a radian in degrees
constexpr f32 kMouseLookScale = 0.0002f;       // a mouse count in the look's units
constexpr f32 kMovementMaximum = 0.65f;        // the largest movement the crosshair shows
constexpr f32 kFullStickLength = 0.99f;        // a squared stick length from here counts as pushed to the end
constexpr u32 kTouchFlagWheelDown = 0x200000;  // [I] added to the touch flags (+0x33A8) at the first wheel-down

}  // namespace

AppMountedWeapon::AppMountedWeapon(const reflx::View& values) : DRCApplication(values) {
    // 0x10209930 / 0x1020D930: the reflection fields, including the four C_Player constants.
    const Tuning tuning(values, kClassName);
    stopDelay_ = tuning.readFloat("C_Player_Displacements_PadStopDelay");
    horizontalThreshold_ = tuning.readFloat("C_Player_Displacements_PadRotHorAccelThreshold");
    horizontalSpeed_ = tuning.readFloat("C_Player_Displacements_RotSpeedFromPad_Hor");
    verticalSpeed_ = tuning.readFloat("C_Player_Displacements_RotSpeedFromPad_Ver");
    acceleration_ = curveGet(tuning.readKey("m_Move_Rotation_Accel"));
    horizontalAcceleration_ = curveGet(tuning.readKey("m_Move_Rotation_HorAccel"));
    horizontalCurve_ = curveGet(tuning.readKey("m_Move_Rotation_Horizontal"));
    verticalCurve_ = curveGet(tuning.readKey("m_Move_Rotation_Vertical"));
    diagonalCurve_ = curveGet(tuning.readKey("m_PadControl_DiagonalAccel"));
    rotationAngleCoef_ = tuning.readFloat("m_Coef_RotationAngleCamera");
    gyroSamples_ = tuning.readInt("m_Gyro_ValueMaxStore_ForSmooth");
    padCoefficient_ = tuning.readFloat("m_Pad_CoefRotationFromAimView");
    padTolerance_ = tuning.readFloat("m_Pad_ToleranceNoPush");
    gyroPitch_ = tuning.readFloat("m_Gyro_CoefMulPitch");
    gyroRoll_ = tuning.readFloat("m_Gyro_CoefMulRoll");
    shakeAmplitude_ = tuning.readFloat("m_CameraSecondary_ShakeEmplitude");
    shakeBlend_ = tuning.readFloat("m_CameraSecondary_BlendShake");
    crosshairMin_ = tuning.readInt("m_Crosshair_Hud_Frame_Min");
    crosshairMax_ = tuning.readInt("m_Crosshair_Hud_Frame_Max");
    anglePillow_ = tuning.readFloat("m_PercentAngleMax_ForAirPillowReachMax");
}

std::string AppMountedWeapon::name() const {
    // 0x1020B960 returns the UTF-16 literal at 0x1033DAC4.
    return "MOUNTED_WEAPON";
}

void AppMountedWeapon::update(f32 dt) {
    // 0x1020D880: the base phase runs before the weapon's exit request is copied.
    DRCApplication::update(dt);
    if (weapon_ && !exit_) exit_ = weapon_->exitRequested_;
    if (!(flags_ & kScreenReady) && ready()) flags_ |= kScreenReady;
}

bool AppMountedWeapon::ready() {
    // 0x1020BDB0
    if (!DRCApplication::ready()) return false;

    wheelDownSeen_ = false;
    lastPosition_ = {};
    shakeFirst_ = shakeSecond_ = false;
    reloadPrompt_ = reloading_ = false;

    return true;
}

void AppMountedWeapon::activeSet(bool on) {
    // 0x1020C3C0. The prompt's ranks are visible in the assembly at 0x1020C402.
    DRCApplication::activeSet(on);
    StringStruct prompt;
    const PlayerManager* playerManager = PlayerManager::instance();
    prompt.owner = playerManager ? playerManager->localizationMenuBank() : 0;
    prompt.txtRank = kActivePromptFile;
    prompt.txdRank = kActivePromptEntry;
    prompt.subRank = 0;

    if (on) {
        if (Universe* universe = Universe::instance()) universe->gameFlow().post(kGameFlowEventMountedWeapon);
        doneClear();
    }

    if (Hud* hud = gameHud()) hud->activeTextSet(on, prompt.text(), kActivePromptIcon);

    const auto& ai = *g_AIFunctionTable;
    if (MDF* render = ai.WOR_MDFGetByID(kRenderParameterClass, kMountedWeaponRenderParameter))
        ai.MDF_ControlApplySet(render, on);
    if (WeatherManager* weather = WeatherManager::instance()) weather->drcGateSet(on);
}

void AppMountedWeapon::axesReset() {
    // 0x1020BE00
    if (!weapon_) return;

    rootAxis_ = weapon_->rootSight_;
    barrelAxis_ = weapon_->barrelSight_;
}

void AppMountedWeapon::openingPhase(f32 dt) {
    // 0x1020B220
    if (!weapon_ || !player_ || !player_->actor) return;

    // The crosshair, the HUD and the look's state start over
    crosshairFrame_ = crosshairMin_;
    hudDirty_ = lastCanFire_ = true;
    reloadPrompt_ = puppetHidden_ = false;
    field258_ = previousPitch_ = previousYaw_ = 0;
    axesReset();
    reloadCamera_ = reloading_ = false;
    weapon_->reloadReset(true);
    openingMatrix_ = weapon_->currentBarrel_;
    gyroYawSamples_.clear();
    gyroPitchSamples_.clear();
    up_ = {0, 0, 1};
    exit_ = false;
    idleTime_ = horizontalTime_ = accelerationTime_ = 0;
    firing_ = reload_ = false;

    idle_ = true;
    shotDelay_ = 0;
    weapon_->cartridge_ = nullptr;
    weapon_->cartridgeEnding_ = false;

    // The player's controller and the actor's weapon flag, then the app's own camera
    controller_ = PlayerManager::instance();
    player_->actor->weaponFlagsSet(kWeaponFlagMounted);
    camera_ = instanceOf<CAM_BaseCamera>(object);
    player_->cameraSet(kSecondaryCameraSlot, camera_);
    if (camera_) camera_->contextSet(kMountedCameraContext);

    // The saved ammunition of this gun
    savedAmmo_ = weapon_->ammunition_;
    if (Universe* universe = Universe::instance())
        universe->saves().mountedWeaponRead(weapon_->object->saveKeyGet(), savedAmmo_);
    weapon_->ammunition_ = savedAmmo_;

    if (ViewportManager* views = ViewportManager::instance()) views->layout();

    cameraUpdate(kCameraSnapDelta);
    shownStart(dt);
}

void AppMountedWeapon::closingPhase(f32) {
    // 0x1020B7A0: the saved count is taken after the firing/emission cleanup.
    if (!weapon_) return;

    puppetHidden_ = false;
    if (weapon_->localMounted_)
        CoopLink::mountedEvent(weapon_->object->saveKeyGet(), CoopLink::MountEvent::Leave, weapon_->ammunition_);
    weapon_->localMounted_ = false;
    weapon_->user_ = nullptr;
    weapon_->stopEffects();
    dispersionTime_ = shotDelay_ = 0;
    weapon_->cartridgeDestroy();
    if (resultPointer_) *resultPointer_ = true;
    if (controller_) controller_->actionSetSet(0);

    if (Hud* hud = gameHud()) {
        if (Crosshair* crosshair = hud->crosshair()) crosshair->visibleSet(false);
    }

    if (manager_) manager_->fadeRestore();
    if (PlayerManager* playerManager = PlayerManager::instance())
        playerManager->hudFlagsSet(playerManager->hudFlags() | kHudFlagsRestored);
    if (player_) player_->cameraSet(kSecondaryCameraSlot, nullptr);
    if (ViewportManager* views = ViewportManager::instance()) views->layout();
    if (Universe* universe = Universe::instance())
        universe->saves().mountedWeaponWrite(weapon_->object->saveKeyGet(), weapon_->ammunition_);
    if (player_ && player_->actor) player_->actor->weaponFlagsClear(kWeaponFlagMounted);

    flags_ |= kScreenDone;
}

void AppMountedWeapon::shownPhase(f32 dt) {
    // 0x1020B4B0: no phase work while paused or after an exit request.
    Universe* universe = Universe::instance();
    if ((universe && (universe->gameFlow().flags() & GameFlow::kFlagPaused)) || exit_) return;
    if (!weapon_ || !player_ || !controller_) return;

    if (!puppetHidden_ && !reloading_) puppetVisibility(false);
    if (idle_ || firing_) lookUpdate(dt);
    if (idle_) inputUpdate();
    if (firing_) firingUpdate(dt);
    if (reload_) reloadUpdate();
    if (idle_ || firing_ || (reload_ && weapon_->reloadCamera_)) cameraUpdate(dt);

    hudUpdate(dt);
    if (weapon_->cartridgeEnding_) weapon_->cartridgeEndUpdate();

    // Q (the exit)
    if (controller_->held(action::InteractSecondary) && controller_->changed(action::InteractSecondary)) exitRequest();
}

void AppMountedWeapon::exitRequest() {
    // 0x1020A0E0 leaves the app's firing flag alone; the closing phase follows.
    exit_ = true;
    if (!firing_) return;

    weapon_->stopEffects();
    dispersionTime_ = shotDelay_ = 0;
}

void AppMountedWeapon::cameraUpdate(f32 dt) {
    // 0x10209BD0. Camera bone 0x51E2BAEB, sight offset then banking offset.
    if (!weapon_ || !weapon_->skeleton_ || !object || !player_) return;

    const auto& ai = *g_AIFunctionTable;
    Gear::Vec3 position, sight, horizon, banking;
    ai.SKL_GlobalTranslationGet(weapon_->skeleton_, kCameraBone, &position);
    ai.SKL_GlobalSightGet(weapon_->skeleton_, kCameraBone, &sight);
    ai.SKL_GlobalHorizonGet(weapon_->skeleton_, kCameraBone, &horizon);
    ai.SKL_GlobalBankingGet(weapon_->skeleton_, kCameraBone, &banking);
    position = position + sight * weapon_->cameraHeight_ + banking * weapon_->cameraLength_;
    if (CAM_BaseCamera* camera = player_->cameras[kSecondaryCameraSlot]) camera->zoom = weapon_->aimZoom_;

    Gear::Vec3 fromPosition = object->posGet();
    Gear::Vec3 fromSight = object->sightGet();
    reloadCamera_ = reloading_;
    if (reloading_) {
        // The DLL offsets the old position, not the target, during reload.
        sight = fromSight = {-1, 0, 0};
        fromPosition.x += kReloadCameraOffset;
    }

    position = fromPosition + (position - fromPosition) * std::clamp(shakeBlend_ * dt, 0.0f, 1.0f);
    object->posSet(&position);
    sight = fromSight + (sight - fromSight) * std::clamp(dt * kSightBlendRate, 0.0f, 1.0f);
    object->sightBankingSet(&sight, &banking);
}

void AppMountedWeapon::puppetVisibility(bool visible) {
    // 0x1020B4B0 / 0x1020C860: torch effects plus viewport bit 0, not separate body/head objects.
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    HumanPuppet* puppet = actor ? actor->puppet() : nullptr;
    if (!puppet || !puppet->puppetOfKind(kThirdPersonPuppetKind)) return;

    if (OBJ* halo = actor->torchHalo()) halo->controlRenderSet(visible);
    if (OBJ* flare = actor->torchFlare()) flare->controlRenderSet(visible);

    if (Puppet* current = puppet->puppetOfKind(kCurrentPuppetKind)) {
        const u32 mask = current->viewportMask();
        actor->viewportSet(visible ? mask | kViewportFirstView : mask & ~kViewportFirstView, kViewportAllViews);
    }

    puppetHidden_ = !visible;
}

void AppMountedWeapon::inputUpdate() {
    // 0x1020C6B0: fire and reload are held actions, not rising-edge tests.
    if (controller_->held(action::Fire)) {
        if (!weapon_->canFire_ || weapon_->ammunition_ < 1) {
            weapon_->emptyClick();
            if (controller_->changed(action::Fire))
                CoopLink::mountedEvent(weapon_->object->saveKeyGet(), CoopLink::MountEvent::Empty,
                                       weapon_->ammunition_);
        } else {
            shakeFirst_ = shakeSecond_ = false;
            firing_ = true;
            reload_ = idle_ = false;
        }
    } else {
        soundListStop(weapon_->shots_);
    }

    const Inventory* inventory = player_->actor ? player_->actor->inventory() : nullptr;
    if (controller_->held(action::Reload) && !reloading_ && weapon_->ammunition_ < weapon_->magazineSize_ &&
        inventory && inventory->has(kAmmunitionItemType)) {
        firing_ = idle_ = false;
        reload_ = true;
    }
}

void MountedWeapon::stopEffects() {
    firing_ = false;
    cartridgeEmissionSet(false);
    soundListStop(shots_);
    soundListStop(firingSound_);
}

void MountedWeapon::emptyClick() { sounds_.play(shots_, kEmptyClickSoundItem, object, 0, false, -1, -1, -1, 0); }

void AppMountedWeapon::firingStop() {
    CoopLink::mountedEvent(weapon_->object->saveKeyGet(), CoopLink::MountEvent::Stop, weapon_->ammunition_);
    // 0x1020D190: caller chooses the next app state.
    weapon_->stopEffects();
    dispersionTime_ = shotDelay_ = 0;
}

void AppMountedWeapon::reloadUpdate() {
    // 0x1020C860: the actor behaviour owns the animation and ammunition transfer.
    const Inventory* inventory = player_->actor ? player_->actor->inventory() : nullptr;
    if (!reloading_ && weapon_->ammunition_ < weapon_->magazineSize_ && inventory &&
        inventory->has(kAmmunitionItemType)) {
        if (puppetHidden_) puppetVisibility(true);

        // 0x1015B170
        weapon_->reloadRequested_ = weapon_->reloading_ = weapon_->reloadCamera_ = true;
    }

    reloading_ = weapon_->reloading_;
    if (!reloading_) {
        hudDirty_ = true;
        firing_ = reload_ = false;
        idle_ = true;
    }
}

void AppMountedWeapon::hudUpdate(f32 dt) {
    // 0x1020B970
    Hud* hud = gameHud();
    if (!player_ || !weapon_ || !hud) return;

    // The crosshair: shown unless the camera is reloading, at the screen's centre, its frame following the movement
    if (hud->crosshair()) {
        hud->crosshairIndexSet(1);
        Crosshair* crosshair = hud->crosshair();
        crosshair->visibleSet(!reloadCamera_);
        crosshair->alternateSet(weapon_->targetHit());
        crosshair->positionSet(0.5f, 0.5f);

        i32 frame = crosshairMin_;
        if (movementMaximum_ > 0) {
            const i32 targetFrame =
                i32(f32(crosshairMax_ - crosshairMin_) * (movement_ / movementMaximum_)) + crosshairMin_;
            crosshairFrame_ =
                i32((f32(targetFrame) - f32(crosshairFrame_)) * dt * kCrosshairBlendRate + f32(crosshairFrame_));
            frame = std::max(frame, crosshairFrame_);
        }

        crosshair->frameSet(frame);
    }

    // The reload prompt, shown while rounds are low and the inventory holds the ammunition
    const Inventory* inventory = player_->actor ? player_->actor->inventory() : nullptr;
    const bool prompt = !reloading_ && weapon_->ammunition_ < kReloadPromptAmmunition && inventory &&
                        inventory->has(kAmmunitionItemType);

    if (reloadPrompt_ != prompt) {
        reloadPrompt_ = prompt;
        StringStruct text;
        text.owner = controller_ ? controller_->localizationMenuBank() : 0;
        text.txtRank = kReloadPromptFile;
        text.txdRank = kReloadPromptEntry;
        text.subRank = 0;
        const i32 icon = Hud::icon(controller_ ? controller_->inputType() : 0, action::Reload, 0);
        hud->activeTextSet(prompt, text.text(), icon);
    }

    // The ammunition display, when the count or the overheating changed
    const bool canFireChanged = lastCanFire_ != weapon_->canFire_;
    if (canFireChanged) lastCanFire_ = weapon_->canFire_;
    if (hudDirty_ || canFireChanged) {
        hudDirty_ = false;
        hud->mountedWeaponDisplay(weapon_->ammunition_, weapon_->magazineSize_, !weapon_->canFire_);
    }
}

namespace {

// -1, 0 or 1 by the value's sign
f32 sign(f32 value) {
    if (value < 0) return -1.0f;
    if (value > 0) return 1.0f;
    return 0.0f;
}

// 0x1020A1D0's two identical rotation frames: sight Y, horizontal X, their cross product Z.
Gear::Mat4 rotation(Gear::Vec3 sight) {
    const Gear::Vec3 forward = sight * (1.0f / Gear::length(sight));
    Gear::Vec3 right{forward.y, -forward.x, 0};
    right = right * (1.0f / Gear::length(right));
    Gear::Vec3 up = Gear::cross(right, forward);
    up = up * (1.0f / Gear::length(up));

    // The matrix's rows 0, 1 and 2 (indexes 0..2, 4..6, 8..10) are the three axes
    Gear::Mat4 matrix = Gear::Mat4::identity();
    matrix.m[0] = right.x;
    matrix.m[1] = right.y;
    matrix.m[2] = right.z;
    matrix.m[4] = forward.x;
    matrix.m[5] = forward.y;
    matrix.m[6] = forward.z;
    matrix.m[8] = up.x;
    matrix.m[9] = up.y;
    matrix.m[10] = up.z;

    return matrix;
}

// Slow only the outward motion in the outer portion of the gun's allowed angle.
f32 anglePillow(f32 angle, f32 previous, f32 maximum, f32 fraction) {
    const f32 absolute = std::fabs(angle);
    const f32 inner = (maximum - fraction * maximum) * kRadians;
    const f32 limit = maximum * kRadians;

    if (absolute < limit && inner < absolute && std::fabs(previous) - absolute < 0)
        return 1.0f - std::fabs(absolute - std::fabs(inner)) / std::fabs(limit - inner);
    return 1.0f;
}

f32 sampleAverage(std::vector<f32>& samples, f32 value, u32 count) {
    // The DLL removes one only when the old size is greater than count, then appends.
    if (samples.size() > count) samples.erase(samples.begin());
    samples.push_back(value);
    return std::accumulate(samples.begin(), samples.end(), 0.0f) / f32(samples.size());
}

}  // namespace

void AppMountedWeapon::lookUpdate(f32 dt) {
    // 0x1020A1D0. The gun's bone rotations are independent of the actor's walking look.
    if (!player_ || !controller_ || !weapon_) return;

    if (!wheelDownSeen_ && controller_->held(action::PreviousWeapon)) {
        wheelDownSeen_ = true;
        controller_->touchFlagsAdd(kTouchFlagWheelDown);
    }

    // The stick, against the pad's tolerance (the pad's dead zone when the tolerance is negative)
    Gear::Vec3 stick;
    const bool available = controller_->lookStick(&stick);
    f32 tolerance = padTolerance_;

    if (tolerance < 0 && g_io_Interface) tolerance = g_io_Interface->padDeadZone();
    const bool noStick = !available || Gear::dot(stick, stick) <= tolerance;
    f32 yaw = 0, pitch = 0;

    if (!noStick) {
        // The stick's timers: still, accelerating, held to the side
        if (stick.x == 0 && stick.y == 0 && stick.z == 0)
            idleTime_ += dt;
        else
            idleTime_ = 0;

        if (idleTime_ <= stopDelay_)
            accelerationTime_ += dt;
        else
            accelerationTime_ = 0;

        if (Gear::dot(stick, stick) < kFullStickLength || std::fabs(stick.x) < horizontalThreshold_)
            horizontalTime_ = 0;
        else
            horizontalTime_ += dt;

        // The speeds by the tuning's curves
        const f32 angle = std::fabs(vecAngle(stick, {sign(stick.x), 0, 0}, {0, 0, 1})) * kDegrees;
        const f32 horizontal = evalCurve(acceleration_, accelerationTime_, 0) *
                               evalCurve(horizontalAcceleration_, horizontalTime_, 0) * horizontalSpeed_;

        stick.x += evalCurve(diagonalCurve_, angle, 0) * stick.x;
        yaw = sign(stick.x) * std::fabs(stick.x) * horizontal * evalCurve(horizontalCurve_, std::fabs(stick.x), 0) *
              0.5f * padCoefficient_;
        stick.y += evalCurve(diagonalCurve_, angle, 0) * stick.y;
        pitch = padCoefficient_ * sign(stick.y) * -1.0f * std::fabs(stick.y) *
                evalCurve(verticalCurve_, std::fabs(stick.y), 0) * verticalSpeed_;
    } else {
        // 0x101989F0 resets +0x2CF8/+0x2CFC every frame. It fills them only for controller
        // types 4/6 (Wii U motion); PC types 1/2 leave both zero. 0x10197E80(3) changes
        // those motion-controller coefficients, with no effect on PC axes.
        if (gyroSamples_ != 0) {
            yaw = sampleAverage(gyroYawSamples_, yaw * 2.0f, u32(gyroSamples_));
            pitch = sampleAverage(gyroPitchSamples_, pitch * 2.0f, u32(gyroSamples_));
        }
    }

    // The mouse adds to the stick's look, and the movement the crosshair shows follows both
    Gear::Vec3 mouse;
    controller_->lookMouse(&mouse);
    yaw += mouse.x * kMouseLookScale;
    pitch -= mouse.y * kMouseLookScale;
    movementMaximum_ = kMovementMaximum;
    movement_ = (std::fabs(pitch) + std::fabs(yaw)) * 0.5f;

    // The pitch: the barrel bone turned about its horizon, unless that passes the gun's vertical limit
    const auto& ai = *g_AIFunctionTable;
    Gear::Vec3 horizon;
    ai.SKL_LocalHorizonGet(weapon_->skeleton_, kBarrelBone, &horizon);
    const f32 oldPitch = vecAngle(weapon_->barrelSight_, barrelAxis_, horizon);
    const f32 pitchFactor = anglePillow(oldPitch, previousPitch_, weapon_->maxVerticalAngle_, anglePillow_);
    previousPitch_ = oldPitch;
    const Gear::Vec3 barrel = rotateCW(barrelAxis_, pitchFactor * pitch * dt, horizon);

    if (std::fabs(vecAngle(weapon_->barrelSight_, barrel, horizon)) >= weapon_->maxVerticalAngle_ * kRadians) {
        if (noStick) {
            movement_ = yaw * 0.5f;
        } else {
            stick.y = 0;
            movement_ = Gear::length(stick);
        }
    } else {
        barrelAxis_ = barrel;
        const Gear::Mat4 matrix = rotation(barrel);
        ai.SKL_LocalRotationSet(weapon_->skeleton_, kBarrelBone, &matrix);
    }

    // The yaw: the root bone turned about up, unless that passes the gun's horizontal limit
    const f32 oldYaw = vecAngle(weapon_->rootSight_, rootAxis_, up_);
    const f32 yawFactor = anglePillow(oldYaw, previousYaw_, weapon_->maxHorizontalAngle_, anglePillow_);
    previousYaw_ = oldYaw;
    const Gear::Vec3 root = rotateCW(rootAxis_, yawFactor * yaw * dt, up_);

    if (std::fabs(vecAngle(weapon_->rootSight_, root, up_)) >= weapon_->maxHorizontalAngle_ * kRadians) {
        movement_ = noStick ? pitch * 0.5f : std::sqrt(stick.y * stick.y + stick.z * stick.z);
        return;
    }

    rootAxis_ = root;
    const Gear::Mat4 matrix = rotation(root);
    ai.SKL_LocalRotationSet(weapon_->skeleton_, kRootBone, &matrix);
}

MountedWeapon::Pose MountedWeapon::pose() const {
    Pose out;
    if (!localMounted_ || !object || !skeleton_) return out;
    out.key = object->saveKeyGet();
    out.ammo = ammunition_;
    out.firing = firing_;
    out.reload = reloading_;
    const auto& ai = *g_AIFunctionTable;
    ai.SKL_LocalSightGet(skeleton_, AppMountedWeapon::kRootBone, &out.root);
    ai.SKL_LocalSightGet(skeleton_, AppMountedWeapon::kBarrelBone, &out.barrel);
    return out;
}

void MountedWeapon::remotePose(const Pose& pose, HumanPuppet* human, i32 action) {
    if (!skeleton_ || localUse()) return;
    remote_ = true;
    remoteTimeout_ = 1.0f;
    if (pose.ammo >= -1) ammunition_ = pose.ammo;
    firing_ = pose.firing;
    const auto& ai = *g_AIFunctionTable;
    if (action_ && pose.reload != remoteReload_) {
        ai.MDF_ControlApplySet(action_, true);
        ai.ACT_CurSet(action_, pose.reload ? 2 : 1, pose.reload ? 2 : 0);
    }
    remoteReload_ = pose.reload;
    if (pose.reload) return;
    if (action_) ai.MDF_ControlApplySet(action_, false);
    auto orient = [&](i64 bone, Gear::Vec3 axis) {
        const f32 length = Gear::length(axis);
        if (!(length > 0.99f && length < 1.01f) || axis.x * axis.x + axis.y * axis.y < 1e-8f) return;
        const Gear::Mat4 matrix = rotation(axis);
        ai.SKL_LocalRotationSet(skeleton_, bone, &matrix);
    };
    orient(AppMountedWeapon::kRootBone, pose.root);
    orient(AppMountedWeapon::kBarrelBone, pose.barrel);
    if (human && (action == AppMountedWeapon::kBodyActionIdle || action == AppMountedWeapon::kBodyActionFiring))
        AppMountedWeapon::blendPose(*this, *human, action);
}

void MountedWeapon::remoteRelease(i32 ammo) {
    if (localUse() || !object) return;
    stopEffects();
    cartridgeDestroy();
    remote_ = remoteReload_ = false;
    const auto& ai = *g_AIFunctionTable;
    if (action_) {
        ai.MDF_ControlApplySet(action_, true);
        ai.ACT_CurSet(action_, 1, 0);
    }
    if (skeleton_) ai.SKL_GlobalSet(skeleton_, AppMountedWeapon::kBarrelBone, &initialBarrel_);
    if (ammo >= -1) ammunition_ = ammo;
    if (Universe* universe = Universe::instance())
        universe->saves().mountedWeaponWrite(object->saveKeyGet(), ammunition_);
}

}  // namespace Rabbids
