// rabbids::PlayableActor's breath (0x100E0D60, every frame from vt+0x48 0x100DB340, right after
// the Entity's update 0x10253210 and so before this frame's controller): the recovery breath while
// the stamina is low, the run breath while the puppet runs, either one left to finish while the
// stamina refills, with the stamina as their instance parameter 5; and, while running, the voice of
// running into a wall. docs/player.md, Stamina and breathing.

#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/playable_actor/playable_actor.h"

namespace rabbids {

namespace {
// The voice kit (rank 1: the survivor's PC_Male_Gen_*.snk) and its items. Each is a switch
// multi-player on MC_State (variable 7: 0 Normal, 1 Stress), a global variable only the enemy
// manager sets (0x10292D70)
constexpr i32 kVoiceKit = 1;
constexpr i32 kRunBreath = 0;       // ONO_RUN_BREATH_M*.smp
constexpr i32 kRunCollision = 1;    // ONO_RUN_COLLISION_SRVM*.smp
constexpr i32 kRecoveryBreath = 2;  // ONO_RUN_BREATREC_SRVM*.smp
constexpr u32 kStaminaParam = 0x73;  // instance parameter 5 (0x6E + 5): the run breath's Vol_Stamina.crv
constexpr i64 kWallReport = 1;       // DYN report type mask: wall
constexpr i64 kReportNormal = 0, kReportPoint = 3;  // DYN_ReportGetV's fields
}  // namespace

void PlayableActor::breathe() {
    // 0x100E0D60
    i32 item = -1;
    if (staminaLow_) {
        item = kRecoveryBreath;
    } else if (puppet_ && puppet()->gait() == 1) {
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
    if (item == -1) {
        // Full stamina and not running, or the breath ended: the list stopped (0x1025C080 -> the
        // puppet's 0x10274FF0 -> 0x1003A440: what plays stopped when it holds an item, the item
        // forgotten)
        if (puppet_) soundListStop(breath_);
        return;
    }
    // vt+0x98 (0x1025C000 -> the puppet's 0x10274DE0): not restarted while the list holds that item
    // and it plays, so a breath starts again when the last one ended; a change of item stops the
    // other. Then instance parameter 5 is the stamina on the list's instances (0x10039E00).
    playSound(item, breath_, -1, -1, kVoiceKit);
    soundListParamSet(breath_, kStaminaParam, stamina_);
}

void PlayableActor::runCollision() {
    // 0x100E0D60's running branch: once per contact (+0xC50, cleared on a frame without a wall
    // report), when the first-person puppet's DYN (vt+0x94(0), +0x1F8) reported a wall in its last
    // apply that it runs into head-on (the newest wall report's normal · its object's sight,
    // vt+0x2C, below −0.95) at more than 0.3 m above its feet (the report's point, less its
    // object's position, vt+0x18), voice item 1 into a local tracked list (0x1000D3F0(0, 0))
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const HumanPuppetFPS* first = puppet()->puppetOfType(0);
    zd_MDF* dyn = first ? first->dyn() : nullptr;
    if (ai.DYN_HasWallReport(dyn) == 0) {
        wallBumped_ = false;
        return;
    }
    if (wallBumped_) return;
    core::Vec3 normal, point;
    ai.DYN_ReportGetV(dyn, 0, kWallReport, kReportNormal, &normal);
    ai.DYN_ReportGetV(dyn, 0, kWallReport, kReportPoint, &point);
    const core::Vec3 s = first->sight();
    const f32 facing = (normal.x * s.x + normal.y * s.y) + normal.z * s.z;
    if (!(facing < -0.95f)) return;
    if (!(0.3f < point.z - first->position().z)) return;
    zd_SoundInstanceList list{{0}, 0};
    playSound(kRunCollision, list, -1, -1, kVoiceKit);
    wallBumped_ = true;
}

}  // namespace rabbids
