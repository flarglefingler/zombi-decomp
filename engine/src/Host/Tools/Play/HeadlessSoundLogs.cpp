// What ZOMBI --headless prints of the sound system, and the sound system's update after each frame, as members of
// HeadlessRun:
//   --fields        each sound field's layers (bind, area) as the update left them; each door's binds
//   --sound-sources the ambient sources that are active
//   --sound         the sounds the gamecode started, named once the system has started them
//   --sound-probe, --sound-watch, --sound-spans, --sound-buses, --sound-mix, --sound-mute, --sound-filters,
//   --sound-voices  the probe sounds and their filters, the live voices of a set, the spans of live instances, the bus
//                   levels, the mix of the groups, the muted-until-cutoff sets and the voices' filters
//   --breath, --music, --sound-wav  the breath and anxious lists, the music, and the audio kept for a WAV file
// soundFrameLogs also pulls the frame's audio from the mixer (discarded, or kept for --sound-wav), which streams and
// plays the voices so the instances end as they would on a device.
// Was: the old headlessMain's fieldsCheck, sourcesCheck and afterFrame's sound block (player.cpp).

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

namespace {

// The size of the text buffer that holds the tail of a started sound's line (its Material switch and two globals)
constexpr size_t kStartTailSize = 96;

// What the line of a started sound reads of the sound system: the switch group "Material" of the sound's owner (the
// kit's switch), and the globals 10, the fall's height, and 11, the speed, as the frame left them
constexpr u32 kMaterialSwitch = 4;
constexpr u32 kFallHeightGlobal = 10;
constexpr u32 kSpeedGlobal = 11;

// The groups (buses) whose level the --sound-buses and --sound-mix lines print, by the names of the lines
constexpr u32 kZombieBus = 16;
constexpr u32 kZombieEffectsBus = 17;
constexpr u32 kPlayerEffectsBus = 20;
constexpr u32 kVoiceBus = 36;
constexpr u32 kMusicBus = 12;
constexpr u32 kAmbienceBus = 1;
constexpr u32 kZombiesBus = 15;
constexpr u32 kGpeBus = 11;
constexpr u32 kWeaponsBus = 27;
constexpr u32 kPlayerCharacterBus = 19;
constexpr u32 kDialogueGroup = 35;

// How often (in frames) the probes' low-pass filters are printed
constexpr u32 kProbeFilterEvery = 15;

// The instance parameter a --sound-filters line prints as "p10", and the one a --breath line prints as "p5" [I]: named
// by the line they appear in, their meaning is not traced here
constexpr u32 kFilterInstanceParameter = 10;
constexpr u32 kBreathInstanceParameter = 5;

// How many frames a set that starts muted is followed by --sound-mute
constexpr u32 kMuteWatchFrames = 20;

// The sample range of the audio kept for a WAV file: a mixed sample (-1..1) as 16 bits
constexpr f32 kPcmScale = 32767.0f;

}  // namespace

// --fields: each field's layers as the frame's sound update left them; a line on a change
void HeadlessRun::fieldsCheck(u32 frame) {
    LyN::BigFile::Library& library = *library_;
    PlayerSession& player = *player_;
    std::unique_ptr<LyN::Sound::SoundWorld>& soundWorld = *soundWorld_;
    const f32& dt = dt_;

    // Each door's binds, as its first update found them (D+0x620 / +0x624), when it first is
    // in the doors list (the entity manager spawns the doors over the first frames)
    for (const DoorState& door : player.doors()) {
        if (std::find(bindsSaid.begin(), bindsSaid.end(), door.object) != bindsSaid.end()) continue;

        bindsSaid.push_back(door.object);
        std::printf("%6u %7.3f door bind %s L0 %s L1 %s\n", frame, frame * dt,
                    library.nameOf(LyN::Objects::GameObject::from(door.object)->key()).c_str(),
                    soundWorld->bindName(0, door.fieldBind[0]).c_str(),
                    soundWorld->bindName(1, door.fieldBind[1]).c_str());
    }

    // Each layer of each field: its bind (state 2) or its area (state 1), or none
    const std::vector<LyN::Sound::SoundWorld::LayerReport> now = soundWorld->report();
    lastFields.resize(now.size());
    for (size_t i = 0; i < now.size(); i++) {
        const LyN::Sound::SoundWorld::LayerReport& layer = now[i];
        std::string what;
        if (layer.state == 2) {
            what = Gear::format("bind %s %s|%s p %.4f open %.3f vol %d/%d", layer.bind.c_str(), layer.side0.c_str(),
                                layer.side1.c_str(), layer.progression, layer.open, layer.volume0, layer.volume1);
        } else if (layer.state == 1) {
            what = "area " + layer.area;
        } else {
            what = "none";
        }

        if (what == lastFields[i]) continue;

        std::printf("%6u %7.3f field %s L%u %s\n", frame, frame * dt, layer.field.c_str(), layer.layer, what.c_str());
        lastFields[i] = what;
    }
}

