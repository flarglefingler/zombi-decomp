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

// AppMountedWeapon (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   AppMountedWeapon.cpp             (no class of its own)
//   AppMountedWeapon.cpp      (no class of its own)
//   AppMountedWeapon.cpp     (no class of its own)
//   AppMountedWeapon.cpp         (no class of its own)
//   AppMountedWeapon.cpp        (no class of its own)

namespace Rabbids {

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
    if (!(flags_ & 2) && ready()) flags_ |= 2;
}

bool AppMountedWeapon::ready() {
    // 0x1020BDB0
    if (!DRCApplication::ready()) return false;
    flag193_ = false;
    lastPosition_ = {};
    shakeFirst_ = shakeSecond_ = false;
    reloadPrompt_ = reloading_ = false;

    return true;
}

void AppMountedWeapon::activeSet(bool on) {
    // 0x1020C3C0. The prompt's ranks are visible in the assembly at 0x1020C402.
    DRCApplication::activeSet(on);
    StringStruct prompt;
    const PlayerManager* pm = PlayerManager::instance();
    prompt.owner = pm ? pm->localizationMenuBank() : 0;
    prompt.txtRank = 5;
    prompt.txdRank = 0x12E;
    prompt.subRank = 0;
    if (on) {
        if (Universe* universe = Universe::instance()) universe->gameFlow().post(0xA7);
        doneClear();
    }

    if (Hud* hud = gameHud()) hud->activeTextSet(on, prompt.text(), 4);
    const auto& ai = *g_AIFunctionTable;
    if (MDF* render = ai.WOR_MDFGetByID(0x28, 0xE0)) ai.MDF_ControlApplySet(render, on);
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
    cartridge_ = nullptr;
    cartridgeEnding_ = false;
    controller_ = PlayerManager::instance();
    player_->actor->weaponFlagsSet(0x20);
    camera_ = instanceOf<CAM_BaseCamera>(object);
    player_->cameraSet(1, camera_);
    if (camera_) camera_->contextSet(5);
    savedAmmo_ = weapon_->ammunition_;
    if (Universe* universe = Universe::instance())
        universe->saves().mountedWeaponRead(weapon_->object->saveKeyGet(), savedAmmo_);
    weapon_->ammunition_ = savedAmmo_;
    if (ViewportManager* views = ViewportManager::instance()) views->layout();
    cameraUpdate(1000.0f);
    shownStart(dt);
}

void AppMountedWeapon::closingPhase(f32) {
    // 0x1020B7A0: the saved count is taken after the firing/emission cleanup.
    if (!weapon_) return;
    puppetHidden_ = false;
    weapon_->firing_ = false;
    cartridgeEmissionSet(false);
    dispersionTime_ = shotDelay_ = 0;
    soundListStop(weapon_->shots_);
    soundListStop(weapon_->firingSound_);
    cartridgeDestroy();
    if (resultPointer_) *resultPointer_ = true;
    if (controller_) controller_->actionSetSet(0);
    if (Hud* hud = gameHud()) {
        if (Crosshair* crosshair = hud->crosshair()) crosshair->visibleSet(false);
    }

    if (manager_) manager_->fadeRestore();
    if (PlayerManager* pm = PlayerManager::instance()) pm->hudFlagsSet(pm->hudFlags() | 6);
    if (player_) player_->cameraSet(1, nullptr);
    if (ViewportManager* views = ViewportManager::instance()) views->layout();
    if (Universe* universe = Universe::instance())
        universe->saves().mountedWeaponWrite(weapon_->object->saveKeyGet(), weapon_->ammunition_);
    if (player_ && player_->actor) player_->actor->weaponFlagsClear(0x20);
    flags_ |= 1;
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
    if (cartridgeEnding_) cartridgeEndUpdate();
    if (controller_->held(8) && controller_->changed(8)) exitRequest();
}

void AppMountedWeapon::exitRequest() {
    // 0x1020A0E0 leaves the app's firing flag alone; the closing phase follows.
    exit_ = true;
    if (!firing_) return;
    weapon_->firing_ = false;
    cartridgeEmissionSet(false);
    dispersionTime_ = shotDelay_ = 0;
    soundListStop(weapon_->shots_);
    soundListStop(weapon_->firingSound_);
}

