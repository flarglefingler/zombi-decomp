#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"

#include <cmath>
#include <algorithm>

#include "Gear/Logging/Log.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Flow/Cheats.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Behaviours/Player/PlayerArms.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"

// PlayableActor (source): the player's actor, rabbids::PlayableActor, the survivor the player controls.
// This file holds its life cycle (the constructor that reads every tuning value of the reflected class, destructor,
// teardown, init, start, the per-frame update that orders the whole frame, placed, lookReset), the gait and the running
// zoom, the stamina (updateStamina, applyStamina), the arms' behaviour started each frame, the burn effect, the breath
// and the voices (breathe, runCollision, anxiousVoice), and the actor's side of the zombies' attacks (the grab's
// level, the attack slots, the dodge window). The torch, the HUD, the health and the stimuli live in the sibling files.
// docs/player.md, Behaviours and Stamina and breathing; docs/gameplay/zombies.md 4.4.
// Was: playable_actor.cpp, playable_actor_behaviours.cpp, playable_actor_burn.cpp, playable_actor_breath.cpp,
// playable_actor_attacked.cpp
//
// Built with -ffp-contract=off. The pragmas around updateRunningZoom and inside enemyAttackFeedback stay where they
// are: they keep the arithmetic exactly as the old, separately built units compiled it.

