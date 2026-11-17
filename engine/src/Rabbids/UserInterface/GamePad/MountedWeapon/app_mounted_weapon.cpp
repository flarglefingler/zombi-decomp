#include "Rabbids/UserInterface/GamePad/MountedWeapon/AppMountedWeapon.h"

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

}  // namespace Rabbids
