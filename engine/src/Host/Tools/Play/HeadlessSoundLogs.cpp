// What --fields, --sound-sources, --sound, --sound-keyed and --sound-voices (with the probes, spans, buses, mix, mute, filters,
// breath and --music) print of the sound system, and the frame's sound update.
// Was: the old headlessMain's fieldsCheck, sourcesCheck and afterFrame's sound block.

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

// --fields: each field's layers as the frame's sound update left them; a line on a change
void HeadlessRun::fieldsCheck(u32 f) {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    std::unique_ptr<LyN::Sound::SoundWorld>& soundWorld = *soundWorld_;
    const f32& dt = dt_;

    // Each door's binds, as its first update found them (D+0x620 / +0x624), when it first is
    // in the doors list (the entity manager spawns the doors over the first frames)
    for (const DoorState& d : player.doors()) {
        if (std::find(bindsSaid.begin(), bindsSaid.end(), d.object) != bindsSaid.end()) continue;
        bindsSaid.push_back(d.object);
        std::printf("%6u %7.3f door bind %s L0 %s L1 %s\n", f, f * dt,
                    lib.nameOf(LyN::Objects::GameObject::from(d.object)->key()).c_str(),
                    soundWorld->bindName(0, d.fieldBind[0]).c_str(), soundWorld->bindName(1, d.fieldBind[1]).c_str());
    }

    const std::vector<LyN::Sound::SoundWorld::LayerReport> now = soundWorld->report();
    lastFields.resize(now.size());
    for (size_t i = 0; i < now.size(); i++) {
        const LyN::Sound::SoundWorld::LayerReport& r = now[i];
        std::string what;
        if (r.state == 2)
            what = Gear::format("bind %s %s|%s p %.4f open %.3f vol %d/%d", r.bind.c_str(), r.side0.c_str(),
                                r.side1.c_str(), r.progression, r.open, r.volume0, r.volume1);
        else if (r.state == 1)
            what = "area " + r.area;
        else
            what = "none";
        if (what == lastFields[i]) continue;
        std::printf("%6u %7.3f field %s L%u %s\n", f, f * dt, r.field.c_str(), r.layer, what.c_str());
        lastFields[i] = what;
    }
}

void HeadlessRun::sourcesCheck(u32 f) {
    std::unique_ptr<LyN::Sound::SoundWorld>& soundWorld = *soundWorld_;
    const f32& dt = dt_;

    const std::vector<std::string> now = soundWorld->activeSources();
    if (now == lastSources) return;
    std::printf("%6u %7.3f ambient sources %zu\n", f, f * dt, now.size());
    for (const std::string& s : now) std::printf("%6u %7.3f ambient source %s\n", f, f * dt, s.c_str());
    lastSources = now;
}

