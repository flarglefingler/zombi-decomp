// rabbids::HumanPuppetFPS's idle variations: the first-person arms' fidgets (docs/formats/animation.md
// 5.2). m_GenericActionVariations lists, per action, the variations that may replace it after a
// delay (Weapon_Wait 39 -> Weapon_Variation_Wait_VR01 65). Every PlayAction arms one (0x100762D0's
// end); the animation update's timer (0x100765B0) plays the action again when it runs out, and the
// puppet's vt+0x148 (0x10076290) turns that into the variation (PuppetActions::pick).

#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"

#include <cstdlib>

#include "Rabbids/Library/Random.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Rabbids {

namespace {
constexpr f32 kNoDelay = -1.0f;        // [0x103193E4]: no forced launch matched the action played before
constexpr f32 kShortestDelay = 0.001f; // [0x10320588]: a forced launch's delay is at least this

// A test-only switch (not the game's): ZD_NO_IDLE_VARIATIONS=1 leaves the variations unarmed, so
// the arming draws nothing from the gamecode's generator and its table. The checks whose outcome
// rides on a fixed run of draws (a shot's spread, which zombie spawns, a roamer's timings) set it,
// as they were recorded before the variations were mirrored (docs/engine.md, Debug variables).
bool idleVariationsDisabled() {
    static const bool off = Gear::switchGet("ZD_NO_IDLE_VARIATIONS") != nullptr;
    return off;
}
}  // namespace

void HumanPuppetFPS::idleVariationsRead(const reflx::View& puppet) {
    // rabbids::GenericActionVariation: AnimToReplace, AnimVariation (animVariation,
    // appearanceProbability, DelayToReplace_Min / _Max) and ForcedLaunchAnims (anim, delay)
    const size_t count = puppet.arraySize("m_GenericActionVariations");
    for (size_t i = 0; i < count; i++) {
        const reflx::View entry = puppet.element("m_GenericActionVariations", i);
        IdleVariations v;
        v.replaced = entry.i32Field("AnimToReplace").value_or(-1);
        const size_t variations = entry.arraySize("AnimVariation");
        for (size_t j = 0; j < variations; j++) {
            const reflx::View a = entry.element("AnimVariation", j);
            IdleVariation animation;
            animation.action = a.i32Field("animVariation").value_or(-1);
            animation.weight = a.i32Field("appearanceProbability").value_or(0);
            animation.delayMin = a.f32Field("DelayToReplace_Min").value_or(0.0f);
            animation.delayMax = a.f32Field("DelayToReplace_Max").value_or(0.0f);
            v.variations.push_back(animation);
        }

        const size_t forced = entry.arraySize("ForcedLaunchAnims");
        for (size_t j = 0; j < forced; j++) {
            const reflx::View f = entry.element("ForcedLaunchAnims", j);
            v.forced.push_back({f.i32Field("anim").value_or(-1), f.f32Field("delay").value_or(0.0f)});
        }

        idleVariations_.push_back(std::move(v));
    }
}

void HumanPuppetFPS::idleVariationsArm(i32 previousAction, i32 action) {
    // 0x100762D0, after the PlayAction: nothing armed, then every variation of the entries for
    // `action` that the kit has goes into the draw `appearanceProbability` times, each with the delay
    // of the entry's forced launch that comes from the action played before (at least 0.001 s), or
    // −1 when none does
    if (idleVariationsDisabled()) return;
    variationTimer_ = 0.0f;  // +0x828
    actions_.variationSet(-1, -1);  // +0x82C, +0x830
    std::vector<const IdleVariation*> draw;
    std::vector<f32> delays;
    for (const IdleVariations& entry : idleVariations_) {
        if (entry.replaced != action) continue;
        for (const IdleVariation& variation : entry.variations) {
            if (!hasAction(variation.action, false)) continue;  // 0x10272F90
            for (i32 n = 0; n < variation.weight; n++) {
                draw.push_back(&variation);
                f32 delay = kNoDelay;
                for (const IdleForcedLaunch& forced : entry.forced) {
                    if (previousAction == forced.from) {
                        delay = forced.delay;
                        if (delay - kShortestDelay < 0.0f) delay = kShortestDelay;
                    }

                    if (!(delay < 0.0f)) break;
                }

                delays.push_back(delay);
            }
        }
    }

    if (draw.empty()) return;

    // One of them by the gamecode's generator; its delay, or a draw between the variation's own
    // from the random table
    const i32 count = i32(draw.size());
    const i32 index = i32(g_zd_Random.step()) % count;
    const IdleVariation& chosen = *draw[size_t(index)];

    actions_.variationSet(-1, chosen.action);
    f32 delay = delays[size_t(index)];
    if (!(0.0f < delay)) {
        delay = chosen.delayMax - chosen.delayMin;
        delay = delay * g_zd_RandomTable.next();
        delay = delay + chosen.delayMin;
    }

    variationTimer_ = delay;
}

void HumanPuppetFPS::idleVariationsUpdate(f32 dt) {
    // 0x100765B0: with a variation armed (+0x82C): while the timer runs, counted down, and at 0 the
    // current action is the base (+0x830) and is played again, which the vt+0x148 turns into the
    // variation; with the timer at 0 or less and the base still the current action, played again
    // once it is no longer playing
    if (actions_.variationArmed() < 0) return;
    const bool b1 = actions_.b1();
    const bool b2 = actions_.b2();
    if (0.0f < variationTimer_) {
        variationTimer_ = variationTimer_ - dt;
        if (0.0f < variationTimer_) return;
        actions_.variationSet(actions_.action(), actions_.variationArmed());
        playAction(actions_.action(), b1, b2, actions_.flags());  // vt+0x128
    } else if (actions_.action() == actions_.variationBase()) {
        const i32 base = actions_.variationBase();
        if (actions_.notPlaying(base)) playAction(base, b1, b2, actions_.flags());
    }
}

}  // namespace Rabbids