// --sound-sources: the ambient sources that are active, listed when the set changes
void HeadlessRun::sourcesCheck(u32 frame) {
    std::unique_ptr<LyN::Sound::SoundWorld>& soundWorld = *soundWorld_;
    const f32& dt = dt_;

    const std::vector<std::string> now = soundWorld->activeSources();
    if (now == lastSources) return;

    std::printf("%6u %7.3f ambient sources %zu\n", frame, frame * dt, now.size());
    for (const std::string& source : now) {
        std::printf("%6u %7.3f ambient source %s\n", frame, frame * dt, source.c_str());
    }

    lastSources = now;
}

// The sound system's update after the frame, with the logs of the sounds it started and of its voices.
// (Whole on purpose: the steps in order are the probe, the update, the sounds' names, --sound-watch, --sound-spans,
// the buses and the mix, the mixer's audio, the filters, --sound-mute and --breath. Moving the last two into
// functions of their own was tried: the compiled function changed in its register use and the float conversions
// moved, which the assembly comparison cannot show equal.)
void HeadlessRun::soundFrameLogs(u32 frame, bool rows) {
    LyN::BigFile::Library& library = *library_;
    PlayerSession& player = *player_;
    std::unique_ptr<LyN::Sound::System>& sound = *sound_;
    std::unique_ptr<LyN::Sound::SoundWorld>& soundWorld = *soundWorld_;
    const f32& dt = dt_;

    if (sound) {
        // The sounds the gamecode started this frame (with the Material switch of their kit
        // and the globals 10, the fall's height, and 11, the speed, as the frame left
        // them), then the sound system's update with the listener at the eye
        const std::vector<LyN::Sound::System::InstanceId> started = player.takeStartedSounds();

        // (a play of the game's is a deferred start, SA-035: the instance's sets are there once the update below has
        // started them, so the line names them after it; the switch value and the globals are taken now)
        for (LyN::Sound::System::InstanceId id : started) {
            if (soundStarts) {
                char tail[kStartTailSize];
                std::snprintf(tail, sizeof tail, " Material %u g10 %.4f g11 %.4f",
                              sound->switchValue(sound->owner(id), kMaterialSwitch),
                              sound->gameParam(kFallHeightGlobal), sound->gameParam(kSpeedGlobal));
                soundStartLines.emplace_back(id, tail);
            }
        }

        // The listener: at the camera's position, looking along its sight, up on Z
        const Gear::Mat4& camera = player.viewMatrix();
        const LyN::Sound::Listener listener{{camera.at(0, 3), camera.at(1, 3), camera.at(2, 3)},
                                            {camera.at(0, 1), camera.at(1, 1), camera.at(2, 1)},
                                            {0, 0, 1}};

        // --sound-probe: a positioned play of the probe's set every soundProbeEvery frames
        if (rows && soundProbeKey && (frame - 1) % soundProbeEvery == 0) {
            LyN::Sound::PlayParams probe;
            probe.positioned = true;
            probe.position = soundProbePosition;
            const auto id = sound->play(soundProbeKey, u32(LyN::Sound::SlibType::Set), probe);
            soundProbes.push_back(id);
            std::printf("%6u %7.3f sound probe %s at %.3f,%.3f,%.3f -> %u\n", frame, frame * dt, soundProbeSet.c_str(),
                        probe.position.x, probe.position.y, probe.position.z, id);
        }

        if (soundWorld) {
            soundWorld->update(dt, listener);  // (the fields and emitters, then the system)
        } else {
            sound->setListener(listener);
            sound->update(dt);
        }

        // (a play that waits for its start delay is named when it starts)
        for (auto startLine = soundStartLines.begin(); startLine != soundStartLines.end();) {
            if (sound->pending(startLine->first)) {
                ++startLine;
                continue;
            }

            // a deferred play whose sets the start refused is over with no name: no line, where the play of an
            // immediate start gave no instance
            const std::string what = sound->describe(startLine->first);
            if (!what.empty() || sound->playing(startLine->first)) {
                std::printf("%6u %7.3f sound %s%s\n", frame, frame * dt, what.c_str(), startLine->second.c_str());
            }

            startLine = soundStartLines.erase(startLine);
        }

        // --sound-watch: the live instances of a set, and each of their voices
        if (!soundWatch.empty() && rows && frame % u32(std::max(every, 1)) == 0) {
            const auto instances = sound->instances(library.keyByName(soundWatch));
            std::printf("%6u %7.3f sound watch %s live %zu\n", frame, frame * dt, soundWatch.c_str(), instances.size());
            for (auto id : instances) {
                for (const auto& voice : sound->voices(id)) {
                    if (!voice.snapshot) {
                        std::printf("%6u %7.3f sound watched voice %s: %s %d mB bus %u:%d user %d low-pass %u Hz\n",
                                    frame, frame * dt, soundWatch.c_str(), library.nameOf(voice.waveKey).c_str(),
                                    voice.level, voice.bus, sound->busLevel(voice.bus), voice.userVolume,
                                    voice.lowpass);
                    }
                }
            }
        }

        // --sound-spans: a line when the count of a set's live instances changes
        for (SoundSpan& span : soundSpans) {
            const size_t live = sound->instances(library.keyByName(span.set)).size();
            if (live != span.live) {
                std::printf("%6u %7.3f sound span %s live %zu -> %zu\n", frame, frame * dt, span.set.c_str(), span.live,
                            live);
            }

            span.live = live;
        }

        if (soundBuses && rows && frame % u32(std::max(every, 1)) == 0) {
            std::printf("%6u %7.3f sound buses zombie %d zombie-fx %d player-fx %d voice %d voices %zu streams %zu\n",
                        frame, frame * dt, sound->busLevel(kZombieBus), sound->busLevel(kZombieEffectsBus),
                        sound->busLevel(kPlayerEffectsBus), sound->busLevel(kVoiceBus), sound->voiceCount(),
                        sound->streamCount());
        }

        if (soundAux && rows && frame % u32(std::max(every, 1)) == 0) {
            // The aux slots' effects (the room's reverb on slot 0, the echo on slot 1: wet is the aux voice's linear
            // volume) and, for each live voice that sends to one, its sends (linear, before the voice's level)
            const auto aux = sound->auxState();
            std::printf("%6u %7.3f sound aux reverb %s wet %.4f decay %.2f s, echo %s wet %.4f\n", frame, frame * dt,
                        aux.reverbOn ? "on" : "off", double(aux.reverbWet), double(aux.reverbDecaySeconds),
                        aux.echoOn ? "on" : "off", double(aux.echoWet));

            for (const LyN::Sound::System::InstanceId id : sound->liveInstances()) {
                for (const auto& voiceInfo : sound->voices(id)) {
                    if (voiceInfo.snapshot || (voiceInfo.wetSend <= 0 && voiceInfo.echoSend <= 0)) continue;

                    std::printf("%6u %7.3f sound aux send %s bus %u %s reverb %.4f echo %.4f\n", frame, frame * dt,
                                library_->nameOf(voiceInfo.setKey).c_str(), voiceInfo.bus,
                                sound->positionOf(id) ? "3D" : "2D", double(voiceInfo.wetSend),
                                double(voiceInfo.echoSend));
                }
            }
        }

        if (soundMix && rows && frame % u32(std::max(every, 1)) == 0) {
            std::printf(
                "%6u %7.3f sound mix music %d ambience %d zombies %d gpe %d weapons %d pc %d dialogue-group %d\n",
                frame, frame * dt, sound->busLevel(kMusicBus), sound->busLevel(kAmbienceBus),
                sound->busLevel(kZombiesBus), sound->busLevel(kGpeBus), sound->busLevel(kWeaponsBus),
                sound->busLevel(kPlayerCharacterBus), sound->groupActive(kDialogueGroup) ? 1 : 0);
        }

        if (musicLog) musicCheck(frame, rows && frame % u32(std::max(every, 1)) == 0);

        // The frame's audio pulled from the mixer (discarded), which streams and plays the
        // voices, so the instances run their course and end as they would on a device
        mixBuffer.resize(size_t(mixFrames) * 2);
        sound->render(mixBuffer.data(), mixFrames);

        if (rows && soundProbeKey && frame % kProbeFilterEvery == 0) {
            for (auto id : soundProbes) {
                for (const auto& voice : sound->voices(id)) {
                    if (!voice.snapshot) {
                        std::printf("%6u %7.3f sound probe filter %u: low-pass %u Hz\n", frame, frame * dt, id,
                                    voice.lowpass);
                    }
                }
            }
        }

        if (!soundWav.empty()) {
            for (f32 sample : mixBuffer) soundPcm.push_back(i16(std::clamp(sample, -1.0f, 1.0f) * kPcmScale));
        }

        if (soundFilters) {
            for (LyN::Sound::System::InstanceId id : started) {
                for (const auto& voice : sound->voices(id)) {
                    if (!voice.snapshot) {
                        std::printf("%6u %7.3f sound filter %s: p10 %.0f, user low-pass %u Hz, low-pass %u Hz\n", frame,
                                    frame * dt, library.nameOf(voice.setKey).c_str(),
                                    sound->instanceParam(id, kFilterInstanceParameter), voice.userLowCut,
                                    voice.lowpass);
                    }
                }
            }
        }

        if (soundMute) {
            // A set whose filter insert asks for propagation starts muted (-10000 mB) until its probe has a cutoff
            for (LyN::Sound::System::InstanceId id : started) {
                for (const auto& voice : sound->voices(id)) {
                    const auto soundSet = voice.snapshot ? nullptr : sound->set(voice.setKey);
                    const LyN::Sound::Insert* filter =
                        soundSet ? soundSet->insert(LyN::Sound::Insert::kFilter) : nullptr;

                    if (filter && (filter->insertFlag & LyN::Sound::Insert::kFilterPropagation)) {
                        muteWatch.emplace_back(id, frame);
                        break;
                    }
                }
            }

            // Each watched instance's voices, until it has been followed long enough or has no voice left
            for (auto watch = muteWatch.begin(); watch != muteWatch.end();) {
                const auto voices = sound->voices(watch->first);
                if (frame - watch->second >= kMuteWatchFrames || voices.empty()) {
                    watch = muteWatch.erase(watch);
                    continue;
                }

                for (const auto& voice : voices) {
                    if (!voice.snapshot) {
                        std::printf("%6u %7.3f sound mute %s: age %u, level %d mB, low-pass %u Hz\n", frame, frame * dt,
                                    library.nameOf(voice.setKey).c_str(), frame - watch->second, int(voice.level),
                                    voice.lowpass);
                    }
                }

                ++watch;
            }
        }

        if (breath) {
            // The breath list after the frame and the sound system's update: a line when its
            // item or instance changes, or the instance ends (an ended one's set is the one
            // seen while it played)
            const PlayerState playerState = player.state();
            const auto breathId = LyN::Sound::System::InstanceId(playerState.breathInstance);
            const bool breathOn = breathId && sound->playing(breathId);

            if (breathId != LyN::Sound::System::InstanceId(breathInstance)) {
                breathSet = breathOn ? sound->describe(breathId) : "-";
            }

            if (playerState.breathItem != breathItem || playerState.breathInstance != breathInstance ||
                breathOn != breathPlaying) {
                std::printf("%6u %7.3f breath item %d playing %d p5 %.4f %s\n", frame, frame * dt,
                            playerState.breathItem, breathOn ? 1 : 0,
                            sound->instanceParam(breathId, kBreathInstanceParameter), breathSet.c_str());
            }

            breathItem = playerState.breathItem;
            breathInstance = playerState.breathInstance;
            breathPlaying = breathOn;

            // The anxious voice's list the same way
            const auto anxiousId = LyN::Sound::System::InstanceId(playerState.anxiousInstance);
            const bool anxiousOn = anxiousId && sound->playing(anxiousId);
            if (anxiousId != LyN::Sound::System::InstanceId(anxiousInstance)) {
                anxiousSet = anxiousOn ? sound->describe(anxiousId) : "-";
            }

            if (playerState.anxiousItem != anxiousItem || playerState.anxiousInstance != anxiousInstance ||
                anxiousOn != anxiousPlaying) {
                std::printf("%6u %7.3f anxious item %d playing %d %s\n", frame, frame * dt, playerState.anxiousItem,
                            anxiousOn ? 1 : 0, anxiousSet.c_str());
            }

            anxiousItem = playerState.anxiousItem;
            anxiousInstance = playerState.anxiousInstance;
            anxiousPlaying = anxiousOn;
        }
    }
}

}  // namespace Host::Tools
