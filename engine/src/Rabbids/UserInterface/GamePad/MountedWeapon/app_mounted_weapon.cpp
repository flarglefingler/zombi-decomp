#include "Rabbids/UserInterface/GamePad/MountedWeapon/app_mounted_weapon.h"

#include "Rabbids/Library/interfaces.h"

#include "Rabbids/Camera/cam_base_camera.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Math/curves.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Gameplay/MountedWeapon/mounted_weapon.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Hud/hud_crosshair.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Managers/viewport_manager.h"
#include "Rabbids/Managers/weather_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/string_struct.h"
#include "Rabbids/Library/tuning.h"

namespace rabbids {

AppMountedWeapon::AppMountedWeapon(const reflx::View& values) : DRCApplication(values) {
    // 0x10209930 / 0x1020D930: the reflection fields, including the four C_Player constants.
    const Tuning t(values, kClassName);
    stopDelay_ = t.f("C_Player_Displacements_PadStopDelay");
    horizontalThreshold_ = t.f("C_Player_Displacements_PadRotHorAccelThreshold");
    horizontalSpeed_ = t.f("C_Player_Displacements_RotSpeedFromPad_Hor");
    verticalSpeed_ = t.f("C_Player_Displacements_RotSpeedFromPad_Ver");
    acceleration_ = curveGet(t.key("m_Move_Rotation_Accel"));
    horizontalAcceleration_ = curveGet(t.key("m_Move_Rotation_HorAccel"));
    horizontalCurve_ = curveGet(t.key("m_Move_Rotation_Horizontal"));
    verticalCurve_ = curveGet(t.key("m_Move_Rotation_Vertical"));
    diagonalCurve_ = curveGet(t.key("m_PadControl_DiagonalAccel"));
    rotationAngleCoef_ = t.f("m_Coef_RotationAngleCamera");
    gyroSamples_ = t.i("m_Gyro_ValueMaxStore_ForSmooth");
    padCoefficient_ = t.f("m_Pad_CoefRotationFromAimView");
    padTolerance_ = t.f("m_Pad_ToleranceNoPush");
    gyroPitch_ = t.f("m_Gyro_CoefMulPitch");
    gyroRoll_ = t.f("m_Gyro_CoefMulRoll");
    shakeAmplitude_ = t.f("m_CameraSecondary_ShakeEmplitude");
    shakeBlend_ = t.f("m_CameraSecondary_BlendShake");
    crosshairMin_ = t.i("m_Crosshair_Hud_Frame_Min");
    crosshairMax_ = t.i("m_Crosshair_Hud_Frame_Max");
    anglePillow_ = t.f("m_PercentAngleMax_ForAirPillowReachMax");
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

}  // namespace rabbids