void AppMountedWeapon::cameraUpdate(f32 dt) {
    // 0x10209BD0. Camera bone 0x51E2BAEB, sight offset then banking offset.
    if (!weapon_ || !weapon_->skeleton_ || !object || !player_) return;
    const auto& ai = *g_AIFunctionTable;
    Gear::Vec3 position, sight, horizon, banking;
    ai.SKL_GlobalTranslationGet(weapon_->skeleton_, 0x51E2BAEB, &position);
    ai.SKL_GlobalSightGet(weapon_->skeleton_, 0x51E2BAEB, &sight);
    ai.SKL_GlobalHorizonGet(weapon_->skeleton_, 0x51E2BAEB, &horizon);
    ai.SKL_GlobalBankingGet(weapon_->skeleton_, 0x51E2BAEB, &banking);
    position = position + sight * weapon_->cameraHeight_ + banking * weapon_->cameraLength_;
    if (CAM_BaseCamera* camera = player_->cameras[1]) camera->zoom = weapon_->aimZoom_;

    Gear::Vec3 fromPosition = object->posGet();
    Gear::Vec3 fromSight = object->sightGet();
    reloadCamera_ = reloading_;
    if (reloading_) {
        // The DLL offsets the old position, not the target, during reload.
        sight = fromSight = {-1, 0, 0};
        fromPosition.x += 3.0f;
    }

    position = fromPosition + (position - fromPosition) * std::clamp(shakeBlend_ * dt, 0.0f, 1.0f);
    object->posSet(&position);
    sight = fromSight + (sight - fromSight) * std::clamp(dt * 15.0f, 0.0f, 1.0f);
    object->sightBankingSet(&sight, &banking);
}

void AppMountedWeapon::puppetVisibility(bool visible) {
    // 0x1020B4B0 / 0x1020C860: torch effects plus viewport bit 0, not separate body/head objects.
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    HumanPuppet* puppet = actor ? actor->puppet() : nullptr;
    if (!puppet || !puppet->puppetOfKind(2)) return;
    if (OBJ* halo = actor->torchHalo()) halo->controlRenderSet(visible);
    if (OBJ* flare = actor->torchFlare()) flare->controlRenderSet(visible);
    if (Puppet* current = puppet->puppetOfKind(0)) {
        const u32 mask = current->viewportMask();
        actor->viewportSet(visible ? mask | 1 : mask & ~1u, 0xF);
    }

    puppetHidden_ = !visible;
}

void AppMountedWeapon::inputUpdate() {
    // 0x1020C6B0: fire and reload are held actions, not rising-edge tests.
    if (controller_->held(6)) {
        if (!weapon_->canFire_ || weapon_->ammunition_ < 1) {
            weapon_->sounds_.play(weapon_->shots_, 4, weapon_->object, 0, false, -1, -1, -1, 0);
        } else {
            shakeFirst_ = shakeSecond_ = false;
            firing_ = true;
            reload_ = idle_ = false;
        }
    } else {
        soundListStop(weapon_->shots_);
    }

    const Inventory* inventory = player_->actor ? player_->actor->inventory() : nullptr;
    if (controller_->held(20) && !reloading_ && weapon_->ammunition_ < weapon_->magazineSize_ && inventory &&
        inventory->has(110)) {
        firing_ = idle_ = false;
        reload_ = true;
    }
}

void AppMountedWeapon::firingStop() {
    // 0x1020D190: caller chooses the next app state.
    weapon_->firing_ = false;
    cartridgeEmissionSet(false);
    dispersionTime_ = shotDelay_ = 0;
    soundListStop(weapon_->shots_);
    soundListStop(weapon_->firingSound_);
}