namespace Rabbids {

namespace {

// The codes of the load's error and warning lines (Gear::logCoded)
constexpr int kLogNoMoveTweaks = 9004;          // m_MoveTweaks[0] is missing
constexpr int kLogNoRotationTweaks = 9005;      // m_RotationTweaks[0] is missing
constexpr int kLogNoViewTweaks = 9006;          // m_ViewTweaks[0] is missing
constexpr int kLogFlashLightCurveCount = 9006;  // a flash light curve array has another size than the code expects

// The rotation tweak's fields come in two profiles: free look, then the IS_ fields when aiming
constexpr int kRotationProfileCount = 2;

// The two difficulty settings the stamina values come in: the plain field name, then the one with "_Easy"
constexpr int kDifficultyCount = 2;

// m_SpoolableActions: the registered array has 3 elements (0x100EB130)
constexpr size_t kSpoolableActionCount = 3;

// The flash light's curve arrays (m_flashLight_*Curve): how many curves each one holds
constexpr size_t kBlinkCurveCount = 10;
constexpr size_t kCinematicCurveCount = 10;
constexpr size_t kJammerCurveCount = 3;

// init (0x100E72C0)
constexpr i64 kControlFlagActor =
    0x40000;  // [I] the run-time control flag the actor's object is given (OBJ_ControlSet)
constexpr u32 kBehaviourChannelMask = 0xBF;  // the behaviour table's channel mask (vt+0x104 = 0x100E00A0)

// The gait values (the puppet's vt+0x1A4): 1 is running
constexpr int kGaitRun = 1;

// updateStamina's kinds (0x100E0870)
constexpr int kStaminaRunning = 0;
constexpr int kStaminaPushBack = 1;
constexpr int kStaminaHandToHandBash = 2;
constexpr int kStaminaRefill = 3;

// The Stamina switch variable (10, global) and its bands' lower limits (applyStamina)
constexpr i32 kStaminaSwitch = 10;
constexpr f32 kStaminaBandNormal = 0.5f;   // >= 0.5: band 0
constexpr f32 kStaminaBandTired = 0.2f;    // >= 0.2: band 1
constexpr f32 kStaminaBandWinded = 0.1f;   // >= 0.1: band 2, below it band 3

// The running zoom follows its curve at most π per second (0x100DCE10)
constexpr f32 kZoomMaxSpeed = 3.1415927f;

// armsStart (0x100DBC90..0x100DBD7A): the depth beyond which the arms are the deep water's, in metres (0x10273F90)
constexpr f32 kDeepWaterDepth = 1.2f;

// The puppet kinds puppetOfKind takes: 0 the main one (either person's), 2 the third person's
constexpr int kPuppetKindMain = 0;
constexpr int kPuppetKindThird = 2;

// The burn effect: the third-person puppet's FX item that is the flames (0x1007E9E0 starts it, 0x1007EAB0 stops it)
constexpr int kBurnFxItem = 0;

// runCollision (0x100E0D60's running branch)
constexpr f32 kHeadOnFacing = -0.95f;   // the wall's normal · the sight below this: the actor runs into it head-on
constexpr f32 kWallMinHeight = 0.3f;    // the contact point is more than this above the feet, in metres

// grabLevelUpdate: the hit screen's timer is raised to this while the level's blood screen is on (+0xD74)
constexpr f32 kHitScreenHold = 10.0f;

// The "Avoid" window's HUD text and its icon: 4 for the device type 1 (keyboard and mouse), else 5 (0x100E3130)
constexpr const char* kAvoidText = "Avoid";
constexpr i32 kAvoidIconKeyboard = 4;
constexpr i32 kAvoidIconPad = 5;
constexpr i32 kInputTypeKeyboard = 1;

}  // namespace

PlayableActor::PlayableActor(const reflx::View& actor) : Actor(actor.base("rabbids::Actor"), kClassName) {
    Tuning tuning(actor, kClassName);

    // The pad rumbles
    rumbleClimbObstacle_ = PadRumbleDescriptor::read(actor, "m_Rumble_ClimbObstacle");
    rumbleDecorpo_ = PadRumbleDescriptor::read(actor, "m_Rumble_Decorpo");
    rumbleDefault_ = PadRumbleDescriptor::read(actor, "m_Rumble_Default");
    rumbleStamina_ = PadRumbleDescriptor::read(actor, "m_Rumble_Stamina");
    rumbleHit_ = PadRumbleDescriptor::read(actor, "m_Rumble_Hit");
    rumbleGrabEnter_ = PadRumbleDescriptor::read(actor, "m_Rumble_GrabEnter");
    rumbleGrabNearly_ = PadRumbleDescriptor::read(actor, "m_Rumble_GrabNearly");

    stimuliLoad(actor);
    attackedLoad(actor);

    // Controller type 1 (keyboard and mouse) reads tweak index 0 (docs/player.md, Keys to stick).
    // The gamecode falls back to index 0's curves when the type's are null; with index 0 itself
    // there is nothing to fall back to.
    const reflx::View moveTweaks = actor.element("m_MoveTweaks", 0);
    if (!moveTweaks.valid())
        Gear::logCoded("Rabbids", Gear::Severity::Error, kLogNoMoveTweaks,
                       "rabbids::PlayableActor: no m_MoveTweaks[0]");
    Tuning moveTuning(moveTweaks, "m_MoveTweaks[0]");
    tweak_.frictionCoefInAir = moveTuning.readFloat("frictionCoef_InAir");
    tweak_.frictionCoefStoppingOnGround = moveTuning.readFloat("frictionCoef_StoppingOnGround");
    tweak_.speedFactorInAir = moveTuning.readFloat("speedFactor_InAir");
    tweak_.runMinPadInputToConsiderStrafing = moveTuning.readFloat("runMinPadInputToConsiderStrafing");
    tweak_.blendOnJoyForMove = moveTuning.readFloat("BlendOnJoyForMove");
    tweak_.runYmaxValue = moveTuning.readFloat("runYmaxValue");
    tweak_.speedCoefFromPad = curveGet(moveTuning.readKey("speedCoefFromPadCurve"));
    tweak_.speedFactorFromStrafeAngle = curveGet(moveTuning.readKey("speedFactorFromStrafeAngle"));
    tweak_.speedCoefFromTimerSinceMoved = curveGet(moveTuning.readKey("speedCoefFromTimerSinceMoved"));
    tweak_.strafeAngleFromPadAngle = curveGet(moveTuning.readKey("strafeAngleFromPadAngle"));
    tweak_.runStrafeAngleFromPadAngle = curveGet(moveTuning.readKey("runStrafeAngleFromPadAngle"));
    tweak_.calibration = curveGet(moveTuning.readKey("CalibrationCurve"));
    tweak_.axeConvertionFromPadAngle = curveGet(moveTuning.readKey("AxeConvertionFromPadAngle"));
    tweak_.speedFactorInWater = curveGet(moveTuning.readKey("speedFactor_InWater"));

    // 0x100EFA70: Xbox controller type 1 uses tweak index 0, with the IS_ fields when aiming.
    const reflx::View rotationTweaks = actor.element("m_RotationTweaks", 0);
    if (!rotationTweaks.valid())
        Gear::logCoded("Rabbids", Gear::Severity::Error, kLogNoRotationTweaks,
                       "rabbids::PlayableActor: no m_RotationTweaks[0]");
    Tuning rotationTuning(rotationTweaks, "m_RotationTweaks[0]");
    rotationTweak_.runningCoef = rotationTuning.readFloat("rotationRunningCoef");

    // Profile 0 reads the plain field names, profile 1 the same names with the IS_ prefix
    const char* profilePrefix[kRotationProfileCount] = {"", "IS_"};
    for (int profile = 0; profile < kRotationProfileCount; profile++) {
        auto field = [&](const char* name) { return std::string(profilePrefix[profile]) + name; };
        rotationTweak_.speedMax[profile] =
            curveGet(rotationTuning.readKey(field("rotationSpeedMaxFromToggle_Hor").c_str()));
        rotationTweak_.padValueFromAngle[profile] =
            curveGet(rotationTuning.readKey(field("rotationPadValueFromAngle").c_str()));
        rotationTweak_.speedFromAngle[profile] =
            curveGet(rotationTuning.readKey(field("rotationSpeedFromAngle").c_str()));
        rotationTweak_.blendIncrease[profile] = rotationTuning.readFloat(field("RotBlendIncrease").c_str());
        rotationTweak_.blendDecrease[profile] = rotationTuning.readFloat(field("RotBlendDecrease").c_str());
        rotationTweak_.accelerationHor[profile] =
            curveGet(rotationTuning.readKey(field("rotationAccelerationFromAccelerationTime_Hor").c_str()));
        rotationTweak_.accelerationVer[profile] =
            curveGet(rotationTuning.readKey(field("rotationAccelerationFromAccelerationTime_Ver").c_str()));
        rotationTweak_.padXRemap[profile] = curveGet(rotationTuning.readKey(field("rotationPadValueXRemap").c_str()));
        rotationTweak_.padYRemap[profile] = curveGet(rotationTuning.readKey(field("rotationPadValueYRemap").c_str()));
    }

    rotationTweak_.changeDirection90 = rotationTuning.readFloat("RotTweak90DegreeChangeDirection");
    rotationTweak_.timeSameDirection = rotationTuning.readFloat("TimeSameDirectionFor");
    rotationTweak_.joyNullEpsilon = rotationTuning.readFloat("JoyNullEpsilon");

    // The damage (the constructor 0x100D92A0 sets +0x2F8: the Entity's update dispatches its pafs)
    damageable_ = true;
    m_HealthMax_Story = tuning.readFloat("m_HealthMax_Story");
    m_SleepTime = tuning.readFloat("m_SleepTime");
    m_Fall_ToDeathMinHeight = tuning.readFloat("m_Fall_ToDeathMinHeight");
    fallHeightFactorInGrab_ = tuning.readFloat("m_Fall_HeightFactorInGrab");
    m_ViewDetection_OpeningAngleDegree_Max = tuning.readFloat("m_ViewDetection_OpeningAngleDegree_Max");  // +0x8F8
    m_Fall_DamageFromHeight = curveGet(tuning.readKey("m_Fall_DamageFromHeight"));
    m_Crouch_SpeedFactor = tuning.readFloat("m_Crouch_SpeedFactor");
    m_FoleyWalkFirstMoveTime = tuning.readFloat("m_FoleyWalkFirstMoveSpeed");
    firstMoveTime_ = tuning.readFloat("m_FoleyWalkFirstMoveTime");

    // The stamina values: each one has its plain field and its "_Easy" one, [0] and [1]
    const char* difficultySuffix[kDifficultyCount] = {"", "_Easy"};
    for (int difficulty = 0; difficulty < kDifficultyCount; difficulty++) {
        auto field = [&](const char* name) {
            return tuning.readFloat((std::string(name) + difficultySuffix[difficulty]).c_str());
        };

        staminaLowThreshold_[difficulty] = field("m_Stamina_LowTresholdPercentage");
        staminaNormalThreshold_[difficulty] = field("m_Stamina_NormalTresholdPercentage");
        staminaDrainRunning_[difficulty] = field("m_Stamina_DecreaseSpeedWhenRunning");
        staminaDrainBash_[difficulty] = field("m_Stamina_DecreaseSpeedWhenHandToHandBash");  // +0x7EC / +0x810
        staminaDrainPush_[difficulty] = field("m_Stamina_DecreaseSpeedWhenPushBack");        // +0x7F0 / +0x814
        staminaRefill_[difficulty] = field("m_Stamina_IncreaseSpeedWhenIdle");
        staminaRefillLow_[difficulty] = field("m_Stamina_IncreaseSpeedWhenIdleAndLow");
        staminaDelay_[difficulty] = field("m_Stamina_DelayBeforeRefill");
        staminaDelayLow_[difficulty] = field("m_Stamina_DelayBeforeRefillAndLow");
    }

    m_ViewTweaks_RunningStartZoomCurve = curveGet(tuning.readKey("m_ViewTweaks_RunningStartZoomCurve"));
    m_ViewTweaks_RunningEndZoomCurve = curveGet(tuning.readKey("m_ViewTweaks_RunningEndZoomCurve"));

    // The weapons' and the push's (docs/gameplay/melee.md 2.3, 3)
    m_Weapon_FrontKick_Template = tuning.readKey("m_Weapon_FrontKick_Template");      // +0x91C
    m_BackPack_Inventory_Template = tuning.readKey("m_BackPack_Inventory_Template");  // +0x914

    // m_SpoolableActions (+0xB7C): each one's delay (0.3 s in PC_Actor.reflx); the timers 0
    for (size_t i = 0; i < kSpoolableActionCount && i < actor.arraySize("m_SpoolableActions"); i++)
        m_SpoolableActions[i].delay = actor.element("m_SpoolableActions", i).f32Field("delay").value_or(0.0f);

    pushInvincibility_ = tuning.readFloat("m_TimePushBack_Invicibility");      // +0x948
    meleeInvincibility_ = tuning.readFloat("m_TimeMeleeAttack_Invicibility");  // +0x94C
    m_Delay_AutoReload = tuning.readFloat("m_Delay_AutoReload");               // +0x90C
    m_WeaponMinimumHandlingLevelToHaveToLaunchExpertReloadAnims =
        tuning.readInt("m_WeaponMinimumHandlingLevelToHaveToLaunchExpertReloadAnims");  // +0x910

    // The foot kick, the aiming helper, the hand-to-hand curves, the U-turn and the input windows of the actions
    m_Footkick_AnimSpeedRatioCurve = curveGet(tuning.readKey("m_Footkick_AnimSpeedRatioCurve"));  // +0x83C
    footkickMinPitch_ = tuning.readFloat("m_Footkick_MinPitch");                                      // +0x82C
    footkickMaxPitch_ = tuning.readFloat("m_Footkick_MaxPitch");                                      // +0x830
    footkickBlendSpeed_ = tuning.readFloat("m_Footkick_BlendSpeed");                                  // +0x834
    aimingHelperBlendSpeed_ = tuning.readFloat("m_AimingHelper_BlendSpeed");                          // +0x8AC
    noAimingHelperBlendSpeed_ = tuning.readFloat("m_NoAimingHelper_BlendSpeed");                      // +0x8B0
    noAimRotationFactor_ = tuning.readFloat("m_AimingHelper_NoAimRotationFactor");                    // +0x8B4
    noAimStrafeFactor_ = tuning.readFloat("m_AimingHelper_NoAimStrafeFactor");                        // +0x8B8
    snapTime_ = tuning.readFloat("m_AimingHelper_SnapTime");                                          // +0x8BC
    snapDistance_ = tuning.readFloat("m_AimingHelper_SnapDistance");                                  // +0x8C0
    hthMove_ = curveGet(tuning.readKey("hthCoefFromTime_Move"));                                  // +0x4B0
    hthRotate_ = curveGet(tuning.readKey("hthCoefFromTime_Rotate"));                              // +0x6AC
    m_UturnCurveAngularSpeed = curveGet(tuning.readKey("m_UturnCurveAngularSpeed"));              // +0x4B8
    shootMaxInputInteraction_ = tuning.readFloat("m_Shoot_MaxInputTimeWhenInteraction");              // +0x828
    footkickMaxInputInteraction_ = tuning.readFloat("m_Footkick_MaxInputTimeWhenInteraction");        // +0x84C

    // The HUD's (PlayableActorHud.cpp)
    m_Aiming_CrosshairActivate = tuning.readBool("m_Aiming_CrosshairActivate");            // +0x8C4
    m_HitScreen_Duration = tuning.readFloat("m_HitScreen_Duration");                        // +0x900
    m_VomitoScreen_Duration = tuning.readFloat("m_VomitoScreen_Duration");                  // +0x904
    m_HitIndicators_TemplateObject = tuning.readKey("m_HitIndicators_TemplateObject");  // +0x388
    m_Hit_MoveAnim = curveGet(tuning.readKey("m_Hit_MoveAnim"));                        // +0xB6C
    m_ammoIndicator_lowPercentage = tuning.readFloat("m_ammoIndicator_lowPercentage");      // +0xBAC
    m_healthbar_lowPercentage = tuning.readFloat("m_healthbar_lowPercentage");              // +0xBB0

    // The close headshot's blood (PlayableActorHealth.cpp)
    m_Headshot_BloodScreen = tuning.readKey("m_Headshot_BloodScreen");  // +0xB60
    m_SpitterScreen = tuning.readKey("m_SpitterScreen");                // +0xB44

    // The water on the lens (PlayableActorHealth.cpp)
    m_Water_OnScreen = tuning.readKey("m_Water_OnScreen");                          // +0xB4C
    m_Water_FadeInTime = tuning.readFloat("m_Water_FadeInTime");                        // +0xB54
    m_Water_DurationTime = tuning.readFloat("m_Water_DurationTime");                    // +0xB58
    m_Water_FadeOutTime = tuning.readFloat("m_Water_FadeOutTime");                      // +0xB5C
    m_Headshot_ProjectionDistance = tuning.readFloat("m_Headshot_ProjectionDistance");  // +0xB68

    // The view tweaks (rabbids::ViewTweakData, 0x48 bytes, registration 0x100EB1E0): index 0's
    // ladder curves (the other profiles fall back to it, 0x100F4220 / 0x100F42D0)
    const reflx::View viewTweaks = actor.element("m_ViewTweaks", 0);
    if (!viewTweaks.valid())
        Gear::logCoded("Rabbids", Gear::Severity::Error, kLogNoViewTweaks,
                       "rabbids::PlayableActor: no m_ViewTweaks[0]");
    Tuning viewTuning(viewTweaks, "m_ViewTweaks[0]");
    viewCalibration_ = curveGet(viewTuning.readKey("CalibrationCurve"));
    aimingHelperSnapSpeed_ = curveGet(viewTuning.readKey("aimingHelperSnapSpeed"));
    ladderCurves_[0][0] = curveGet(viewTuning.readKey("ladder_ClimbUp_Input_Offset_Hor"));
    ladderCurves_[0][1] = curveGet(viewTuning.readKey("ladder_ClimbUp_Input_Offset_Ver"));
    ladderCurves_[1][0] = curveGet(viewTuning.readKey("ladder_ClimbDown_Input_Offset_Hor"));
    ladderCurves_[1][1] = curveGet(viewTuning.readKey("ladder_ClimbDown_Input_Offset_Ver"));

    // The torch: [0] the first person's offset and blend, [1] the third person's
    m_displayFlashLight = tuning.readBool("m_displayFlashLight");
    m_flashLightTemplate = tuning.readKey("m_flashLightTemplate");
    offsetPos_[0] = tuning.readVec3("m_flashLight_OffsetPos");
    offsetRotations_[0] = tuning.readVec3("m_flashLight_OffsetRotations");
    blendCoef_[0] = tuning.readFloat("m_flashLight_BlendCoef");
    offsetPos_[1] = tuning.readVec3("m_flashLight_OffsetPos_Third");
    offsetRotations_[1] = tuning.readVec3("m_flashLight_OffsetRotations_Third");
    blendCoef_[1] = tuning.readFloat("m_flashLight_BlendCoef_Third");

    // A curve array of the actor's: the first `count` curves, with a warning when the data holds another number
    auto readCurves = [&](const char* name, MathCurve** out, size_t count) {
        const size_t found = actor.arraySize(name);
        if (found != count)
            Gear::logCoded("Rabbids", Gear::Severity::Warning, kLogFlashLightCurveCount,
                           "rabbids::PlayableActor: %s has %zu curves, expected %zu", name, found, count);
        for (size_t i = 0; i < count && i < found; i++)
            if (auto key = actor.keyElement(name, i)) out[i] = curveGet(*key);
    };

    readCurves("m_flashLight_BlinkCurve", m_flashLight_BlinkCurve, kBlinkCurveCount);
    readCurves("m_flashLight_CinematicCurve", m_flashLight_CinematicCurve, kCinematicCurveCount);
    readCurves("m_flashLight_JammerCurve", m_flashLight_JammerCurve, kJammerCurveCount);
    fadeInCurve_ = curveGet(tuning.readKey("m_flashLight_FadeInCurve"));
    fadeOutCurve_ = curveGet(tuning.readKey("m_flashLight_FadeOutCurve"));
    m_flashLight_BatterieConsumeSpeed = tuning.readFloat("m_flashLight_BatterieConsumeSpeed");
    consumeSpeedLowBeam_ = tuning.readFloat("m_flashLight_BatterieConsumeSpeedLowBeam");
    highBeamToggleHoldTime_ = tuning.readFloat("m_flashLight_HighBeamToggleHoldTime");
    m_flashLight_BatterieFillinSpeed = tuning.readFloat("m_flashLight_BatterieFillinSpeed");
    m_flashLight_BatterieTimeout = tuning.readFloat("m_flashLight_BatterieTimeout");
    m_flashLight_BatterieMinToBlink = tuning.readFloat("m_flashLight_BatterieMinToBlink");
    m_flashLight_BatterieBlink = curveGet(tuning.readKey("m_flashLight_BatterieBlink"));
    m_flashLight_BatterieMinToOrange =
        tuning.readFloat("m_flashLight_BatterieMinToOrange");  // (the inventory screen's, 0x101FCFD0)
    flashLightUser_.actor = this;
}

PlayableActor::~PlayableActor() {
    // Its manager's game player forgets it (the actor's +0x328, 0x1019A8A0). [I] Its own manager: the
    // worlds' swap to the front end makes a second players list while the first still runs, which
    // the DLL's single DAT_103952F4 doesn't have (docs/deviations.md T220)
    if (manager_)
        manager_->actorDestroyed(this);
    else if (PlayerManager* players = PlayerManager::instance())
        players->remoteActorDestroyed(
            this);  // ours (co-op): a body of another machine's player, dropped with its level

    // vt+0xB4 (0x100E11A0): the listener out of the user manager
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->userRemove(&flashLightUser_);
}

void PlayableActor::teardown() {
    // 0x100E11A0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (remoteInventoryRef_) remoteWeaponRelease();  // ours (co-op): a remote body's weapon does not outlive it
    remoteFalloffSet(nullptr);  // ours (co-op): nor its sounds' falloff
    if (flashLightRef_) {
        // The reference holds a live object (its serial +8 positive, the object +4)
        if (OBJ* torch = ai.SCR_ObjRefResolve(flashLightRef_)) ai.OBJ_DestroyRequest(torch);
        flashLightRef_ = nullptr;
        flashLight_ = nullptr;

        for (MDF*& light : highLights_) light = nullptr;  // +0xE88..+0xE90
        lowLights_[0] = nullptr;          // +0xE94
    }


    forcedMove_.reset();  // +0x1010
    g_ai_EngineInterface->worldCallbacksRemove(modifier);  // vt+0x58
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->userRemove(&flashLightUser_);
}

void PlayableActor::init() {
    // 0x100E72C0 (after the base's, 0x102562C0): the health's maximum (+0x2C0) m_HealthMax_Story
    // (m_HealthMax_RTS with the game flags' bit 6, [I] 0: no game flow), the health set to it
    // (vt+0xE0(max, 0, 0)); +0xE48, +0xE4C, +0xE64 cleared, +0xE60 m_TimeAfterGrab_Invicibility (not
    // mirrored: nothing reads them here); the torch. The actor's own sound helper isn't
    // mirrored. The behaviour table and the manager's channel mask, 0xBF
    // (vt+0x104 = 0x100E00A0 -> 0x1025DE10; [I] where vt+0x104 is called isn't traced: here,
    // before any behaviour starts)
    maxHealth_ = m_HealthMax_Story;
    healthSet(maxHealth(), false, false);
    g_AIFunctionTable->OBJ_ControlSet(object, kControlFlagActor, 0);
    flashLightCreate();
    behaviours_.maskSet(kBehaviourChannelMask);
}

void PlayableActor::start() {
    // The base's (rabbids::Entity 0x10256290 -> 0x1025CA20): AfterPhysics_CB on the world's event 1
    // (0x1000B220: ai::EngineInterface vt+0x4C with list 0). [I] Its placement of the puppet at the
    // actor (vt+0xB0, 0x10255A20) is the tools' spawn's (PlayerManager::spawn; docs/deviations.md
    // T10).
    afterPhysicsHook();

    // 0x100E7280: the +0x378 listener for the object pass's end
    if (g_LyNUserManagerInterface)
        g_LyNUserManagerInterface->userAdd(&flashLightUser_, LyNUserManagerInterface::kObjectPassEnd);
}

void PlayableActor::update(f32 dt) {
    if (!manager_ || !puppet_ || !camera_ || !manager_->spawned()) return;

    // 0x10251910: vt+0x48, vt+0x4C, vt+0x50.
    // vt+0x48 (0x100DB340): the heartbeat, the landing (its sector update isn't mirrored) and the
    // fall's damage, the Entity's update (0x10253210: the move command reset, 0x1025B790 ->
    // 0x10259F00; the pafs dispatched, the death started; then the fall's reference), the breath
    // (0x100E0D60), the running zoom (vt+0x204), then the arms' behaviour
    heartbeat();
    landing(dt);
    fallDamage();
    actorUpdate(dt);
    breathe();

    // (+0xC60 / +0xC64: [I] not mirrored.) With no network replica (+0x18): the hit indicators
    // (0x100DF7B0: copies of m_HitIndicators_TemplateObject, HIT_DIR.obj, turned toward each hit
    // and faded through their material animation), the hit screen (0x100DFFD0), the vomit
    // screen's time (+0xD78, and +0x32C with the HUD), the HUD's gauges (0x100E4220)
    hitIndicatorsUpdate(dt);
    hitScreenUpdate(dt);
    vomitUpdate(dt);
    hudUpdate(dt);
    weaponAimUpdate(dt);  // 0x100E6DF0

    // Then, as 0x100DB340 orders them (the DLL's first game flag test, bit 6 with the game flow's mode
    // 1, is the multiplayer's: clear in the campaign): the noise (0x100DC590), the anxious voice's
    // list stopped or kept, then the running zoom (vt+0x204)
    noiseUpdate();
    anxiousVoice();
    updateRunningZoom(dt);

    // The time since the last grab (+0xE60) counted, the invincibility's timer (+0xE64) down
    sinceGrab_ = sinceGrab_ + dt;
    if (0.0f < invincibility_) invincibility_ = invincibility_ - dt;
    grabLevelUpdate();

    // m_SpoolableActions' running timers counted down to 0
    for (SpoolableAction& spoolable : m_SpoolableActions)
        if (0.0f < spoolable.timer) spoolable.timer = spoolable.timer - dt < 0.0f ? 0.0f : spoolable.timer - dt;

    weaponRenderFollow();    // +0xE58: the weapon hidden while list 1013 is live
    armsDepthRangeFollow();  // the actor's puppet's depth range made the weapon in use's (0x100DBFC7)
    armsStart();
    interactionFrameUpdate();  // the vt+0x48's end: the corpse loot's frame put back (0x100DB340)

    // vt+0x4C (0x10253CB0): the controller (the input read through the PlayerManager's key
    // table), then the behaviours
    input_ = manager_->controlInput();
    controller_.update(dt, input_);
    behaviours_.update(dt);

    // vt+0x50 (0x100DB2E0): 0x100E34D0, the puppets (0x100E47B0), the blood (0x100DC8B0),
    // 0x100E5300, the spit screen (0x100E2EE0), 0x100E1260, then 0x102531D0 -> 0x1025B300, the
    // command resolved into the puppet's target.
    shakeUpdate();
    setupPuppets();
    headshotBloodUpdate();
    waterScreenUpdate(dt);  // 0x100E5300 (the water on the lens, then the water curtain)
    spitScreenUpdate();     // 0x100E2EE0
    burnUpdate(dt);         // 0x100E1260
    commandResolve();
}

void PlayableActor::placed() {
    // 0x10255A20 after the puppet's placement (0x1025C910): the puppet's position (+0x188), and
    // the fall's reference at the actor's height (+0x304)
    if (puppet_) lastPuppetPos_ = puppet()->position();
    fallReference_ = object->posGet().z;
}

void PlayableActor::lookReset(bool on) {
    // vt+0x60 (0x100E1670): the puppet's (vt+0x94(0): itself) look at the actor's sight
    // (OBJ_SightGet), Z up, the pitch 0 (vt+0x108)
    if (!on || !puppet_) return;
    Gear::Vec3 sight;
    g_AIFunctionTable->OBJ_SightGet(object, &sight);
    puppet()->lookSet(sight, {0.0f, 0.0f, 1.0f}, 0.0f);
}

void PlayableActor::setGait(int gait) {
    HumanPuppet& puppet = *this->puppet();

    // 0x100E0780: the running zoom's curve follows the gait
    if (gait == kGaitRun) {
        if (puppet.gait() != kGaitRun && m_ViewTweaks_RunningStartZoomCurve != zoomCurve_) {
            zoomCurve_ = m_ViewTweaks_RunningStartZoomCurve;
            zoomT_ = 0;
            zoomRate_ = 1;
        }
    } else if (puppet.gait() == kGaitRun) {
        // The zoom out starts where the zoom in got to
        // FUN_100DCDC0
        const f32 done = zoomCurve_ ? zoomT_ / g_AIFunctionTable->MTH_FloatCurveMaxXGet(zoomCurve_) : 1.0f;
        if (m_ViewTweaks_RunningEndZoomCurve != zoomCurve_) {
            zoomCurve_ = m_ViewTweaks_RunningEndZoomCurve;
            zoomT_ = 0;
            zoomRate_ = 1;
        }

        if (zoomCurve_)
            zoomT_ = g_AIFunctionTable->MTH_FloatCurveMaxXGet(zoomCurve_) *
                     std::fmin(1.0f, std::fmax(0.0f, 1.0f - done));  // FUN_100DCD30
    }

    puppet.setGait(gait);
}

void PlayableActor::updateStamina(int kind, f32 dt) {
    // 0x100E0870: 0 running, 1 push-back (the shove, behaviour 0x2B), 2 hand-to-hand bash (the
    // swing, 0x3F), 3 refill
    const int difficulty = profileEasy() ? 1 : 0;  // 0x101BD080, tested by each stamina value
    f32 delta = 0;

    if (kind == kStaminaRunning) {
        // (With bit 6 of the game flags' [DAT_10379E8C+0x10CC]+0x84 set, a drain is cancelled while
        // 0x102DB5C0's object has +0x4CC > 0. [I] The game flags are taken as 0, as the torch's:
        // docs/deviations.md T12.)
        delta = -(staminaDrainRunning_[difficulty] * dt);
    } else if (kind == kStaminaPushBack) {
        delta = -(staminaDrainPush_[difficulty] * dt);  // 0x100E0BA0
    } else if (kind == kStaminaHandToHandBash) {
        delta = -(staminaDrainBash_[difficulty] * dt);  // 0x100E0B50
    } else if (kind == kStaminaRefill) {
        if (refillDelay_ <= 0.0f) {
            // (vt+0x12C first: 0x100DF6B0, which returns the actor and does nothing)
            delta = (staminaLow_ ? staminaRefillLow_[difficulty] : staminaRefill_[difficulty]) * dt;  // FUN_100E0CD0
        } else {
            // At stamina 0, once until reset (+0xC51): 0x100E22F0 queues m_Rumble_Stamina.
            // The shipped PC descriptor is mode 0 with a null curve, so 0x102BE6B0 discards it.
            if (stamina_ <= 0.0f && !staminaRumbleQueued_) {
                PadRumble::queue(rumbleStamina_);
                staminaRumbleQueued_ = true;
            }

            refillDelay_ = refillDelay_ - dt;
        }
    }

    applyStamina(delta);
}

void PlayableActor::applyStamina(f32 delta) {
    // 0x100E09F0
    const int difficulty = profileEasy() ? 1 : 0;  // 0x101BD080

    f32 clamped = delta + stamina_;
    if (clamped < 0.0f) clamped = 0.0f;
    if (1.0f - clamped < 0.0f) clamped = 1.0f;
    stamina_ = clamped;

    // m_CheatMode_StaminaUnlimited ([DAT_10379E8C]+0x1074, off in retail) keeps the stamina at 1
    if (cheatStaminaUnlimited()) stamina_ = 1.0f;

    // A drain restarts the refill's delay, the low one when the stamina was already low; +0xC58
    // keeps the stamina it left (read elsewhere, not mirrored)
    if (delta < 0.0f)
        refillDelay_ = staminaLow_ ? staminaDelayLow_[difficulty] : staminaDelay_[difficulty];  // FUN_100E0C40
    if (!staminaLow_) {
        if (stamina_ <= staminaLowThreshold_[difficulty]) staminaLow_ = true;
    } else {
        if (staminaNormalThreshold_[difficulty] <= stamina_) staminaLow_ = false;
    }

    // The Stamina switch variable (10, global): 0 at >= 0.5, 1 at >= 0.2, 2 at >= 0.1, else 3
    // (slib::ai vt+0x4C with no owner). No sound the player plays reads it.
    i32 band;
    if (kStaminaBandNormal <= stamina_)
        band = 0;
    else if (kStaminaBandTired <= stamina_)
        band = 1;
    else if (stamina_ < kStaminaBandWinded)
        band = 3;
    else
        band = 2;

    g_slib_ai->switchSet(nullptr, kStaminaSwitch, band);
}

// This part was an unflagged file (the unit is built with -ffp-contract=off now that the breath is folded in): its sum
// stays fused
#pragma clang fp contract(on)
void PlayableActor::updateRunningZoom(f32 dt) {
    CAM_PlayableActorCamera& camera = *camera_;

    // 0x100DCE10: the camera's zoom (cam +0x34 = 1/z) follows the curve at most π per second
    const f32 currentScale = 1.0f / camera.zoom;
    f32 target = 1.0f;
    if (zoomCurve_) {
        const f32 maxX = g_AIFunctionTable->MTH_FloatCurveMaxXGet(zoomCurve_);

        f32 curveTime = zoomRate_ * dt + zoomT_;
        if (maxX - curveTime < 0.0f) curveTime = maxX;
        zoomT_ = curveTime;

        target = g_AIFunctionTable->MTH_FloatCurve(zoomCurve_, curveTime);
        const f32 end = g_AIFunctionTable->MTH_FloatCurve(zoomCurve_, maxX);

        bool keep;
        if (end <= target) {
            if (target <= currentScale) goto use;
            keep = currentScale < end;
        } else {
            if (currentScale <= target) goto use;
            keep = end < currentScale;
        }

        if (!keep && end != currentScale) target = currentScale;
    }
use:
    camera.zoom = 1.0f / moveToward(currentScale, target, dt * kZoomMaxSpeed);
}
#pragma clang fp contract(off)

// rabbids::PlayableActor's behaviours: the arms' behaviour started each frame (vt+0x48's end,
// 0x100DBC9A). (Their starts, 0x10253F60 direct and 0x10253DA0 resumable, are rabbids::Actor's; the
// resolution of the move command, vt+0x50 -> 0x102531D0 -> 0x1025B300, rabbids::Entity's.)
// docs/player.md, Behaviours.
void PlayableActor::armsStart() {
    // 0x100DB340's 0x100DBC90..0x100DBD7A: the actor's puppet of kind 0 (+0xBC vt+0x94(0)) deeper
    // than 1.2 m (0x10273F90): the arms in deep water, 0x58, when it may start (CanDo(0x58, 0);
    // the table's factory, 0x1025D300, else the class made in place, vtable 0x1031A730;
    // docs/gameplay/water.md 4); else, unless 0x58 runs, 0x13 (the arms' with channel 0x40, which
    // the mask leaves out) or else 0x12 when it may start; the handle released at once
    BehaviourHandle handle;
    const Puppet* mainPuppet = puppet() ? puppet()->puppetOfKind(kPuppetKindMain) : nullptr;
    if (mainPuppet && mainPuppet->waterDepthOver(kDeepWaterDepth)) {
        if (canDo(kBehaviourDeepWater, false)) startDirect(handle, behaviourCreate(kBehaviourDeepWater));
        return;
    }

    if (isRunning(kBehaviourDeepWater)) return;
    if (canDo(kBehaviourArmsAim, false)) {
        startDirect(handle, behaviourCreate(kBehaviourArmsAim));
    } else if (canDo(kBehaviourArms, false)) {
        startDirect(handle, std::make_unique<BehaviourArms>());  // 0x100D8510
    }
}

void PlayableActor::burnUpdate(f32 dt) {
    // 0x100E1260, after spit/water effects in 0x100DB2E0. This is the
    // third-person puppet's FX item 0, not an invented screen-space overlay.
    // The timer stops counting once dead; incoming 0x200 pafs rearm it to 3 s.
    if (healthOf(false) > 0) burnTime_ = std::max(0.0f, burnTime_ - dt);

    auto* third = puppet_ ? dynamic_cast<HumanPuppetThird*>(puppet_->puppetOfKind(kPuppetKindThird)) : nullptr;
    if (!third || third->fxItemRunning(kBurnFxItem) == (burnTime_ > 0)) return;

    if (burnTime_ > 0)
        third->fxItemStart(kBurnFxItem);  // 0x1007E9E0
    else
        third->fxItemStop(kBurnFxItem);  // 0x1007EAB0
}

// rabbids::PlayableActor's breath (0x100E0D60, every frame from vt+0x48 0x100DB340, right after
// the Entity's update 0x10253210 and so before this frame's controller): the recovery breath while
// the stamina is low, the run breath while the puppet runs, either one left to finish while the
// stamina refills, with the stamina as their instance parameter 5; and, while running, the voice of
// running into a wall; and the anxious voice a chasing zombie asks for. docs/player.md, Stamina and
// breathing.
namespace {
// The voice kit (rank 1: the survivor's PC_Male_Gen_*.snk) and its items. Each is a switch
// multi-player on MC_State (variable 7: 0 Normal, 1 Stress), a global variable only the enemy
// manager sets (0x10292D70)
constexpr i32 kVoiceKit = 1;
constexpr i32 kRunBreath = 0;        // ONO_RUN_BREATH_M*.smp
constexpr i32 kRunCollision = 1;     // ONO_RUN_COLLISION_SRVM*.smp
constexpr i32 kRecoveryBreath = 2;   // ONO_RUN_BREATREC_SRVM*.smp
constexpr i32 kAnxious = 4;          // ONO_ISANXIOUS
constexpr i32 kNoItem = -1;          // the breath's item when nothing should play
constexpr u32 kStaminaParam = 0x73;  // instance parameter 5 (0x6E + 5): the run breath's Vol_Stamina.crv
constexpr i64 kWallReport = 1;       // DYN report type mask: wall
constexpr i64 kReportNormal = 0;     // DYN_ReportGetV's field: the report's normal
constexpr i64 kReportPoint = 3;      // DYN_ReportGetV's field: the report's point
}  // namespace

void PlayableActor::breathe() {
    // 0x100E0D60
    i32 item = kNoItem;
    if (staminaLow_) {
        item = kRecoveryBreath;
    } else if (puppet_ && puppet()->gait() == kGaitRun) {
        // Running: the puppet's vt+0x90 (0x100DF6B0, the puppet itself) and its gait (vt+0x1A4,
        // +0x2B0), which the run behaviour set on entry, last frame
        item = kRunBreath;
        runCollision();
    } else if (stamina_ < 1.0f) {
        // Refilling: the breath the list holds plays to its end, if it still plays (0x10039C30)
        if (breath_.item == kRecoveryBreath) {
            if (soundListPlaying(breath_)) item = kRecoveryBreath;
        } else if (breath_.item == kRunBreath) {
            if (soundListPlaying(breath_)) item = kRunBreath;
        }

        wallBumped_ = false;
    }

    if (item == kNoItem) {
        // Full stamina and not running, or the breath ended: the list stopped (0x1025C080 -> the
        // puppet's 0x10274FF0 -> 0x1003A440: what plays stopped when it holds an item, the item
        // forgotten)
        if (puppet_) soundListStop(breath_);
        breathTell(kNoItem);

        return;
    }

    // vt+0x98 (0x1025C000 -> the puppet's 0x10274DE0): not restarted while the list holds that item
    // and it plays, so a breath starts again when the last one ended; a change of item stops the
    // other. Then instance parameter 5 is the stamina on the list's instances (0x10039E00).
    playSound(item, breath_, -1, -1, kVoiceKit);
    soundListParamSet(breath_, kStaminaParam, stamina_);
    breathTell(item);
}

void PlayableActor::breathTell(i32 item) {
    // Ours (co-op, coop.md 12.56): the breath's item told to the others when it changes (not each frame), its body keeping it playing
    if (item == breathTold_ || remoteBody()) return;
    breathTold_ = item;
    CoopLink::bodyEventSend(u8(RemoteBodyEvent::Breath), 0, item);
}

void PlayableActor::runCollision() {
    // 0x100E0D60's running branch: once per contact (+0xC50, cleared on a frame without a wall
    // report), when the actor's puppet's DYN (vt+0x94(0), +0x1F8: either person's) reported a wall
    // in its last apply that it runs into head-on (the newest wall report's normal · its object's sight,
    // vt+0x2C, below −0.95) at more than 0.3 m above its feet (the report's point, less its
    // object's position, vt+0x18), voice item 1 into a local tracked list (0x1000D3F0(0, 0))
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const Puppet* first = puppet()->puppetOfKind(kPuppetKindMain);
    MDF* dyn = first ? first->dyn() : nullptr;

    if (ai.DYN_HasWallReport(dyn) == 0) {
        wallBumped_ = false;
        return;
    }

    if (wallBumped_) return;

    Gear::Vec3 normal, point;
    ai.DYN_ReportGetV(dyn, 0, kWallReport, kReportNormal, &normal);
    ai.DYN_ReportGetV(dyn, 0, kWallReport, kReportPoint, &point);

    const Gear::Vec3 sight = first->sight();
    const f32 facing = (normal.x * sight.x + normal.y * sight.y) + normal.z * sight.z;
    if (!(facing < kHeadOnFacing)) return;
    if (!(kWallMinHeight < point.z - first->position().z)) return;

    SoundInstanceList list{{0}, 0};
    playSound(kRunCollision, list, -1, -1, kVoiceKit);
    wallBumped_ = true;
}

void PlayableActor::enemyAttackFeedback(const Entity& enemy) {
    // 0x100B2DA0 (this: the target's actor's vt+0x12C, the playable actor), on every frame of a
    // zombie's engage decision (0x100B3160) with the player as its target: once asked for this
    // frame, nothing more; else asked for when the enemy's object is closer than
    // m_Stimuli_EnemyAttackFeedbackDistance (+0x8D4) to the actor's (3D, squared)
#pragma clang fp contract(off)
    if (anxious_) return;

    const Gear::Vec3 enemyPos = enemy.object->posGet();  // its object's vt+0x18
    const Gear::Vec3 actorPos = object->posGet();
    const f32 dx = actorPos.x - enemyPos.x;
    const f32 dy = actorPos.y - enemyPos.y;
    const f32 dz = actorPos.z - enemyPos.z;

    if (dy * dy + dx * dx + dz * dz < m_Stimuli_EnemyAttackFeedbackDistance * m_Stimuli_EnemyAttackFeedbackDistance)
        anxious_ = true;
}

void PlayableActor::anxiousVoice() {
    // 0x100DB340, after the noise (0x100DC590) and before the running zoom (vt+0x204): while asked
    // for (+0xCC4), vt+0x98(4, +0xCB0, no switch, kit 1): voice item 4, not restarted while it
    // plays; else the list stopped (0x1025C080). The request cleared for the next frame
    if (anxious_)
        playSound(kAnxious, anxiousSounds_, -1, -1, kVoiceKit);
    else if (puppet_)
        soundListStop(anxiousSounds_);
    // ours (co-op, coop.md 12.56): told to the others when it starts or stops, its body plays it there
    if (anxious_ != anxiousTold_ && !remoteBody()) {
        anxiousTold_ = anxious_;
        CoopLink::bodyEventSend(u8(RemoteBodyEvent::Anxious), 0, anxious_ ? 1 : 0);
    }

    anxious_ = false;
}

// rabbids::PlayableActor's side of the zombies' attacks: the slots a zombie takes while it
// prepares a grab or a punch (+0xE50, +0xE54), whether it may attack (0x100DCF70), the dodge's
// window with its HUD text, and the grab's level (m_grabBiteParams). docs/gameplay/zombies.md 4.4.
namespace {
OBJ* resolve(OBJRef* ref) { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }
}  // namespace

void PlayableActor::attackedLoad(const reflx::View& actor) {
    // +0x944 m_TimeAfterGrab_Invicibility (0x100E88A0); the init (0x100E7351) starts the time since
    // the last grab (+0xE60) at it, so the player may be attacked at once
    Tuning tuning(actor, kClassName);
    m_TimeAfterGrab_Invicibility = tuning.readFloat("m_TimeAfterGrab_Invicibility");
    sinceGrab_ = m_TimeAfterGrab_Invicibility;

    // m_grabBiteParams (+0x934)
    const size_t count = actor.arraySize("m_grabBiteParams");
    for (size_t i = 0; i < count; ++i) {
        Tuning params(actor.element("m_grabBiteParams", i), "rabbids::PlayableActor::GrabBiteParams");
        grabBiteParams_.push_back(
            {params.readFloat("m_timeToReturnToPreviousLevel"), params.readBool("m_displayBloodScreen")});
    }
}

void PlayableActor::grabLetGo() {
    // 0x100F9B20's part: +0xE4E = 1; the grabber's reference released (+0xE50); +0xE5C = min(+0xE5C
    // + 1, the count − 1) (unsigned: with no params, + 1); +0xE60 = 0
    grabber_ = nullptr;

    const u32 last = u32(grabBiteParams_.size()) - 1u;
    const u32 raised = grabLevel_ + 1u;
    grabLevel_ = raised < last ? raised : last;
    sinceGrab_ = 0.0f;
}

void PlayableActor::grabLevelUpdate() {
    // 0x100DB340 (0x100DBDC4..0x100DBE81)
    const u32 count = u32(grabBiteParams_.size());
    if (grabLevel_ != 0 && attackable(nullptr)) {  // 0x100DCF70(0)
        const f32 returnTime = grabLevel_ < count ? grabBiteParams_[grabLevel_].returnTime : 0.0f;
        if (returnTime < sinceGrab_) {
            grabLevel_ = grabLevel_ - 1u;
            if (grabLevel_ >= count || !grabBiteParams_[grabLevel_].bloodScreen) hitScreenTimer_ = 0.0f;  // +0xD74
        }
    }

    if (grabLevel_ < count && grabBiteParams_[grabLevel_].bloodScreen && hitScreenTimer_ < kHitScreenHold)
        hitScreenTimer_ = kHitScreenHold;
}

bool PlayableActor::attackable(OBJ* zombie) const {
    // 0x100DCF70 (the immunity, 0x10273FC0, the actor's puppet's kind 0: vt+0x94(0), either person's)
    bool ok = !held_;
    OBJ* currentGrabber = grabber();
    OBJ* currentPuncher = puncher();

    if ((currentGrabber || currentPuncher) && zombie) ok = ok && (currentGrabber == zombie || currentPuncher == zombie);
    ok = ok && m_TimeAfterGrab_Invicibility <= sinceGrab_;
    if (const Puppet* first = puppet_ ? puppet()->puppetOfKind(kPuppetKindMain) : nullptr)
        ok = ok && !first->pafImmune();

    return ok;
}

OBJ* PlayableActor::grabber() const { return resolve(grabber_); }
OBJ* PlayableActor::puncher() const { return resolve(puncher_); }

void PlayableActor::grabberSet(OBJ* zombie) {
    // (0x1000B810 on +0xE50)
    grabber_ = zombie ? g_AIFunctionTable->OBJ_ObjRefGet(zombie) : nullptr;
}

void PlayableActor::puncherSet(OBJ* zombie) {
    // (0x1000B810 on +0xE54)
    puncher_ = zombie ? g_AIFunctionTable->OBJ_ObjRefGet(zombie) : nullptr;
}

void PlayableActor::avoidWindowOpen() {
    // 0x100E3130: +0xE4C = 0x100 (as a word); the HUD's "Avoid" with icon 4 for the device type 1, else
    // 5 (the controller's +0x2C54)
    avoided_ = false;
    avoidWindow_ = true;
    const i32 icon = (player_ && player_->controller && player_->controller->inputType() == kInputTypeKeyboard)
                         ? kAvoidIconKeyboard
                         : kAvoidIconPad;

    if (Hud* hud = gameHud()) hud->activeTextSet(true, kAvoidText, icon);
}

void PlayableActor::avoidWindowClose() {
    // 0x100DF170
    avoided_ = false;
    avoidWindow_ = false;
    const i32 icon = (player_ && player_->controller && player_->controller->inputType() == kInputTypeKeyboard)
                         ? kAvoidIconKeyboard
                         : kAvoidIconPad;

    if (Hud* hud = gameHud()) hud->activeTextSet(false, kAvoidText, icon);
}

bool PlayableActor::avoidTake() {
    // 0x100DF320, 0x100E2460(0)
    const bool wasAvoided = avoided_;
    avoided_ = false;
    return wasAvoided;
}

}  // namespace Rabbids
