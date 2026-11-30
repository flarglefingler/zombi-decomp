// What a frame prints after it ran, in one function (HeadlessRun::afterFrame): it calls the logs the other
// Headless*.cpp files hold in their fixed order, and prints the blocks that have no file of their own: the flow row,
// the debug text, the corpses (--corpses and its attachment, behaviour and rain rows), the ragdoll slots, the shakes
// and hit feedback, the render parameters, the interaction prompt, the sound voices and, after the row of the frame,
// the water, weather, particle, splash, skin placement, fauna, object, placement, mounted weapon, ladder, C4, mine,
// destructible and explosion rows. Each block prints only the option it belongs to (HeadlessOptions.h); the lines are the ones the
// tools/ check scripts read.
// Was: the old headlessMain's afterFrame. [Its blocks are left in one function: cut into helpers, the compiler
// keeps fewer u32-to-float conversions, which the comparison of the compiled code (-fno-inline) reads as a change.]

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

namespace {

// The debug text's lines one frame can hold (the report array's size, and what debugTextGet is asked for)
constexpr i32 kDebugTextLineCapacity = 256;

// --ragdoll-slots: the bodies listed for one ragdoll, and the sizes of the buffers its row text is made in
constexpr u32 kRagdollBodiesListed = 12;
constexpr size_t kRagdollSlotTextSize = 200;
constexpr size_t kRagdollBodyTextSize = 40;

// --shakes: the fields compared with the last frame's (the shake count, its first action, the camera kit's action) and
// the hit feedback's (hit marks, copies, vomiting, vomit time in tenths of a second)
constexpr int kShakeFieldCount = 3;
constexpr int kHitFeedbackFieldCount = 4;
constexpr f32 kTenthsPerSecond = 10.0f;

// --render-params: the group the cinematics' bars use (0x20000000), whose block draws the border
constexpr u32 kBorderGroup = 0x20000000u;

// [I] The shortest fade duration the printed t is divided by (a guard against a zero duration; the blend factor
// itself is RenderParamsManager::blendFactor's, 0x6A6940)
constexpr f32 kMinimumFadeDuration = 0.001f;

// --matanim: the three values of the material animation's channel (clock, threshold, opacity)
constexpr int kMatAnimChannelCount = 3;

// --weather: the two global SLib parameters printed, counted from the table's first id [I] (0x96: the first game
// parameter the sound system keeps, 0x9B the rain, 0x9C the outside)
constexpr u32 kRainGameParam = 0x9B - 0x96;
constexpr u32 kOutsideGameParam = 0x9C - 0x96;

// --weather: the first-person items' draw bit (the arms and the weapon draw with it)
constexpr u32 kFirstPersonDrawMask = 0x100;

// --fauna: the signal list the sounds of an action kit sit in, the death actions (0x32 to 0x35) of a copy, the node
// number of "no action", and the body bone's hash (GPE_Raven::die)
constexpr u32 kFaunaSoundSignalList = 2000;
constexpr int kFaunaDeathActionFirst = 0x32;
constexpr int kFaunaDeathActionLast = 0x35;
constexpr int kNoNodeAction = 0xFFFF;
constexpr u32 kRavenBodyBone = 0xDED10611u;

// --object-activity: the control bit that keeps an object active whatever its sectors (0x602FE0), and the run-time
// flag the row prints as "inactive"
constexpr u32 kControlKeepActive = 0x40000u;
constexpr u32 kFlagInactive = 0x10000u;

// --c4: the modifier classes counted (the collision classes 0x14 = LyN::CollisionObject::kComponent and 0x44 = the
// motion setup's, and 3 = LyN::K3D::kComponentVisual, whose rendered items are numbered in order)
constexpr u32 kCollisionModifierType = 0x14;
constexpr u32 kMotionSetupModifierType = 0x44;
constexpr u32 kVisualModifierType = 3;

}  // namespace