void AppMountedWeapon::reloadUpdate() {
    // 0x1020C860: the actor behaviour owns the animation and ammunition transfer.
    const Inventory* inventory = player_->actor ? player_->actor->inventory() : nullptr;
    if (!reloading_ && weapon_->ammunition_ < weapon_->magazineSize_ && inventory && inventory->has(110)) {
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
    if (hud->crosshair()) {
        hud->crosshairIndexSet(1);
        Crosshair* crosshair = hud->crosshair();
        crosshair->visibleSet(!reloadCamera_);
        crosshair->alternateSet(weapon_->targetHit());
        crosshair->positionSet(0.5f, 0.5f);
        i32 frame = crosshairMin_;
        if (movementMaximum_ > 0) {
            const i32 target = i32(f32(crosshairMax_ - crosshairMin_) * (movement_ / movementMaximum_)) + crosshairMin_;
            crosshairFrame_ = i32((f32(target) - f32(crosshairFrame_)) * dt * 4.0f + f32(crosshairFrame_));
            frame = std::max(frame, crosshairFrame_);
        }

        crosshair->frameSet(frame);
    }

    const Inventory* inventory = player_->actor ? player_->actor->inventory() : nullptr;
    const bool prompt = !reloading_ && weapon_->ammunition_ < 30 && inventory && inventory->has(110);
    if (reloadPrompt_ != prompt) {
        reloadPrompt_ = prompt;
        StringStruct text;
        text.owner = controller_ ? controller_->localizationMenuBank() : 0;
        text.txtRank = 7;
        text.txdRank = 0x11;
        text.subRank = 0;
        const i32 icon = Hud::icon(controller_ ? controller_->inputType() : 0, 20, 0);
        hud->activeTextSet(prompt, text.text(), icon);
    }

    const bool changed = lastCanFire_ != weapon_->canFire_;
    if (changed) lastCanFire_ = weapon_->canFire_;
    if (hudDirty_ || changed) {
        hudDirty_ = false;
        hud->mountedWeaponDisplay(weapon_->ammunition_, weapon_->magazineSize_, !weapon_->canFire_);
    }
}

namespace {
constexpr f32 kRadians = 0.017453292f;

f32 sign(f32 value) { return value < 0 ? -1.0f : value > 0 ? 1.0f : 0.0f; }

// 0x1020A1D0's two identical rotation frames: sight Y, horizontal X, their cross product Z.
Gear::Mat4 rotation(Gear::Vec3 sight) {
    const Gear::Vec3 y = sight * (1.0f / Gear::length(sight));
    Gear::Vec3 x{y.y, -y.x, 0};
    x = x * (1.0f / Gear::length(x));
    Gear::Vec3 z = Gear::cross(x, y);
    z = z * (1.0f / Gear::length(z));
    Gear::Mat4 matrix = Gear::Mat4::identity();
    matrix.m[0] = x.x;
    matrix.m[1] = x.y;
    matrix.m[2] = x.z;
    matrix.m[4] = y.x;
    matrix.m[5] = y.y;
    matrix.m[6] = y.z;
    matrix.m[8] = z.x;
    matrix.m[9] = z.y;
    matrix.m[10] = z.z;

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
    if (!flag193_ && controller_->held(30)) {
        flag193_ = true;
        controller_->touchFlagsAdd(0x200000);
    }

    Gear::Vec3 stick;
    const bool available = controller_->lookStick(&stick);
    f32 tolerance = padTolerance_;

    if (tolerance < 0 && g_io_Interface) tolerance = g_io_Interface->padDeadZone();
    const bool noStick = !available || Gear::dot(stick, stick) <= tolerance;
    f32 yaw = 0, pitch = 0;
    if (!noStick) {
        if (stick.x == 0 && stick.y == 0 && stick.z == 0)
            idleTime_ += dt;
        else
            idleTime_ = 0;
        if (idleTime_ <= stopDelay_)
            accelerationTime_ += dt;
        else
            accelerationTime_ = 0;
        if (Gear::dot(stick, stick) < 0.99f || std::fabs(stick.x) < horizontalThreshold_)
            horizontalTime_ = 0;
        else
            horizontalTime_ += dt;

        const f32 angle = std::fabs(vecAngle(stick, {sign(stick.x), 0, 0}, {0, 0, 1})) * 57.295776f;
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

    Gear::Vec3 mouse;
    controller_->lookMouse(&mouse);
    yaw += mouse.x * 0.0002f;
    pitch -= mouse.y * 0.0002f;
    movementMaximum_ = 0.65f;
    movement_ = (std::fabs(pitch) + std::fabs(yaw)) * 0.5f;

    const auto& ai = *g_AIFunctionTable;
    Gear::Vec3 horizon;
    ai.SKL_LocalHorizonGet(weapon_->skeleton_, 0x4CA613DD, &horizon);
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
        ai.SKL_LocalRotationSet(weapon_->skeleton_, 0x4CA613DD, &matrix);
    }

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
    ai.SKL_LocalRotationSet(weapon_->skeleton_, 0x00596A66, &matrix);
}

}  // namespace Rabbids