// The sound system's update after the frame, with the logs of the sounds it started and of its voices
void HeadlessRun::soundFrameLogs(u32 frame, bool rows) {
    LyN::BigFile::Library& lib = *library_;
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
        for (LyN::Sound::System::InstanceId id : started)
            if (soundStarts) {
                char tail[96];
                std::snprintf(tail, sizeof tail, " Material %u g10 %.4f g11 %.4f",
                              sound->switchValue(sound->owner(id), 4), sound->gameParam(10), sound->gameParam(11));
                soundStartLines.emplace_back(id, tail);
            }
        const Gear::Mat4& cam = player.viewMatrix();
        const LyN::Sound::Listener listener{
            {cam.at(0, 3), cam.at(1, 3), cam.at(2, 3)}, {cam.at(0, 1), cam.at(1, 1), cam.at(2, 1)}, {0, 0, 1}};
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
        for (auto it = soundStartLines.begin(); it != soundStartLines.end();) {
            if (sound->pending(it->first)) {
                ++it;
                continue;
            }

            // a deferred play whose sets the start refused is over with no name: no line, where the play of an
            // immediate start gave no instance
            const std::string what = sound->describe(it->first);
            if (!what.empty() || sound->playing(it->first))
                std::printf("%6u %7.3f sound %s%s\n", frame, frame * dt, what.c_str(), it->second.c_str());
            it = soundStartLines.erase(it);
        }

        if (!soundWatch.empty() && rows && frame % u32(std::max(every, 1)) == 0) {
            const auto instances = sound->instances(lib.keyByName(soundWatch));
            std::printf("%6u %7.3f sound watch %s live %zu\n", frame, frame * dt, soundWatch.c_str(), instances.size());
            for (auto id : instances)
                for (const auto& voice : sound->voices(id))
                    if (!voice.snapshot)
                        std::printf("%6u %7.3f sound watched voice %s: %s %d mB bus %u:%d user %d low-pass %u Hz\n",
                                    frame, frame * dt, soundWatch.c_str(), lib.nameOf(voice.waveKey).c_str(),
                                    voice.level, voice.bus, sound->busLevel(voice.bus), voice.userVolume,
                                    voice.lowpass);
        }

        for (SoundSpan& span : soundSpans) {
            const size_t live = sound->instances(lib.keyByName(span.set)).size();
            if (live != span.live)
                std::printf("%6u %7.3f sound span %s live %zu -> %zu\n", frame, frame * dt, span.set.c_str(), span.live,
                            live);
            span.live = live;
        }

        if (soundBuses && rows && frame % u32(std::max(every, 1)) == 0)
            std::printf("%6u %7.3f sound buses zombie %d zombie-fx %d player-fx %d voice %d voices %zu streams %zu\n",
                        frame, frame * dt, sound->busLevel(16), sound->busLevel(17), sound->busLevel(20),
                        sound->busLevel(36), sound->voiceCount(), sound->streamCount());
        if (soundMix && rows && frame % u32(std::max(every, 1)) == 0)
            std::printf(
                "%6u %7.3f sound mix music %d ambience %d zombies %d gpe %d weapons %d pc %d dialogue-group %d\n",
                frame, frame * dt, sound->busLevel(12), sound->busLevel(1), sound->busLevel(15), sound->busLevel(11),
                sound->busLevel(27), sound->busLevel(19), sound->groupActive(35) ? 1 : 0);
        if (musicLog) musicCheck(frame, rows && frame % u32(std::max(every, 1)) == 0);

        // The frame's audio pulled from the mixer (discarded), which streams and plays the
        // voices, so the instances run their course and end as they would on a device
        mixBuffer.resize(size_t(mixFrames) * 2);
        sound->render(mixBuffer.data(), mixFrames);
        if (rows && soundProbeKey && frame % 15 == 0)
            for (auto id : soundProbes)
                for (const auto& v : sound->voices(id))
                    if (!v.snapshot)
                        std::printf("%6u %7.3f sound probe filter %u: low-pass %u Hz\n", frame, frame * dt, id,
                                    v.lowpass);
        if (!soundWav.empty())
            for (f32 x : mixBuffer) soundPcm.push_back(i16(std::clamp(x, -1.0f, 1.0f) * 32767.0f));
        if (soundFilters)
            for (LyN::Sound::System::InstanceId id : started)
                for (const auto& v : sound->voices(id))
                    if (!v.snapshot)
                        std::printf("%6u %7.3f sound filter %s: p10 %.0f, user low-pass %u Hz, low-pass %u Hz\n", frame,
                                    frame * dt, lib.nameOf(v.setKey).c_str(), sound->instanceParam(id, 10),
                                    v.userLowCut, v.lowpass);

        if (soundMute) {
            // A set whose filter insert asks for propagation starts muted (-10000 mB) until its probe has a cutoff
            for (LyN::Sound::System::InstanceId id : started) {
                for (const auto& v : sound->voices(id)) {
                    const auto set = v.snapshot ? nullptr : sound->set(v.setKey);
                    const LyN::Sound::Insert* filter = set ? set->insert(LyN::Sound::Insert::kFilter) : nullptr;
                    if (filter && (filter->insertFlag & LyN::Sound::Insert::kFilterPropagation)) {
                        muteWatch.emplace_back(id, frame);
                        break;
                    }
                }
            }

            for (auto it = muteWatch.begin(); it != muteWatch.end();) {
                const auto voices = sound->voices(it->first);
                if (frame - it->second >= 20 || voices.empty()) {
                    it = muteWatch.erase(it);
                    continue;
                }

                for (const auto& v : voices)
                    if (!v.snapshot)
                        std::printf("%6u %7.3f sound mute %s: age %u, level %d mB, low-pass %u Hz\n", frame, frame * dt,
                                    lib.nameOf(v.setKey).c_str(), frame - it->second, int(v.level), v.lowpass);
                ++it;
            }
        }

        if (breath) {
            // The breath list after the frame and the sound system's update: a line when its
            // item or instance changes, or the instance ends (an ended one's set is the one
            // seen while it played)
            const PlayerState p = player.state();
            const auto id = LyN::Sound::System::InstanceId(p.breathInstance);
            const bool on = id && sound->playing(id);

            if (id != LyN::Sound::System::InstanceId(breathInstance)) breathSet = on ? sound->describe(id) : "-";
            if (p.breathItem != breathItem || p.breathInstance != breathInstance || on != breathPlaying)
                std::printf("%6u %7.3f breath item %d playing %d p5 %.4f %s\n", frame, frame * dt, p.breathItem,
                            on ? 1 : 0, sound->instanceParam(id, 5), breathSet.c_str());
            breathItem = p.breathItem;
            breathInstance = p.breathInstance;
            breathPlaying = on;
            const auto aid = LyN::Sound::System::InstanceId(p.anxiousInstance);
            const bool aon = aid && sound->playing(aid);
            if (aid != LyN::Sound::System::InstanceId(anxiousInstance)) anxiousSet = aon ? sound->describe(aid) : "-";
            if (p.anxiousItem != anxiousItem || p.anxiousInstance != anxiousInstance || aon != anxiousPlaying)
                std::printf("%6u %7.3f anxious item %d playing %d %s\n", frame, frame * dt, p.anxiousItem, aon ? 1 : 0,
                            anxiousSet.c_str());
            anxiousItem = p.anxiousItem;
            anxiousInstance = p.anxiousInstance;
            anxiousPlaying = aon;
        }
    }
}

}  // namespace Host::Tools