// After each frame: the logs of what it did, and (with `rows`, the script's frames) the rows due
void HeadlessRun::afterFrame(u32 frame, bool rows) {
    LyN::BigFile::Library& library = *library_;
    PlayerSession& player = *player_;
    std::unique_ptr<LyN::Sound::System>& sound = *sound_;
    std::unique_ptr<LyN::Sound::SoundWorld>& soundWorld = *soundWorld_;
    const f32& dt = dt_;

    if (rows) printFlow(i32(frame));

    if (rows && debugTextLog) {
        // The text the developer menus and displays printed in the last frame, one row per line, only
        // when it differs from the one before
        static std::string previousKey;
        DebugTextLineReport lines[kDebugTextLineCapacity];
        const i32 lineCount = player.debugTextGet(lines, kDebugTextLineCapacity);
        std::string text;

        for (i32 i = 0; i < lineCount; ++i)
            text += Gear::format("%6u debug text %.2f,%.2f %08X %s\n", frame, lines[i].x, lines[i].y, lines[i].argb,
                                 lines[i].text);

        std::string key;
        for (i32 i = 0; i < lineCount; ++i)
            key += Gear::format("%.2f,%.2f %08X %s\n", lines[i].x, lines[i].y, lines[i].argb, lines[i].text);

        if (key != previousKey) {
            if (lineCount == 0) std::printf("%6u debug text (none)\n", frame);
            std::printf("%s", text.c_str());
            previousKey = key;
        }
    }

    if (rows && corpseRows && frame % u32(std::max(1, every)) == 0) {
        const auto corpses = player.corpses();
        std::printf("%6u %7.3f corpses %zu\n", frame, frame * dt, corpses.size());

        for (const ZombieState& corpse : corpses) {
            std::printf("%6u %7.3f corpse %s at %.3f,%.3f,%.3f apply %d/%d dead %.3f keep %d "
                        "cheap %d released %d decaying %d material %.3f/%.3f/%.3f ragdoll %02X "
                        "awake %u/%u dead %u cadavers %u effects %s\n",
                        frame, frame * dt, objName(corpse.puppet).c_str(), corpse.position.x, corpse.position.y,
                        corpse.position.z, corpse.actorApplies, corpse.puppetApplies, corpse.timeDead,
                        corpse.keepCadaver, corpse.cheap, corpse.released, corpse.decaying, corpse.decayClock,
                        corpse.decayOpacity, corpse.decayThreshold, corpse.ragdollFlags, corpse.ragdollsAwake,
                        corpse.ragdollMax, corpse.deadCount, corpse.cadaverCount, corpse.effects);
        }
    }

    if (rows && ragdollSlots) {
        // A line each frame the awake count or a ragdoll's bodies asleep change (and every `--every` frames):
        // the count and the cap, then every ragdoll with a body in mode 0 or 2 (the ones 0x10275F30 counts),
        // as #index of the world's actors: its counted, asleep and enabled bodies (bit i body i), the fastest
        // counted body (m/s, rad/s) and its time dead
        std::string line, key;
        u32 awake = 0;
        u32 cap = 0;
        u32 sleeping = 0;
        u32 index = 0;

        for (const ZombieState& zombie : player.actors()) {
            ++index;
            awake = zombie.ragdollsAwake;
            cap = zombie.ragdollMax;

            if (zombie.ragdollCommands[0])
                std::printf("%6u %7.3f slots cmd #%u %s awake %u/%u: %s\n", frame, frame * dt, index,
                            objName(zombie.puppet).c_str(), awake, cap, zombie.ragdollCommands);

            // (idle with no ragdoll body: nothing to say)
            if (!zombie.ragdollCountedMask && (zombie.ragdollFlags & 2)) continue;

            char slotText[kRagdollSlotTextSize];
            std::snprintf(
                slotText, sizeof slotText, " [#%u %s fl%02X c%03X s%03X e%03X v%.2f w%.2f d%.2f p%.2f,%.2f,%.2f]",
                index, objName(zombie.puppet).c_str(), zombie.ragdollFlags, zombie.ragdollCountedMask,
                zombie.ragdollAsleepMask, zombie.ragdollEnabledMask, zombie.ragdollMaxLinear, zombie.ragdollMaxAngular,
                zombie.timeDead, zombie.position.x, zombie.position.y, zombie.position.z);
            line += slotText;

            if (ragdollBodiesToo) {
                std::string bodiesText = "   bodies";

                for (u32 k = 0; k < zombie.ragdollBodies && k < kRagdollBodiesListed; k++) {
                    char bodyText[kRagdollBodyTextSize];
                    std::snprintf(bodyText, sizeof bodyText, " %u:%.2f/%.2f%s", k, zombie.ragdollBodyLinear[k],
                                  zombie.ragdollBodyAngular[k], (zombie.ragdollAsleepMask >> k) & 1 ? "z" : "");
                    bodiesText += bodyText;
                }

                line += "\n" + bodiesText;
            }

            std::snprintf(slotText, sizeof slotText, "#%u:%X:%X:%X;", index, zombie.ragdollFlags,
                          zombie.ragdollCountedMask, zombie.ragdollAsleepMask);
            key += slotText;

            if (zombie.ragdollAsleepMask == zombie.ragdollCountedMask) ++sleeping;
        }

        key = Gear::format("%u/%u;", awake, cap) + key;
        static std::string lastSlots;

        if (frame % u32(std::max(1, every)) == 0 || key != lastSlots)
            std::printf("%6u %7.3f slots awake %u/%u asleep-ragdolls %u%s\n", frame, frame * dt, awake, cap, sleeping,
                        line.c_str());

        lastSlots = key;
    }

    if (rows && corpseAttachments && frame % u32(std::max(1, every)) == 0) {
        for (const ZombieState& corpse : player.corpses()) {
            if (!corpse.hanging && !corpse.stuckBolts) continue;

            std::printf("%6u %7.3f attachments %s bolts %d live %d rendered %d loot %d hanging %d rope %d\n", frame,
                        frame * dt, objName(corpse.puppet).c_str(), corpse.stuckBolts, corpse.liveBolts,
                        corpse.visibleBolts, corpse.boltLootCount, corpse.hanging, corpse.ropeVisible);
        }
    }

    if (rows && corpseBehaviours && frame % u32(std::max(1, every)) == 0) {
        for (const ZombieState& corpse : player.corpses())
            std::printf("%6u %7.3f corpse-beh %s beh [%s] brain %#X\n", frame, frame * dt,
                        objName(corpse.puppet).c_str(), corpse.behaviours, u32(corpse.brainState));
    }

    if (rows && corpseRain && frame % u32(std::max(1, every)) == 0) {
        for (const ZombieState& corpse : player.corpses())
            std::printf("%6u %7.3f corpse-rain %s channel %d exposed %d fx %d\n", frame, frame * dt,
                        objName(corpse.puppet).c_str(), corpse.rainChannel, corpse.rainVisible ? 1 : 0,
                        corpse.rainFxCount);
    }

    // The logs of the game's applications and of the players' states, each with its own file (Headless*Logs.cpp)
    inventoryCheck(frame);
    drcCheck(frame);
    scoreCheck(frame);
    macroMapCheck(frame);
    cctvCheck(frame);
    workbenchCheck(frame);
    mouseCheck(frame);
    displaysCheck(frame);
    firePlayersCheck(frame);

    if (!omniscientFilter.empty()) {
        for (const ZombieState& zombie : player.zombies()) {
            if (!zombie.actor || omniscientDone.count(zombie.spawner)) continue;
            if (objName(zombie.spawner).find(omniscientFilter) == std::string::npos) continue;

            if (player.zombieOmniscient(zombie.spawner)) {
                omniscientDone.insert(zombie.spawner);
                std::printf("%6u %7.3f zombie %s omniscient\n", frame, frame * dt, objName(zombie.spawner).c_str());
            }
        }
    }

    if (!matSwitches.empty() && frame > u32(std::lround(matSwitches[0].start / dt))) {
        f32 channel[kMatAnimChannelCount];
        if (player.matAnimChannelGet(channel))
            std::printf("%6u %7.3f matanim clock %.4f threshold %.4f opacity %.4f\n", frame, frame * dt, channel[0],
                        channel[1], channel[2]);
    }

    if (shakeLog) {
        const PlayerState shaken = player.state();
        const i32 now[kShakeFieldCount] = {shaken.shakeCount, shaken.shakeAction, shaken.cameraKitAction};

        if (now[0] != shakeLast[0] || now[1] != shakeLast[1] || now[2] != shakeLast[2])
            std::printf("%6u %7.3f shakes %d first action %d camera kit action %d\n", frame, frame * dt, now[0], now[1],
                        now[2]);

        for (int i = 0; i < kShakeFieldCount; i++) shakeLast[i] = now[i];

        // The hit marks and the vomit screen, when one of them changes (the time in whole
        // tenths of a second)
        const i32 feedback[kHitFeedbackFieldCount] = {shaken.hitMarks, shaken.hitCopies, shaken.vomiting ? 1 : 0,
                                                      i32(std::lround(shaken.vomitTime * kTenthsPerSecond))};

        if (feedback[0] != hitFeedbackLast[0] || feedback[1] != hitFeedbackLast[1] ||
            feedback[2] != hitFeedbackLast[2] || (feedback[3] > 0) != (hitFeedbackLast[3] > 0))
            std::printf("%6u %7.3f hit marks %d copies %d vomit %d time %.1f\n", frame, frame * dt, feedback[0],
                        feedback[1], feedback[2], shaken.vomitTime);

        for (int i = 0; i < kHitFeedbackFieldCount; i++) hitFeedbackLast[i] = feedback[i];
    }

    if (minimapLag) minimapLagCheck(frame);

    if (melee) pafsCheck(frame);
    if (!probes.empty()) probesCheck(frame);

    if (gore) {
        goreCheck(frame);
        projectionsCheck(frame);
    }

    if (boneReads && rows && frame % u32(std::max(1, every)) == 0) {
        const LyN::Skeleton::ReadStats stats = LyN::Skeleton::readStats();
        std::printf("%6u %7.3f bone reads %llu older %llu\n", frame, frame * dt, (unsigned long long)stats.reads,
                    (unsigned long long)stats.older);
    }

    soundFrameLogs(frame, rows);

    if (renderParamsLog) {
        // The render parameters' view 0 (K3D/RenderParamsManager.h): a line for each group whose
        // block or fade changed
        const LyN::K3D::RenderParamsManager::View& renderView = player.renderParams();

        for (u32 group = 0; group < LyN::K3D::RenderParamsManager::kGroups; ++group) {
            const LyN::K3D::RenderParamsManager::Fade& fade = renderView.fades[group];
            const LyN::K3D::RenderParamsManager::Fade& lastFade = lastRenderParams.fades[group];

            if (fade.to == lastFade.to && fade.from == lastFade.from && fade.start == lastFade.start &&
                fade.duration == lastFade.duration)
                continue;

            if (!fade.to && !fade.from) continue;  // (the defaults to themselves: nothing shows)

            auto nameOfKey = [&](u32 key) {
                if (key == LyN::K3D::RenderParamsManager::kCompositeKey) return std::string("volumes' composite");
                return key ? library.nameOf(key) : std::string("defaults");
            };

            std::printf("%6u %7.3f render params group %#x %s -> %s over %.2f s (priority %u)\n", frame, frame * dt,
                        1u << group, nameOfKey(fade.from).c_str(), nameOfKey(fade.to).c_str(), fade.duration,
                        renderView.priority[group]);

            // The border's group (0x20000000, the cinematics' bars): what its block draws
            // (settings +0x748..+0x750, wor::RenderSettings::border)
            const LyN::K3D::RenderParamsManager::Block* block = renderView.source[group];

            if ((1u << group) == kBorderGroup && block && block->settings) {
                const LyN::World::RenderSettings::Border& border = block->settings->border;
                std::printf("%6u %7.3f render params border %s: switch %u size %.2f colour %08X\n", frame, frame * dt,
                            nameOfKey(block->key).c_str(), border.enabled, border.size, border.color);
            }
        }

        // --render-params-blend: the blend factor of the chosen groups at this frame (0x6A6940's
        // t * lerp(from strength, to strength, t), the snapshot's and the world blocks' strengths 1, the
        // composite's its coverage): how far the group has gone from what it showed at its switch
        for (u32 group = 0; group < LyN::K3D::RenderParamsManager::kGroups; ++group) {
            if (!(renderParamsBlend & (1u << group))) continue;

            const LyN::K3D::RenderParamsManager::Fade& fade = renderView.fades[group];
            const bool composite = fade.to == LyN::K3D::RenderParamsManager::kCompositeKey;
            const f32 strength = composite ? renderView.composite.strength[group] : 1.0f;
            const f32 blend = LyN::K3D::RenderParamsManager::blendFactor(renderView.now, fade, strength);
            const f32 duration = fade.duration <= kMinimumFadeDuration ? kMinimumFadeDuration : fade.duration;
            const f32 t =
                fade.duration == 0.0f ? 1.0f : std::min(std::max((renderView.now - fade.start) / duration, 0.0f), 1.0f);

            // (the nested ternary stays: an if chain in a helper lambda compiled to other instructions)
            std::printf("%6u %7.3f render params blend group %#x %s t %.4f strength %.4f b %.4f (priority %u)\n", frame,
                        frame * dt, 1u << group,
                        composite ? "composite"
                        : fade.to ? library.nameOf(fade.to).c_str()
                                  : "defaults",
                        t, strength, blend, renderView.priority[group]);
        }

        // The objects' render-parameter volumes in the list (0x6ABBB0 takes one out when its object stops applying,
        // 0x747380 puts it back): a line when the count changes after the first frame within a level state's volumes
        // (a level's commit makes a new list, which isn't a change)
        const size_t volumes = player.activeRenderVolumes();
        const size_t volumeTotal = player.renderVolumes();
        if (lastRenderVolumes != size_t(-1) && volumeTotal == lastRenderVolumeTotal && volumes != lastRenderVolumes)
            std::printf("%6u %7.3f render params volumes %zu of %zu in the list\n", frame, frame * dt, volumes,
                        volumeTotal);

        lastRenderVolumes = volumes;
        lastRenderVolumeTotal = volumeTotal;
        lastRenderParams = renderView;
    }

    if (interact) {
        // A line whenever the prompt or the behaviours change
        const PlayerState playerState = player.state();
        const std::string now = std::string(playerState.prompt) + "|" + playerState.behaviours;

        if (now != lastInteract)
            std::printf("%6u %7.3f interact prompt \"%s\" beh [%s]\n", frame, frame * dt, playerState.prompt,
                        playerState.behaviours);

        lastInteract = now;
    }

    if (doors) doorsCheck(frame);
    if (commodes) commodesCheck(frame);
    if (loot) lootCheck(frame);
    if (!lootCallbacksFilter.empty()) lootCallbacksCheck(frame);
    if (gamerTag) gamerTagCheck(frame);
    if (pickups) pickupCheck(frame);
    if (ressLog) ressCheck(frame);
    if (soundWorld) fieldsCheck(frame);
    if (soundSources && soundWorld) sourcesCheck(frame);

    if (soundKeyed && sound) {
        // SLib's keyed propagation probes (one per object that has sounds following it) and the ones waiting on the
        // grace list for a sound; the door shake's slib::ai vt+0x150 makes one ahead (0x5CD200)
        const size_t keyedProbes = sound->keyedProbeCount();
        const size_t waitingProbes = sound->keyedGraceCount();

        if (keyedProbes != lastKeyedProbes || waitingProbes != lastKeyedWaiting)
            std::printf("%6u %7.3f sound keyed probes %zu, waiting %zu\n", frame, frame * dt, keyedProbes,
                        waitingProbes);

        lastKeyedProbes = keyedProbes;
        lastKeyedWaiting = waitingProbes;
    }

    if (soundVoices && rows && frame % u32(std::max(every, 1)) == 0) {
        // Every live SLib instance, whoever started it (a field's bed, a kit's player, the gamecode's SND_Play):
        // its sets, where it is (none: unpositioned), the switch owner, and each voice's level and cutoffs
        const auto live = sound->liveInstances();
        std::printf("%6u %7.3f sound voices: %zu instances\n", frame, frame * dt, live.size());

        for (const LyN::Sound::System::InstanceId id : live) {
            std::string where = "2D";
            if (const auto at = sound->positionOf(id)) where = Gear::format("%.1f,%.1f,%.1f", at->x, at->y, at->z);

            std::printf("%6u %7.3f   instance %u %s @ %s owner %llx\n", frame, frame * dt, id,
                        sound->describe(id).c_str(), where.c_str(), static_cast<unsigned long long>(sound->owner(id)));

            for (const auto& voiceInfo : sound->voices(id)) {
                std::printf("%6u %7.3f     voice %s: %s %d mB bus %u low-pass %u Hz high-pass %u Hz%s", frame,
                            frame * dt, library.nameOf(voiceInfo.setKey).c_str(),
                            library.nameOf(voiceInfo.waveKey).c_str(), voiceInfo.level, voiceInfo.bus,
                            voiceInfo.lowpass, voiceInfo.highpass, voiceInfo.snapshot ? " (snapshot)" : "");
                if (voiceInfo.snapshot) std::printf(" weight %.4f", voiceInfo.weight);
                std::printf("\n");

                // The bus's low-pass insert of a snapshot (0x5F52A0's last step): the set's cutoff moves toward the
                // insert's frequency by the snapshot's weight
                if (voiceInfo.busInsertHz)
                    std::printf("%6u %7.3f       bus low-pass insert %u Hz weight %.4f from %u Hz\n", frame, frame * dt,
                                voiceInfo.busInsertHz, voiceInfo.busInsertWeight, voiceInfo.preBusLowpass);

                // The propagation probe of a set that asked for one (0x5F5250): its cutoff, the filter insert's
                // mute, whether it is an object's keyed probe, the state and the last ray (listener to source)
                if (voiceInfo.probed)
                    std::printf("%6u %7.3f       probe cutoff %u Hz mute %d mB %s state %u ray %s "
                                "from %.2f,%.2f,%.2f to %.2f,%.2f,%.2f\n",
                                frame, frame * dt, voiceInfo.probeCutoff, voiceInfo.probeMute,
                                voiceInfo.keyed ? "keyed" : "own", voiceInfo.probeState,
                                voiceInfo.blocked ? "blocked" : "clear", voiceInfo.probeListener.x,
                                voiceInfo.probeListener.y, voiceInfo.probeListener.z, voiceInfo.probeSource.x,
                                voiceInfo.probeSource.y, voiceInfo.probeSource.z);
            }
        }
    }

    if (zombies) zombiesCheck(frame);
    survivorLookCheck(frame);
    survivorVisualsCheck(frame);

    if (surfaceLog && frame % u32(every) == 0) {
        i32 material = -1;
        f32 noise = -1.0f;
        player.surface(&material, &noise);
        std::printf("%6u %7.3f surface material %d noise %.4f\n", frame, frame * dt, material, noise);
    }

    armsCheck(frame);

    if (rows && frame % u32(every) == 0) {
        print(frame);

        if (waterLog) {
            // The water ray's state (docs/gameplay/water.md 3): in water, deep (+0x28D), the
            // depth and level, the material, the ripples held; then the behaviours
            auto waterLine = [&](const char* who, const WaterState& water, const char* behaviours) {
                std::printf("%6u %7.3f water %s in %d deep %d depth %.4f level %.4f mat %d ripple %d/%d beh %s\n",
                            frame, frame * dt, who, water.inWater ? 1 : 0, water.deep ? 1 : 0, water.depth, water.level,
                            water.material, water.ripple ? 1 : 0, water.deadRipple ? 1 : 0, behaviours);
            };

            const PlayerState playerState = player.state();
            waterLine("player", playerState.water, playerState.behaviours);

            // (the water on the lens while it's there: its clock)
            if (playerState.water.lens)
                std::printf("%6u %7.3f water player lens %.4f\n", frame, frame * dt, playerState.water.lensTime);

            if (zombies) {
                for (const ZombieState& zombie : player.zombies())
                    if (zombie.status >= 0 && zombieShown(zombie))
                        waterLine(objName(zombie.spawner).c_str(), zombie.water, zombie.behaviours);
            }
        }

        if (weatherLog) {
            const WeatherInfo weatherInfo = player.weather();
            std::printf("%6u %7.3f weather present %d target %d value %.4f covered %d rain-param %.4f "
                        "outside-param %.4f lists %d/%d cone %.4f inside %.4f cam %u/%d/%d/%X "
                        "alpha %.3f/%.3f lens %X\n",
                        frame, frame * dt, int(weatherInfo.present), weatherInfo.target, weatherInfo.value,
                        int(weatherInfo.covered), sound ? sound->gameParam(kRainGameParam) : 0.0f,
                        sound ? sound->gameParam(kOutsideGameParam) : 0.0f, weatherInfo.outsideObjects,
                        weatherInfo.insideObjects, weatherInfo.cone, weatherInfo.inside, weatherInfo.cameraRainSerial,
                        int(weatherInfo.cameraRainRendered), weatherInfo.cameraRainActiveLayers,
                        weatherInfo.cameraRainGroups, weatherInfo.coneLightAlpha, weatherInfo.coneHeavyAlpha,
                        weatherInfo.onLensEmitterMask);

            // Inspect the actual first-person draw layers, not only the manager's weather state.
            u32 armsWet = 0;
            u32 armsLayers = 0;
            u32 weaponWet = 0;
            u32 weaponLayers = 0;

            for (const LyN::K3D::VisualItem& item : player.visualItems()) {
                if (!(item.drawMask & kFirstPersonDrawMask)) continue;

                // The renderer draws a part's first registered instance (0x4EAAA0, Render/Metal/
                // visual_items.mm): a second one made for the same entry before the first was
                // registered is never drawn, so it isn't counted
                std::vector<u32> subsSeen;

                for (const LyN::K3D::MatAnimDraw& material : item.matAnims) {
                    if (std::find(subsSeen.begin(), subsSeen.end(), material.sub) != subsSeen.end()) continue;
                    subsSeen.push_back(material.sub);

                    for (const auto& layer : material.layers) {
                        const std::string name = library.nameOf(layer.mtaKey);
                        if (name.find("Rain") == std::string::npos) continue;

                        if (name.starts_with("VFX_Survivors_")) {
                            ++armsLayers;
                            armsWet += layer.active;
                        } else if (name.starts_with("VFX_Weapons_")) {
                            ++weaponLayers;
                            weaponWet += layer.active;
                        }
                    }
                }
            }

            std::printf("%6u %7.3f weather fps rain layers arms %u/%u weapon %u/%u\n", frame, frame * dt, armsWet,
                        armsLayers, weaponWet, weaponLayers);

            // (the active third-person puppet's FX items while one runs)
            if (weatherInfo.thirdFxRunning > 0)
                std::printf("%6u %7.3f weather third-person fx running %X kept %d/%d/%d\n", frame, frame * dt,
                            weatherInfo.thirdFxRunning, weatherInfo.thirdFxKept[0], weatherInfo.thirdFxKept[1],
                            weatherInfo.thirdFxKept[2]);

            // (the DRC cone's own line while its gate is on or it renders)
            if (weatherInfo.drcGate || weatherInfo.drcRendered)
                std::printf("%6u %7.3f weather drc gate %d rendered %d layers %d scale %.3f\n", frame, frame * dt,
                            int(weatherInfo.drcGate), int(weatherInfo.drcRendered), weatherInfo.drcActiveLayers,
                            weatherInfo.drcScale);

            if (zombies) {
                for (const ZombieState& zombie : player.zombies()) {
                    if (zombie.status >= 0 && zombieShown(zombie)) {
                        std::printf("%6u %7.3f zombie %s rain channel %d exposed %d fx %d\n", frame, frame * dt,
                                    objName(zombie.spawner).c_str(), zombie.rainChannel, zombie.rainVisible ? 1 : 0,
                                    zombie.rainFxCount);

                        // (its own line while it's under a water curtain or has the copies)
                        if (zombie.underWaterCurtain || zombie.curtainOn)
                            std::printf("%6u %7.3f zombie %s water curtain %d copies %d\n", frame, frame * dt,
                                        objName(zombie.spawner).c_str(), zombie.underWaterCurtain ? 1 : 0,
                                        zombie.curtainFxCount);
                    }
                }
            }
        }

        if (!particleFilter.empty()) {
            for (const auto& object : player.objects().all()) {
                const std::string name = library.nameOf(object->key());
                if (object->destroyed || name.find(particleFilter) == std::string::npos) continue;

                for (const auto& modifier : object->modifiers()) {
                    const auto* particleModifier = dynamic_cast<const LyN::Particles::Modifier*>(modifier.get());
                    if (!particleModifier || !particleModifier->system()) continue;

                    const LyN::Particles::ParticleSystem& system = *particleModifier->system();

                    for (const LyN::Particles::Emitter& emitter : system.emitters)
                        std::printf("%6u %7.3f particle %s parent %s apply %d render %d registered %d slot %u "
                                    "state %d live %zu spawned %u rate %.3f scale %.3f pos %.3f,%.3f,%.3f\n",
                                    frame, frame * dt, name.c_str(),
                                    object->father ? library.nameOf(object->father->key()).c_str() : "-",
                                    int((object->control & LyN::Objects::GameObject::kControlApply) != 0),
                                    int((object->control & LyN::Objects::GameObject::kControlRender) != 0),
                                    int(particleModifier->registered()), emitter.element.slot, emitter.state,
                                    emitter.particles.size(), emitter.spawned,
                                    emitter.def->nbPerSec * emitter.element.freqFactor, system.globalSize,
                                    system.position.x, system.position.y, system.position.z);
                }
            }
        }

        if (splashLog) {
            // Each shape sprite generator in the world: in the render's update list, and per
            // subsystem its ID, whether it's on, its rate and its last update's spawns per second
            for (const auto& object : player.objects().all()) {
                if (object->destroyed) continue;

                for (const auto& modifier : object->modifiers()) {
                    const auto* spriteModifier = dynamic_cast<const LyN::K3D::ShapeSpriteGenModifier*>(modifier.get());
                    if (!spriteModifier || !spriteModifier->generator()) continue;

                    std::string subs;
                    const auto& states = spriteModifier->generator()->states();

                    for (u32 i = 0; i < states.size(); i++)
                        subs += Gear::format(" %u:%u/%.4f/%d", spriteModifier->generator()->id(i),
                                             spriteModifier->generator()->on(i) ? 1u : 0u, states[i].rate,
                                             states[i].spawnedPerSecond);

                    std::printf("%6u %7.3f splashes gen %s registered %d%s\n", frame, frame * dt,
                                library.nameOf(object->key()).c_str(), int(spriteModifier->registered()), subs.c_str());
                }
            }

            const LyN::K3D::SpritePackManager& packs = player.objects().spritePacks();
            std::printf("%6u %7.3f splashes packs %u live %u groups %zu clock %.3f views %zu\n", frame, frame * dt,
                        packs.packCount(), packs.liveSpriteCount(), packs.groups().size(), packs.clock(),
                        LyN::K3D::generatorViews().size());
        }

        if (!skinPlacementFilter.empty()) {
            for (const LyN::K3D::VisualItem& item : player.visualItems()) {
                const std::string name = library.nameOf(item.objectKey);
                if (name.find(skinPlacementFilter) == std::string::npos || item.palette.empty()) continue;

                std::printf("%6u %7.3f skin placement %s at %.4f,%.4f,%.4f\n", frame, frame * dt, name.c_str(),
                            item.skinTransform.at(0, 3), item.skinTransform.at(1, 3), item.skinTransform.at(2, 3));
            }
        }

        if (navActors) Host::Tools::navigationListing(player.navigation(), frame, dt);

        if (!faunaFilter.empty()) {
            for (const auto& object : player.objects().all()) {
                if (object->destroyed) continue;
                const std::string name = library.nameOf(object->key());

                // (a copy, the shot animal's corpse, keeps the original's key: its name matches too)
                bool matches = false;  // the filter holds names separated by commas
                for (size_t from = 0, comma = 0; comma != std::string::npos; from = comma + 1) {
                    comma = faunaFilter.find(',', from);
                    const std::string part =
                        faunaFilter.substr(from, comma == std::string::npos ? comma : comma - from);
                    matches |= part == "copies" ? object->duplicated : name.find(part) != std::string::npos;
                }

                if (!matches) continue;

                const auto* kit =
                    dynamic_cast<const LyN::Actions::Modifier*>(object->modifier(LyN::Actions::kComponent, 0));
                if (!kit) continue;

                const auto* node = dynamic_cast<const LyN::Actions::NodeAction*>(kit->currentNode);

                // "copies": the animals' corpses (the death actions 0x32 to 0x35 playing on a copy)
                if (faunaFilter == "copies" &&
                    !(node && node->number >= kFaunaDeathActionFirst && node->number <= kFaunaDeathActionLast))
                    continue;

                const Gear::Vec3 position = object->posGet();
                const auto* sounds = kit->signals().list(kFaunaSoundSignalList);
                Gear::Vec3 body = position;  // the body bone's world position, 0xDED10611 (GPE_Raven::die)

                if (auto* skeleton =
                        dynamic_cast<LyN::Skeleton::Modifier*>(object->modifier(LyN::Skeleton::kComponent, 0));
                    skeleton && skeleton->skeleton().find(kRavenBodyBone) != -1) {
                    const Gear::Mat4 world = object->matrix * skeleton->boneDrawn(kRavenBodyBone);
                    body = {world.at(0, 3), world.at(1, 3), world.at(2, 3)};
                }

                std::printf("%6u %7.3f fauna %s %08X copy %d applied %d rendered %d action %d signals %zu "
                            "at %.3f,%.3f,%.3f body %.3f,%.3f,%.3f\n",
                            frame, frame * dt, name.c_str(), object->key(), int(object->duplicated),
                            int((object->control & LyN::Objects::GameObject::kControlApplied) != 0),
                            int((object->control & LyN::Objects::GameObject::kControlRendered) != 0),
                            node && node->number != kNoNodeAction ? int(node->number) : -1,
                            sounds ? sounds->size() : size_t(0), position.x, position.y, position.z, body.x, body.y,
                            body.z);
            }
        }

        if (!objectStateFilter.empty()) {
            for (const auto& object : player.objects().all()) {
                if (object->destroyed) continue;
                const std::string name = library.nameOf(object->key());
                bool listed = false;

                for (size_t from = 0, to; from <= objectStateFilter.size() && !listed; from = to + 1) {
                    to = objectStateFilter.find(',', from);
                    if (to == std::string::npos) to = objectStateFilter.size();
                    listed = name.find(objectStateFilter.substr(from, to - from)) != std::string::npos;
                }

                if (!listed) continue;

                const Gear::Vec3 position = object->posGet();
                std::printf("%6u %7.3f object-state %s copy %d applied %d rendered %d at %.4f,%.4f,%.4f\n", frame,
                            frame * dt, name.c_str(), int(object->duplicated),
                            int((object->control & LyN::Objects::GameObject::kControlApplied) != 0),
                            int((object->control & LyN::Objects::GameObject::kControlRendered) != 0), position.x,
                            position.y, position.z);

                // (the hierarchy the object hangs in: a lift's rider, 0x62F1D0; a separate row, so the
                // rows above keep their form)
                if (object->father)
                    std::printf("%6u %7.3f object-father %s father %s local %.4f,%.4f,%.4f\n", frame, frame * dt,
                                name.c_str(), library.nameOf(object->father->key()).c_str(),
                                object->hierarchyLocal.at(0, 3), object->hierarchyLocal.at(1, 3),
                                object->hierarchyLocal.at(2, 3));

                if (objectMatrix) {
                    const Gear::Vec3 xAxis = object->xAxisGet();
                    const Gear::Vec3 sight = object->sightGet();
                    const Gear::Vec3 up = object->bankingGet();

                    std::printf("%6u %7.3f object-matrix %s x %.5f,%.5f,%.5f sight %.5f,%.5f,%.5f up %.5f,%.5f,%.5f\n",
                                frame, frame * dt, name.c_str(), xAxis.x, xAxis.y, xAxis.z, sight.x, sight.y, sight.z,
                                up.x, up.y, up.z);
                }

                if (objectActivity) {
                    // 0x602FE0: active whatever its sectors with control bit 0x40000 (the file's 0x20000; a zombie's
                    // death clears it, 0x10095D50), else in sector 0 / none, or one of its sectors raised (+0x244)
                    std::string where;

                    for (u8 i = 0; i < object->sectors.count; i++)
                        where += Gear::format("%s%u%s", i ? " " : "", object->sectors.sector[i],
                                              player.objects().sectorInactive(object->sectors.sector[i]) ? "-" : "+");

                    std::printf("%6u %7.3f object-activity %s keep-active %d inactive %d sectors [%s]\n", frame,
                                frame * dt, name.c_str(), int((object->control & kControlKeepActive) != 0),
                                int((object->flags & kFlagInactive) != 0), where.c_str());
                }

                if (objectDyn) {
                    const auto* dynamics =
                        dynamic_cast<LyN::Dynamics::Modifier*>(object->modifier(LyN::Dynamics::kComponent, 0));
                    std::printf("%6u %7.3f object-dyn %s flags %#x\n", frame, frame * dt, name.c_str(),
                                dynamics ? dynamics->dyn.flags() : 0u);
                }

                if (objectTransform) {
                    f32 lengths[3];

                    for (int axis = 0; axis < 3; ++axis) {
                        const Gear::Vec3 column{object->matrix.at(0, axis), object->matrix.at(1, axis),
                                                object->matrix.at(2, axis)};
                        lengths[axis] = Gear::length(column);
                    }

                    std::printf("%6u %7.3f object-transform %s lengths %.6f,%.6f,%.6f\n", frame, frame * dt,
                                name.c_str(), lengths[0], lengths[1], lengths[2]);
                }
            }
        }

        if (!placementFilter.empty()) {
            for (const LyN::K3D::ObjectPlacement& placement : player.placements())
                if (library.nameOf(placement.objectKey).find(placementFilter) != std::string::npos)
                    std::printf("%6u %7.3f placement %s (%08X) at %.4f,%.4f,%.4f sight %.5f,%.5f sectors %u\n", frame,
                                frame * dt, library.nameOf(placement.objectKey).c_str(), placement.objectKey,
                                placement.transform.at(0, 3), placement.transform.at(1, 3),
                                placement.transform.at(2, 3), placement.transform.at(0, 1),
                                placement.transform.at(1, 1), placement.sectors.count);
        }

        if (mountedRows) {
            for (const auto& object : player.objects().all()) {
                MountedWeaponState gun;
                if (object->destroyed || !player.mountedWeapon(object.get(), &gun)) continue;

                std::printf("%6u %7.3f mounted %08X apply %d ammo %d heat %.3f occupied %d fire %d callbacks %d/%d "
                            "type %u point %.3f,%.3f,%.3f sight %.3f,%.3f,%.3f range %.3f angles %.1f/%.1f\n",
                            frame, frame * dt, object->saveKeyGet(),
                            int((object->control & LyN::Objects::GameObject::kControlApplied) != 0), gun.ammunition,
                            gun.heat, gun.occupied, gun.canFire, gun.enterEnabled, gun.exitEnabled, gun.interactionType,
                            gun.point.x, gun.point.y, gun.point.z, gun.direction.x, gun.direction.y, gun.direction.z,
                            gun.range, gun.angle, gun.allowedAngle);

                for (const auto& modifier : object->modifiers()) {
                    const auto* visual = dynamic_cast<const LyN::K3D::VisualModifier*>(modifier.get());
                    if (!visual || !visual->itemShown()) continue;

                    const LyN::K3D::VisualItem item = visual->item();
                    const Gear::Mat4& matrix = item.skinned ? item.skinTransform : item.transform;
                    std::printf("%6u %7.3f mounted visual %08X skinned %d at %.3f,%.3f,%.3f\n", frame, frame * dt,
                                object->saveKeyGet(), item.skinned, matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3));
                }
            }
        }

        if (ladderRows) {
            for (const auto& object : player.objects().all()) {
                LadderState ladder;
                if (object->destroyed || !player.ladder(object.get(), &ladder)) continue;

                std::printf("%6u %7.3f ladder %08X type %d bottom %d top-reach %d\n", frame, frame * dt,
                            object->saveKeyGet(), ladder.type, ladder.bottomEnabled, ladder.topReach);
            }
        }

        if (c4Rows) {
            for (const auto& object : player.objects().all()) {
                C4State wall;
                if (object->destroyed || !player.c4(object.get(), &wall)) continue;

                u32 collision = 0;
                u32 visuals = 0;
                i32 rank = 0;

                for (const auto& modifier : object->modifiers()) {
                    if ((modifier->type() == kCollisionModifierType || modifier->type() == kMotionSetupModifierType) &&
                        modifier->applied())
                        ++collision;

                    if (modifier->type() == kVisualModifierType) {
                        if (modifier->rendered()) visuals |= 1u << rank;
                        ++rank;
                    }
                }

                std::printf("%6u %7.3f c4 %08X exploded %d available %d prompt %d timer %.3f charge %d collision %u "
                            "visuals %X\n",
                            frame, frame * dt, object->saveKeyGet(), wall.exploded, wall.available, wall.prompt,
                            wall.countdown, wall.charge != nullptr, collision, visuals);
            }
        }

        if (mineRows) {
            for (const auto& object : player.objects().all()) {
                auto* gameObject = object.get();
                MineState mineState;
                if (gameObject->destroyed || !player.mine(gameObject, &mineState)) continue;

                const auto position = gameObject->posGet();
                std::printf("%6u %7.3f mine %s (%08X) copy %d apply %d state %d safe %d pickup %d fuse %.3f "
                            "at %.4f,%.4f,%.4f\n",
                            frame, frame * dt, library.nameOf(gameObject->key()).c_str(), gameObject->key(),
                            gameObject->duplicated,
                            int((gameObject->control & LyN::Objects::GameObject::kControlApplied) != 0),
                            mineState.state, mineState.playerSafe, mineState.pickup, mineState.fuse, position.x,
                            position.y, position.z);

                if (pafRows)
                    std::printf("%6u %7.3f paf-records mine %08X copy %d records %u\n", frame, frame * dt,
                                gameObject->key(), gameObject->duplicated, mineState.pafRecords);
            }
        }

        if (destructibleRows) {
            // A generic destructible's health, machine and flags (docs/gameplay/throwables.md 10)
            for (const auto& object : player.objects().all()) {
                auto* gameObject = object.get();
                DestructibleState destructible;
                if (gameObject->destroyed || !player.destructible(gameObject, &destructible)) continue;

                const auto position = gameObject->posGet();
                std::printf(
                    "%6u %7.3f destructible %s (%08X) apply %d hp %.3f/%.1f st %d paf %d depleted %d destroyed %d "
                    "feedback %d first %d remove %d leak %.3f hit %.3f delay %.3f copies %d react %d "
                    "at %.4f,%.4f,%.4f\n",
                    frame, frame * dt, library.nameOf(gameObject->key()).c_str(), gameObject->key(),
                    int((gameObject->control & LyN::Objects::GameObject::kControlApplied) != 0), destructible.health,
                    destructible.totalHealth, destructible.state, destructible.paffed, destructible.depleted,
                    destructible.destroyed, destructible.feedback, destructible.firstHit,
                    destructible.removeAfterAction, destructible.leakTimer, destructible.hitTimer, destructible.delay,
                    destructible.copies, destructible.reactType, position.x, position.y, position.z);
            }
        }

        if (explosionRows) {
            // An Effect_Explosion's machine, wait, falling fire and zone (docs/gameplay/throwables.md 8)
            for (const auto& object : player.objects().all()) {
                auto* gameObject = object.get();
                ExplosionState explosion;
                if (gameObject->destroyed || !player.explosion(gameObject, &explosion)) continue;

                const auto position = gameObject->posGet();
                std::printf("%6u %7.3f explosion %s (%08X) st %d wt %d wait %.4f/%.4f falling %d %.4f,%.4f,%.4f "
                            "zone %.4f life %.3f copies %d at %.4f,%.4f,%.4f\n",
                            frame, frame * dt, library.nameOf(gameObject->key()).c_str(), gameObject->key(),
                            explosion.state, explosion.weaponType, explosion.waitElapsed, explosion.wait,
                            explosion.falling, explosion.fallingPosition.x, explosion.fallingPosition.y,
                            explosion.fallingPosition.z, explosion.zoneSize, explosion.life, explosion.copies,
                            position.x, position.y, position.z);
            }
        }

        motionAndZombieRows(frame);
    }
}

}  // namespace Host::Tools
