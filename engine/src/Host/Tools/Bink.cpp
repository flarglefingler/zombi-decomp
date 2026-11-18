#include <cmath>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string_view>
#include <unordered_set>

#include "Gear/Logging/Fatal.h"
#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "AiNative/ClassRegistrator.h"
#include "EdgeAnimation/AnimationTrackList.h"
#include "Bink/BinkStream.h"
#include "BootEnvironment/boot_sequence.h"
#include "Events/EventModifier.h"
#include "Events/TrackList.h"
#include "Events/Tracks/Snapshot.h"
#include "Objects/GameObject.h"
#include "Objects/Object.h"
#include "Resource/ResourceContainer.h"
#include "RenderParams/RenderParamsModifier.h"
#include "Skeleton/SkeletonModifier.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "World/Objects.h"
#include "Gear/Logging/Trace.h"

namespace {

uint64_t frameHash(const LyN::Bink::Frame& frame) {
    uint64_t h = 14695981039346656037ull;
    auto bytes = [&h](const std::vector<u8>& plane) {
        for (u8 b : plane) {
            h ^= b;
            h *= 1099511628211ull;
        }
    };

    bytes(frame.y);
    bytes(frame.u);
    bytes(frame.v);
    bytes(frame.a);

    return h;
}

uint64_t check(const LyN::BigFile::Library& lib, std::string_view name, int frameNumber) {
    u32 key = lib.keyByName(name);
    if (!key) throw std::runtime_error("Bink clip not found: " + std::string(name));
    auto bytes = lib.read(key);
    if (!bytes) throw std::runtime_error("Bink clip unreadable: " + std::string(name));
    LyN::Bink::Stream video(std::move(*bytes));
    if (Gear::traceOn(Gear::Channel::Bink))
        std::cerr << name << " audio tracks " << video.audioTrackCount() << " first rate " << video.audioSampleRate()
                  << " channels " << video.audioChannels() << '\n';
    LyN::Bink::Frame frame;
    for (int i = 0; i <= frameNumber; ++i)
        if (!video.nextFrame(frame)) throw std::runtime_error("Bink clip ended before requested frame");
    const uint64_t hash = frameHash(frame);
    std::cout << name << " frame " << frameNumber << " " << frame.width << "x" << frame.height << " time " << std::fixed
              << std::setprecision(3) << frame.time << " fnv64 " << std::hex << std::setw(16) << std::setfill('0')
              << hash << std::dec << " audio_chunks " << video.takeAudio().size() << "\n";

    return hash;
}

void tracks(const LyN::BigFile::Library& lib, std::string_view name) {
    const u32 key = lib.keyByName(name);
    if (!key) throw std::runtime_error("TRE list not found: " + std::string(name));
    auto bytes = lib.read(key);
    if (!bytes) throw std::runtime_error("TRE list unreadable: " + std::string(name));
    const LyN::Resource::Resource resource(std::move(*bytes));
    const auto scriptTracks = LyN::Events::parseEventScriptTracks(resource);
    for (const auto& track : scriptTracks) {
        size_t bytecode = 0;
        for (const auto& cue : track.cues) bytecode += cue.words.size();
        std::cout << name << " track " << track.trackIndex << " script object " << track.objectIndex << " cues "
                  << track.cues.size() << " words " << bytecode << "\n";
    }

    const auto soundTracks = LyN::Events::parseEventSoundTracks(resource, lib);
    for (const auto& track : soundTracks) {
        std::cout << name << " track " << track.trackIndex << " sound object " << track.objectIndex << "\n";
        for (const auto& cue : track.cues)
            if (cue.resourceKey)
                std::cout << "  frame " << cue.frame << " type " << cue.slibType << " sound "
                          << lib.nameOf(cue.resourceKey) << "\n";
    }

    // The parameter tracks (types 7, 8, 9: a float, a colour, a vector set on a modifier of the
    // bound object, 0x83C3F0): their header words as serialized
    if (const auto timeline = LyN::Events::parseEventTimeline(resource))
        for (size_t i = 0; i < timeline->tracks.size(); ++i) {
            const LyN::Events::EventTrackRef& t = timeline->tracks[i];
            if (t.type < 7 || t.type > 9) continue;
            std::cout << name << " track " << i << " parameter type " << unsigned(t.type) << " object " << t.objectIndex
                      << std::hex << " flags " << t.flags << " channel " << t.channel << " modifier " << t.modifier
                      << " param1 " << t.param1 << " param2 " << t.param2 << std::dec << "\n";
        }
    const auto videoTracks = LyN::Events::parseEventVideoTracks(resource, lib);
    for (const auto& track : videoTracks) {
        std::cout << name << " track " << track.trackIndex << " video object " << track.objectIndex << " full "
                  << track.fullScreen << " target " << lib.nameOf(track.targetKey) << " mode " << track.videoTarget
                  << "\n";
        for (const auto& cue : track.cues)
            if (cue.clipKey) std::cout << "  frame " << cue.frame << " clip " << lib.nameOf(cue.clipKey) << "\n";
    }
}

void scriptCues(const LyN::BigFile::Library& lib, std::string_view name) {
    const u32 key = lib.keyByName(name);
    if (!key) throw std::runtime_error("TRE list not found: " + std::string(name));
    auto bytes = lib.read(key);
    if (!bytes) throw std::runtime_error("TRE list unreadable: " + std::string(name));
    const LyN::Resource::Resource resource(std::move(*bytes));
    for (const auto& track : LyN::Events::parseEventScriptTracks(resource)) {
        for (size_t i = 0; i < track.cues.size(); ++i) {
            const auto& cue = track.cues[i];
            if (cue.words.empty()) continue;
            std::cout << name << " track " << track.trackIndex << " cue " << i << " frame " << cue.frame;
            for (u32 word : cue.words)
                std::cout << ' ' << std::hex << std::setw(8) << std::setfill('0') << word << std::dec;
            std::cout << '\n';
        }
    }
}

void allScriptCues(const LyN::BigFile::Library& lib) {
    std::unordered_set<u32> seen;
    for (const auto& archive : lib.archives())
        for (const auto& entry : archive->entries())
            if (seen.insert(entry.key).second && entry.name.size() >= 4 &&
                entry.name.substr(entry.name.size() - 4) == ".tre")
                scriptCues(lib, entry.name);
}

void eventTypes(const LyN::BigFile::Library& lib, std::string_view name) {
    const u32 key = lib.keyByName(name);
    if (!key) throw std::runtime_error("TRE list not found: " + std::string(name));
    auto bytes = lib.read(key);
    if (!bytes) throw std::runtime_error("TRE list unreadable: " + std::string(name));
    const auto timeline = LyN::Events::parseEventTimeline(LyN::Resource::Resource(std::move(*bytes)));
    if (!timeline) throw std::runtime_error("TRE list has an unsupported serializer");
    std::map<unsigned, std::pair<u32, u32>> counts;
    for (const auto& track : timeline->tracks) {
        auto& c = counts[track.type];
        ++c.first;
        c.second += u32(track.cues.size());
    }

    for (const auto& [type, count] : counts)
        std::cout << name << " type " << type << " tracks " << count.first << " cues " << count.second << '\n';
}

void eventAudit(const LyN::BigFile::Library& lib, std::string_view name) {
    const u32 key = lib.keyByName(name);
    if (!key) throw std::runtime_error("TRE list not found: " + std::string(name));
    auto bytes = lib.read(key);
    if (!bytes) throw std::runtime_error("TRE list unreadable: " + std::string(name));
    const LyN::Resource::Resource resource(std::move(*bytes));
    const auto timeline = LyN::Events::parseEventTimeline(resource);
    if (!timeline) throw std::runtime_error("TRE list has an unsupported serializer");
    std::map<std::pair<unsigned, unsigned>, size_t> trackFlags, cueFlags;
    std::map<std::pair<unsigned, unsigned>, size_t> channelTypes;
    for (const auto& track : timeline->tracks) {
        ++trackFlags[{track.type, track.flags}];
        for (const auto& cue : track.cues) {
            ++cueFlags[{track.type, cue.flags}];
            if (track.type == 14 && cue.payloadSize == 48) {
                const auto data = resource.data();
                for (int channel = 0; channel < 3; ++channel)
                    ++channelTypes[{unsigned(channel), Gear::readU32(data.data() + cue.payload + channel * 16)}];
            }
        }
    }

    for (auto [item, count] : trackFlags)
        std::cout << "track type " << item.first << " flags " << std::hex << item.second << std::dec << " count "
                  << count << '\n';
    for (auto [item, count] : cueFlags)
        std::cout << "cue type " << item.first << " flags " << std::hex << item.second << std::dec << " count " << count
                  << '\n';
    for (auto [item, count] : channelTypes)
        std::cout << "rotation channel " << item.first << " type " << item.second << " count " << count << '\n';
}

void eventHex(const LyN::BigFile::Library& lib, std::string_view name, int typeFilter = -1) {
    const u32 key = lib.keyByName(name);
    if (!key) throw std::runtime_error("TRE list not found: " + std::string(name));
    auto bytes = lib.read(key);
    if (!bytes) throw std::runtime_error("TRE list unreadable: " + std::string(name));
    const LyN::Resource::Resource resource(std::move(*bytes));
    const auto timeline = LyN::Events::parseEventTimeline(resource);
    if (!timeline) throw std::runtime_error("TRE list has an unsupported serializer");
    const auto data = resource.data();
    for (size_t i = 0; i < timeline->tracks.size(); ++i) {
        const auto& track = timeline->tracks[i];
        if (typeFilter < 0 ? (track.type != 21 && track.type != 22) : (track.type != u8(typeFilter))) continue;
        auto print = [](std::span<const u8> bytes) {
            for (u8 b : bytes) std::cout << std::hex << std::setw(2) << std::setfill('0') << unsigned(b);
            std::cout << std::dec;
        };

        std::cout << name << " track " << i << " type " << unsigned(track.type) << " metadata ";
        print(data.subspan(track.metadata, track.metadataSize));
        std::cout << '\n';
        for (size_t j = 0; j < track.cues.size(); ++j) {
            std::cout << "  cue " << j << " frame " << track.cues[j].frame << " flags " << std::hex
                      << track.cues[j].flags << std::dec << " ";
            print(data.subspan(track.cues[j].payload, track.cues[j].payloadSize));
            std::cout << '\n';
        }
    }
}

// The full-screen worker's frames (0x6AF890) at a host clock: 1/60 s steps, one late update of
// half a second (frames skipped), then 1/60 s steps until the last frame's time ends the clip
// 0x842CB0 on synthetic keys (no shipped snapshot cue has m_snapFlags 0x10 or 0x20): two keyed
// cues and the terminal one, their sources scale 2 at the origin and scale 4 turned a quarter about
// Z at x = 10, ten frames apart. With 0x20 halfway the position, rotation and scale go half way
// (x 5, 45 degrees, scale 3); without it the second cue's flag 0x10 copies its scale (4), and a cue
// without 0x10 keeps the bound object's (1).
void snapshotCheck() {
    auto source = [](f32 scale, f32 quarterTurns, Gear::Vec3 position) {
        const f32 angle = quarterTurns * 1.5707964f;
        Gear::Mat4 m;
        m.at(0, 0) = std::cos(angle) * scale;
        m.at(1, 0) = std::sin(angle) * scale;
        m.at(0, 1) = -std::sin(angle) * scale;
        m.at(1, 1) = std::cos(angle) * scale;
        m.at(2, 2) = scale;
        m.at(0, 3) = position.x;
        m.at(1, 3) = position.y;
        m.at(2, 3) = position.z;

        return m;
    };

    const Gear::Mat4 sources[2] = {source(2, 0, {0, 0, 0}), source(4, 1, {10, 0, 0})};
    std::vector<LyN::Events::SnapshotCue> cues(3);
    cues[0] = {true, 0, 0x4 | 0x8 | 0x10 | 0x20, std::nullopt};
    cues[1] = {true, 10, 0x4 | 0x8 | 0x10, std::nullopt};
    cues[2] = {false, 20, 0, std::nullopt};
    const LyN::Events::SnapshotSource resolve = [&](size_t cue) -> std::optional<Gear::Mat4> {
        if (cue < 2) return sources[cue];
        return std::nullopt;
    };
    Gear::Mat4 target;
    target.at(0, 3) = 5;
    target.at(1, 3) = 5;
    target.at(2, 3) = 5;
    auto describe = [](const std::optional<LyN::Math::TrMatrix>& t, f32& scale, f32& degrees, Gear::Vec3& position) {
        if (!t) return false;
        const Gear::Mat4 m = LyN::Events::snapshotMatrix(*t);
        scale = std::sqrt(m.at(0, 0) * m.at(0, 0) + m.at(1, 0) * m.at(1, 0) + m.at(2, 0) * m.at(2, 0));
        degrees = std::atan2(m.at(1, 0), m.at(0, 0)) * 57.29578f;
        position = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};

        return true;
    };

    f32 halfScale = 0, halfAngle = 0, copyScale = 0, copyAngle = 0, keptScale = 0, keptAngle = 0;
    Gear::Vec3 halfAt, copyAt, keptAt;
    const bool half = describe(LyN::Events::snapshotTransform(cues, resolve, 0, target, 0.1f, 0.5f, true), halfScale,
                               halfAngle, halfAt);
    const bool copy = describe(LyN::Events::snapshotTransform(cues, resolve, 1, target, 0.1f, 0.0f, true), copyScale,
                               copyAngle, copyAt);

    cues[1].flags = 0x4 | 0x8;
    const bool kept = describe(LyN::Events::snapshotTransform(cues, resolve, 1, target, 0.1f, 0.0f, true), keptScale,
                               keptAngle, keptAt);
    std::cout << std::fixed << std::setprecision(4) << "snapshot between keys: position " << halfAt.x << ' ' << halfAt.y
              << ' ' << halfAt.z << ", angle " << halfAngle << ", scale " << halfScale << '\n'
              << "snapshot scale copied: position " << copyAt.x << ' ' << copyAt.y << ' ' << copyAt.z << ", angle "
              << copyAngle << ", scale " << copyScale << '\n'
              << "snapshot scale kept: angle " << keptAngle << ", scale " << keptScale << '\n';
    auto near = [](f32 a, f32 b) { return std::fabs(a - b) < 1e-3f; };
    if (!half || !near(halfAt.x, 5) || !near(halfAt.y, 0) || !near(halfAngle, 45) || !near(halfScale, 3) || !copy ||
        !near(copyAt.x, 10) || !near(copyAngle, 90) || !near(copyScale, 4) || !kept || !near(keptAngle, 90) ||
        !near(keptScale, 1))
        throw std::runtime_error("EVE snapshot check failed");
}

void workerCheck(const LyN::BigFile::Library& lib, std::string_view name) {
    const u32 key = lib.keyByName(name);
    if (!key) throw std::runtime_error("clip not found: " + std::string(name));
    LyN::Bink::Player player(lib, key, nullptr, 0x40);
    std::cout << name << " update 0 frame " << player.frameNumber() << " willLoop " << player.willLoop() << '\n';
    for (int update = 1; update <= 100000 && !player.finished(); ++update) {
        const bool changed = player.update(update == 30 ? 0.5 : 1.0 / 60.0);
        if (update <= 3 || (update >= 29 && update <= 31) || player.finished())
            std::cout << name << " update " << update << " frame " << player.frameNumber() << " changed " << changed
                      << " skipped " << player.skipped() << " time " << std::fixed << std::setprecision(4)
                      << player.time() << std::defaultfloat << (player.finished() ? " finished" : "") << '\n';
    }

    if (!player.finished()) throw std::runtime_error("clip did not finish");
}

void startupCheck(const LyN::BigFile::Library& lib) {
    LyN::BootEnvironment::BootSequence startup(lib);

    // 0xD920F0's entries by what they show
    auto name = [](size_t entry) {
        constexpr const char* names[] = {"", "Ubisoft", "SteelSeries", "LaunchImage", "Done"};
        return entry < std::size(names) ? names[entry] : "?";
    };

    auto last = startup.entry();
    std::cout << "startup " << name(last) << '\n';
    for (int frame = 0; frame < 3600 && !startup.done(); ++frame) {
        startup.update(1.0 / 60.0);
        if (startup.entry() != last) {
            last = startup.entry();
            std::cout << "startup " << name(last) << " at " << (frame + 1) << " frames";
            if (startup.imageKey()) std::cout << " texture " << std::hex << startup.imageKey() << std::dec;
            std::cout << '\n';
        }
    }

    if (!startup.done()) throw std::runtime_error("startup did not reach the handoff");
}

void eventPlaybackCheck(const LyN::BigFile::Library& lib, const std::filesystem::path& dataDir, std::string_view name,
                        bool positions = false) {
    const u32 key = lib.keyByName(std::string(name) + ".obj");
    if (!key) throw std::runtime_error("event object not found: " + std::string(name));
    LyN::AiNative::ClassRegistrator classes;
    LyN::World::Objects world(lib, classes);
    LyN::Sound::System sound(lib, dataDir, false);

    world.setEventSound(&sound);
    LyN::Objects::GameObject* object = world.load(key);
    if (!object) throw std::runtime_error("event object failed to load");
    auto* event = dynamic_cast<LyN::Events::EventModifier*>(object->modifier(LyN::Objects::kComponentEvents, 0));
    if (!event) throw std::runtime_error("event object has no EVE component");
    event->playAll();
    for (int frame = 0; frame < 60; ++frame) {
        event->advance(1.0f / 60.0f);
        sound.update(1.0f / 60.0f);

        // The frame's audio pulled (discarded): the sound tracks follow the playback position (SA-020)
        std::vector<f32> pcm(size_t(sound.outputRate() / 60) * 2);
        sound.render(pcm.data(), u32(pcm.size() / 2));
    }

    for (const auto& video : event->videoFrames())
        std::cout << name << " video " << lib.nameOf(video.textureKey) << " full " << video.fullScreen << " display "
                  << video.display << " frame " << (video.frame ? video.frame->time : -1.0) << " hash " << std::hex
                  << (video.frame ? frameHash(*video.frame) : 0) << std::dec << '\n';
    std::cout << name << " sound instances " << sound.instanceCount() << '\n';

    // Where each sound track's sounds play: at the track's object (0x839CD0 -> slib::ai vt+0x90),
    // the event's own for an unbound track
    if (positions) {
        const Gear::Vec3 at = object->posGet();
        std::cout << std::fixed << std::setprecision(2) << name << " object at " << at.x << " " << at.y << " " << at.z
                  << '\n';
        for (const LyN::Events::EventSoundTrack& track : event->component().sounds)
            for (const LyN::Events::EventSoundCue& cue : track.cues)
                for (LyN::Sound::System::InstanceId id : sound.instances(cue.resourceKey)) {
                    std::cout << name << " track " << track.trackIndex << " sound " << lib.nameOf(cue.resourceKey);
                    if (const auto p = sound.positionOf(id))
                        std::cout << " at " << p->x << " " << p->y << " " << p->z << '\n';
                    else
                        std::cout << " not positioned\n";
                }
        std::cout << std::defaultfloat;
    }
}

// Plays an event object from frame 0 at 60 Hz and prints its bound objects at each listed frame
// ("N" or "N,M,..." ascending).
void cinaPlaybackCheck(const LyN::BigFile::Library& lib, const std::filesystem::path& dataDir, std::string_view name,
                       std::string_view frameList, bool skeletons = false, bool sounds = false,
                       std::string_view paramsWorld = {}, int audioDelay = -1) {
    // audioDelay >= 0 (--event-sound-clock-check): the mixer is not pulled for that many frames, as when the audio device
    // starts late, and each listed frame reports the event's sound clock (SA-020: the tracks follow the sound's playback)
    std::vector<int> samples;
    for (size_t at = 0; at <= frameList.size();) {
        const size_t comma = std::min(frameList.find(',', at), frameList.size());
        samples.push_back(std::stoi(std::string(frameList.substr(at, comma - at))));
        at = comma + 1;
    }

    const u32 key = lib.keyByName(std::string(name) + ".obj");
    if (!key) throw std::runtime_error("event object not found: " + std::string(name));
    LyN::AiNative::ClassRegistrator classes;
    std::unique_ptr<LyN::Sound::System> sound;
    if (sounds) sound = std::make_unique<LyN::Sound::System>(lib, dataDir, false);
    LyN::World::Objects world(lib, classes);
    if (sound) world.setEventSound(sound.get());
    if (!paramsWorld.empty()) world.loadWorldModifiers(lib.keyByName(std::string(paramsWorld)), true, true);
    LyN::Objects::GameObject* object = world.load(key);
    if (!object) throw std::runtime_error("event object failed to load");
    auto* event = dynamic_cast<LyN::Events::EventModifier*>(object->modifier(LyN::Objects::kComponentEvents, 0));
    if (!event) throw std::runtime_error("event object has no EVE component");
    for (const auto& binding : event->component().bindings)
        if (binding.type == 1 && binding.key) world.load(binding.key);
    event->playAll();
    int frame = 0;
    for (const int frames : samples) {
        for (; frame < frames; ++frame) {
            event->advance(1.0f / 60.0f);
            if (sound) {
                sound->update(1.0f / 60.0f);

                // The frame's audio pulled from the mixer (discarded): the sound tracks follow the playback position (SA-020)
                std::vector<f32> pcm(size_t(sound->outputRate() / 60) * 2);
                if (audioDelay < 0 || frame >= audioDelay) sound->render(pcm.data(), u32(pcm.size() / 2));
            }
        }

        if (!paramsWorld.empty()) {
            std::unordered_set<u32> shown;
            for (size_t i = 0; i < event->component().timeline.tracks.size(); ++i) {
                auto* params = dynamic_cast<LyN::RenderParams::Modifier*>(event->linkedModifier(i));
                if (!params || !shown.insert(params->fileKey()).second) continue;
                const auto& post = params->settings().post;
                std::cout << name << " frame " << frames << " params " << lib.nameOf(params->fileKey()) << " applied "
                          << params->applied() << " vignette " << post.vignetteCenter << " dof " << post.dofBlurSpread
                          << " zoom " << post.zoomBlur[2] << '\n';
            }

            continue;
        }

        if (sound) std::cout << name << " frame " << frames << " sound instances " << sound->instanceCount() << '\n';
        if (sound && audioDelay >= 0) {
            // The sound track the others follow, its position, and where each track is, in seconds
            const auto& transport = event->transport();
            std::cout << name << " frame " << frames << " clock " << std::fixed << std::setprecision(3)
                      << transport.clock() << " sound track "
                      << (transport.soundTrack() ? int(*transport.soundTrack()) : -1) << " positions";
            for (size_t i = 0; i < transport.size(); ++i)
                if (transport.running(i) && !event->component().timeline.tracks[i].cues.empty())
                    std::cout << ' ' << i << '=' << transport.position(i);
            std::cout << '\n';
        }

        if (sounds && !skeletons) continue;
        for (const auto& binding : event->component().bindings) {
            LyN::Objects::GameObject* target = world.loadedObject(binding.key);
            if (!target) continue;
            const Gear::Mat4& m = target->matrix;
            std::cout << name << " frame " << frames << " " << lib.nameOf(binding.key) << " position " << std::fixed
                      << std::setprecision(4) << m.at(0, 3) << ' ' << m.at(1, 3) << ' ' << m.at(2, 3) << " axes "
                      << m.at(0, 0) << ' ' << m.at(1, 0) << ' ' << m.at(2, 0) << ' ' << m.at(0, 1) << ' ' << m.at(1, 1)
                      << ' ' << m.at(2, 1) << '\n';
            if (skeletons) {
                auto* skl = dynamic_cast<LyN::Skeleton::Modifier*>(target->modifier(LyN::Skeleton::kComponent, 0));
                if (!skl || skl->skeleton().bones().empty()) continue;
                const size_t sample = std::min<size_t>(10, skl->owners().size() - 1);
                const auto& owner = skl->owners()[sample];
                std::cout << "  skeleton " << lib.nameOf(binding.key) << " posed " << skl->posed() << " bone "
                          << std::hex << skl->skeleton().bones()[sample].hash << std::dec << " root " << owner.at(0, 3)
                          << ' ' << owner.at(1, 3) << ' ' << owner.at(2, 3) << " axes " << owner.at(0, 0) << ' '
                          << owner.at(1, 0) << ' ' << owner.at(2, 0) << '\n';
            }
        }
    }
}

// The root motion of the type-17 animation cues whose spec flags have bit 4 (0x841F30: the animation's magic box
// moves the bound object). The evacuation film's zombies are placed at the walk's start by a held position cue and
// walk to the spot their object was authored at: the object is sampled at frame 1 (authored), at `from` (the walk's
// start) and at `to` (the walk's end). A walker must have moved, and ended where it was authored.
void eventWalkCheck(const LyN::BigFile::Library& lib, std::string_view name, int from, int to) {
    const u32 key = lib.keyByName(std::string(name) + ".obj");
    if (!key) throw std::runtime_error("event object not found: " + std::string(name));
    LyN::AiNative::ClassRegistrator classes;
    LyN::World::Objects world(lib, classes);
    LyN::Objects::GameObject* object = world.load(key);

    if (!object) throw std::runtime_error("event object failed to load");
    auto* event = dynamic_cast<LyN::Events::EventModifier*>(object->modifier(LyN::Objects::kComponentEvents, 0));
    if (!event) throw std::runtime_error("event object has no EVE component");
    for (const auto& binding : event->component().bindings)
        if (binding.type == 1 && binding.key) world.load(binding.key);
    const auto& file = event->component();
    const auto data = file.trackList.data();
    std::map<u16, std::string> walkers;  // the bound ids whose type-17 tracks have a root-motion cue

    for (const auto& track : file.timeline.tracks) {
        if (track.type != 17) continue;
        for (const auto& cue : track.cues)
            if (!(cue.flags & 2) && cue.payloadSize == 17 && (Gear::readU16(data.data() + cue.payload) & 4) &&
                file.trackList.keyAt(cue.payload + 5, Gear::readU32(data.data() + cue.payload + 5)))
                walkers[track.objectIndex] = {};
    }

    for (const auto& binding : file.bindings)
        if (walkers.count(binding.id)) walkers[binding.id] = lib.nameOf(binding.key);
    auto where = [&](u16 id) {
        for (const auto& binding : file.bindings)
            if (binding.id == id)
                if (LyN::Objects::GameObject* target = world.loadedObject(binding.key)) return target->posGet();
        throw std::runtime_error("walker not loaded");
    };

    event->playAll();
    std::map<u16, Gear::Vec3> authored, start, end;
    int frame = 0;
    for (const auto& [mark, into] : {std::pair{1, &authored}, std::pair{from, &start}, std::pair{to, &end}}) {
        for (; frame < mark; ++frame) event->advance(1.0f / 60.0f);
        for (const auto& [id, walker] : walkers) (*into)[id] = where(id);
    }

    auto distance = [](const Gear::Vec3& a, const Gear::Vec3& b) {
        return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
    };

    size_t moved = 0;
    std::cout << std::fixed << std::setprecision(1);
    for (const auto& [id, walker] : walkers) {
        const f32 walked = distance(start[id], end[id]);
        const f32 off = distance(authored[id], end[id]);
        std::cout << name << " walker " << walker << " walked " << walked << " m, ends " << (off < 0.05f ? "on" : "off")
                  << " its authored spot\n";
        if (walked > 0.5f) ++moved;
        if (walked > 0.5f && off >= 0.05f)
            throw std::runtime_error(walker + " ends " + std::to_string(off) + " m from its authored spot");
    }

    if (moved < 10) throw std::runtime_error("only " + std::to_string(moved) + " of the walkers moved");
    std::cout << name << " walkers moved " << moved << " of " << walkers.size() << '\n';
}

void eventBindings(const LyN::BigFile::Library& lib, std::string_view name) {
    const u32 key = lib.keyByName(std::string(name) + ".eve");
    if (!key) throw std::runtime_error("event component not found: " + std::string(name));
    const auto event = LyN::Events::EventModifier::load(lib, key, 0);
    for (const auto& binding : event->component().bindings) {
        std::cout << "binding " << binding.id << " type " << binding.type << " " << lib.nameOf(binding.key);
        if (auto bytes = lib.read(binding.key)) {
            const LyN::Resource::Resource resource(std::move(*bytes));
            if (resource.tag() == "OBJ_") {
                const auto object = LyN::Objects::parse(resource);
                std::cout << " transformFlags " << std::hex << object.transform.flags << std::dec;
                const auto kits = object.components(LyN::Sound::kComponentSoundKit);
                std::cout << " soundKits " << kits.size();
                for (const auto* kit : kits) std::cout << ' ' << lib.nameOf(kit->key);
            }
        }

        std::cout << '\n';
    }

    for (size_t i = 0; i < event->component().timeline.tracks.size(); ++i) {
        const auto& track = event->component().timeline.tracks[i];
        if (track.type == 23 || track.type == 12 || track.type == 14 || track.type == 2 || track.type == 17 ||
            track.type == 7 || track.type == 22)
            std::cout << "track " << i << " type " << unsigned(track.type) << " object " << track.objectIndex
                      << " flags " << std::hex << track.flags << " modifier " << track.modifier << " param "
                      << track.param1 << std::dec << " cues " << track.cues.size() << '\n';
        if (track.type == 17) {
            const LyN::Resource::Resource& list = event->component().trackList;
            const auto data = list.data();
            for (size_t j = 0; j < track.cues.size(); ++j) {
                const auto& cue = track.cues[j];
                if (cue.payloadSize != 17) throw std::runtime_error("unexpected type-17 cue width");
                const size_t p = cue.payload;
                const u32 stored = Gear::readU32(data.data() + p + 5);
                const u32 animation = list.keyAt(p + 5, stored);

                std::cout << "  animation cue " << j << " frame " << cue.frame << " flags " << std::hex << cue.flags
                          << std::dec << " specFlags " << Gear::readU16(data.data() + p) << " blend "
                          << Gear::readU16(data.data() + p + 3) << " track " << lib.nameOf(animation) << " delay "
                          << Gear::readU16(data.data() + p + 9) << " start " << Gear::readU16(data.data() + p + 11)
                          << " frequency " << Gear::readF32(data.data() + p + 13);
                if (animation) {
                    auto bytes = lib.read(animation);
                    if (!bytes) throw std::runtime_error("type-17 animation resource absent");
                    const auto list =
                        LyN::EdgeAnimation::AnimationTrackList::load(LyN::Resource::Resource(std::move(*bytes)));
                    std::cout << " trlFlags " << std::hex << list.flags() << std::dec << " trlFrameDelay "
                              << list.frameDelay() << " trlDuration " << list.duration();
                    size_t signals = 0;
                    for (const auto& group : list.signalLists()) signals += group.signals.size();
                    std::cout << " signalLists " << list.signalLists().size() << " signals " << signals;
                }

                std::cout << '\n';
            }
        }
    }
}

void animationSignals(const LyN::BigFile::Library& lib, std::string_view name) {
    const u32 key = lib.keyByName(name);
    if (!key) throw std::runtime_error("track list not found: " + std::string(name));
    auto bytes = lib.read(key);
    if (!bytes) throw std::runtime_error("track list unreadable: " + std::string(name));
    const auto list = LyN::EdgeAnimation::AnimationTrackList::load(LyN::Resource::Resource(std::move(*bytes)));
    for (const auto& group : list.signalLists())
        for (const auto& signal : group.signals)
            std::cout << name << " list " << group.id << " time " << signal.time << " length " << signal.length
                      << " flags " << std::hex << signal.flags << std::dec << " type " << signal.type << " id "
                      << signal.id << " bank " << signal.soundBank << " item " << signal.soundId << " channel "
                      << signal.channel << '\n';
}

void audioAudit(const LyN::BigFile::Library& lib) {
    std::unordered_set<u32> seen;
    for (const auto& archive : lib.archives())
        for (const auto& entry : archive->entries()) {
            if (entry.name.size() < 4 || entry.name.substr(entry.name.size() - 4) != ".bik" ||
                !seen.insert(entry.key).second)
                continue;
            auto bytes = lib.read(entry.key);
            if (!bytes) throw std::runtime_error("Bink clip unreadable");
            const LyN::Bink::Stream stream(std::move(*bytes));
            std::cout << entry.name << " tracks " << stream.audioTrackCount() << " first " << stream.audioSampleRate()
                      << " Hz " << stream.audioChannels() << " channels\n";
        }
    if (seen.size() != 20) throw std::runtime_error("expected 20 Bink clips");
}

void transportCheck(const LyN::BigFile::Library& lib, std::string_view name) {
    const u32 key = lib.keyByName(name);
    if (!key) throw std::runtime_error("TRE list not found: " + std::string(name));
    auto bytes = lib.read(key);
    if (!bytes) throw std::runtime_error("TRE list unreadable: " + std::string(name));
    const LyN::Resource::Resource resource(std::move(*bytes));
    const auto timeline = LyN::Events::parseEventTimeline(resource);
    if (!timeline) throw std::runtime_error("TRE list has an unsupported serializer");
    LyN::Events::EventTransport transport(*timeline);
    transport.playAll();
    struct Observation {
        int first = -1, last = -1, stop = -1;
        u32 applications = 0;
    };

    std::vector<Observation> seen(timeline->tracks.size());
    for (int frame = 0; frame < 20000; ++frame) {
        transport.update(
            1.0f / 60.0f,
            [&](size_t track, size_t, f32) {
                auto& s = seen[track];
                if (s.first < 0) s.first = frame;
                s.last = frame;
                ++s.applications;
            },
            [&](size_t track) { seen[track].stop = frame; });
        bool active = false;
        for (size_t i = 0; i < transport.size(); ++i) active |= transport.running(i);
        if (!active) break;
        if (frame == 19999) throw std::runtime_error("TRE list did not finish in 20000 frames");
    }

    for (size_t i = 0; i < seen.size(); ++i)
        std::cout << name << " track " << i << " type " << unsigned(timeline->tracks[i].type) << " first "
                  << seen[i].first << " last " << seen[i].last << " stop " << seen[i].stop << " applications "
                  << seen[i].applications << '\n';
}

// The transport slaved to a sound clock that is not the frame time (SA-020, 0x770B90 / 0x770770 / 0x6FF170): the list's first
// sound track is given the playback position of a sound that loops every `loop` seconds, as the sound track's apply does with
// a looping wave (0x839CD0 -> 0x5CA3F0; its first 0.1 s skipped), and every other track follows it: at the loop's end it is walked back
// (a negative step of 0x791060), so each of its cues is applied again
void transportSoundCheck(const LyN::BigFile::Library& lib, std::string_view name, float loop) {
    const u32 key = lib.keyByName(name);
    if (!key) throw std::runtime_error("TRE list not found: " + std::string(name));
    auto bytes = lib.read(key);
    if (!bytes) throw std::runtime_error("TRE list unreadable: " + std::string(name));
    const LyN::Resource::Resource resource(std::move(*bytes));
    const auto timeline = LyN::Events::parseEventTimeline(resource);
    if (!timeline) throw std::runtime_error("TRE list has an unsupported serializer");
    LyN::Events::EventTransport transport(*timeline);
    transport.playAll();
    std::vector<u32> applications(timeline->tracks.size());
    int frame = 0;
    const float dt = 1.0f / 60.0f;

    for (; frame < 150; ++frame) {
        transport.update(
            dt,
            [&](size_t track, size_t, f32) {
                ++applications[track];
                if (timeline->tracks[track].type == 10)  // the sound track's apply: the playback position
                    transport.stateMutable(track).cueTime = 0.1f + std::fmod(float(frame + 1) * dt, loop);
            },
            [](size_t) {});
        if (frame == 29 || frame == 30 || frame == 31 || frame == 59 || frame == 60 || frame == 61 || frame == 149) {
            std::cout << name << " frame " << frame + 1 << " clock " << std::fixed << std::setprecision(3)
                      << transport.clock() << " sound track "
                      << (transport.soundTrack() ? int(*transport.soundTrack()) : -1) << " positions";
            for (size_t i = 0; i < transport.size() && i < 8; ++i)
                if (transport.running(i) && !timeline->tracks[i].cues.empty())
                    std::cout << ' ' << i << '=' << transport.position(i);
            std::cout << '\n';
        }
    }

    for (size_t i = 0; i < applications.size() && i < 8; ++i)
        std::cout << name << " track " << i << " type " << unsigned(timeline->tracks[i].type) << " applications "
                  << applications[i] << '\n';
}

void eventListsCheck(const LyN::BigFile::Library& lib) {
    std::unordered_set<u32> seen;
    size_t checked = 0;
    for (const auto& archive : lib.archives()) {
        for (const auto& entry : archive->entries()) {
            if (!seen.insert(entry.key).second || entry.name.size() < 4 ||
                entry.name.substr(entry.name.size() - 4) != ".tre")
                continue;
            auto bytes = lib.read(entry.key);
            if (!bytes) continue;
            const LyN::Resource::Resource resource(std::move(*bytes));
            if (resource.tag() != "TRE_") continue;
            bool hasVideo = false;
            for (const auto& ref : resource.refs()) {
                const std::string name = lib.nameOf(ref.key);
                if (name.size() >= 4 && name.substr(name.size() - 4) == ".bik") {
                    hasVideo = true;
                    break;
                }
            }

            if (!hasVideo) continue;
            const auto timeline = LyN::Events::parseEventTimeline(resource);
            if (!timeline) throw std::runtime_error(entry.name + ": sequential event decoding failed");
            const auto videos = LyN::Events::parseEventVideoTracks(resource, lib);
            if (videos.empty()) throw std::runtime_error(entry.name + ": sequential event decoding failed");
            const auto sounds = LyN::Events::parseEventSoundTracks(resource, lib);
            const auto scripts = LyN::Events::parseEventScriptTracks(resource);
            size_t cues = 0;

            for (const auto& track : timeline->tracks) cues += track.cues.size();
            std::cout << entry.name << " tracks " << timeline->tracks.size() << " cues " << cues << " video "
                      << videos.size() << " sound " << sounds.size() << " script " << scripts.size() << '\n';
            ++checked;
        }
    }

    if (checked != 19) throw std::runtime_error("expected 19 shipped Bink event lists");
}

void eventPlayAllCheck(const LyN::BigFile::Library& lib, const std::filesystem::path& dataDir) {
    // The EXE's 0x70C200 / 0x770770 timeline path, exercised for every
    // shipped list that references Bink. The 60-frame pass reaches the
    // frame-zero sound/video starts and their bound objects.
    std::unordered_set<u32> seen;
    size_t checked = 0;
    for (const auto& archive : lib.archives())
        for (const auto& entry : archive->entries()) {
            if (!seen.insert(entry.key).second || entry.name.size() < 4 ||
                entry.name.substr(entry.name.size() - 4) != ".tre")
                continue;
            auto bytes = lib.read(entry.key);
            if (!bytes) continue;
            const LyN::Resource::Resource resource(std::move(*bytes));
            if (resource.tag() != "TRE_") continue;
            bool hasVideo = false;
            for (const auto& ref : resource.refs()) {
                const std::string name = lib.nameOf(ref.key);
                if (name.size() >= 4 && name.substr(name.size() - 4) == ".bik") {
                    hasVideo = true;
                    break;
                }
            }

            if (!hasVideo) continue;
            eventPlaybackCheck(lib, dataDir, entry.name.substr(0, entry.name.size() - 4));
            ++checked;
        }
    if (checked != 19) throw std::runtime_error("expected 19 shipped Bink event lists");
}

void cinaListsCheck(const LyN::BigFile::Library& lib) {
    std::unordered_set<u32> seen;
    size_t checked = 0;
    std::map<unsigned, size_t> types;
    std::map<unsigned, size_t> cueFlags;
    std::map<unsigned, size_t> trackFlags;
    std::map<unsigned, size_t> listFlags;
    std::map<unsigned, size_t> cameraTypes;

    for (const auto& archive : lib.archives()) {
        for (const auto& entry : archive->entries()) {
            if (!seen.insert(entry.key).second || entry.name.size() < 5 ||
                entry.name.substr(entry.name.size() - 5) != ".cina")
                continue;
            auto bytes = lib.read(entry.key);
            if (!bytes) throw std::runtime_error(entry.name + ": sequential CINA decoding failed");
            const LyN::Resource::Resource resource(std::move(*bytes));
            const auto timeline = LyN::Events::parseEventTimeline(resource);
            if (!timeline) throw std::runtime_error(entry.name + ": sequential CINA decoding failed");
            ++listFlags[timeline->flags];
            for (const auto& track : timeline->tracks) {
                ++types[track.type];
                ++trackFlags[track.flags];
                for (const auto& cue : track.cues) {
                    ++cueFlags[cue.flags];
                    if (track.type >= 2 && track.type <= 4 &&
                        cue.payloadSize != (track.type == 2   ? 12u
                                            : track.type == 3 ? 16u
                                                              : 36u))
                        throw std::runtime_error(entry.name + ": transform cue has unexpected payload");
                    if (track.type == 12 && cue.payloadSize >= 2) {
                        const auto data = resource.data();
                        const u16 mark = Gear::readU16(data.data() + cue.payload);
                        const u16 cameraType = mark == 0xffff && cue.payloadSize >= 8
                                                   ? Gear::readU16(data.data() + cue.payload + 6)
                                                   : mark;

                        ++cameraTypes[cameraType];
                        if (cameraType == 1 && !LyN::Events::eventCameraValue(resource, cue))
                            throw std::runtime_error(entry.name + ": unsupported camera order");
                    }
                }
            }

            ++checked;
        }
    }

    std::cout << "CINA lists decoded " << checked << '\n';
    for (const auto& [type, count] : types) std::cout << "  type " << type << " tracks " << count << '\n';
    for (const auto& [flag, count] : listFlags)
        std::cout << "  list flags " << std::hex << flag << std::dec << " lists " << count << '\n';
    for (const auto& [flag, count] : trackFlags)
        std::cout << "  track flags " << std::hex << flag << std::dec << " tracks " << count << '\n';
    for (const auto& [flag, count] : cueFlags)
        std::cout << "  cue flags " << std::hex << flag << std::dec << " cues " << count << '\n';
    for (const auto& [type, count] : cameraTypes) std::cout << "  camera type " << type << " cues " << count << '\n';
}

void cinaUsers(const LyN::BigFile::Library& lib, std::string_view name) {
    const u32 key = lib.keyByName(name);
    if (!key) throw std::runtime_error("CINA list not found: " + std::string(name));
    std::unordered_set<u32> seen;

    for (const auto& archive : lib.archives())
        for (const auto& entry : archive->entries()) {
            if (!seen.insert(entry.key).second || entry.name.size() < 4 ||
                entry.name.substr(entry.name.size() - 4) != ".tre")
                continue;
            auto bytes = lib.read(entry.key);
            if (!bytes) continue;
            const LyN::Resource::Resource resource(std::move(*bytes));
            const auto timeline = LyN::Events::parseEventTimeline(resource);
            if (!timeline) continue;
            const auto data = resource.data();
            for (size_t trackIndex = 0; trackIndex < timeline->tracks.size(); ++trackIndex) {
                const auto& track = timeline->tracks[trackIndex];
                if (track.type != 23) continue;
                for (size_t cueIndex = 0; cueIndex < track.cues.size(); ++cueIndex) {
                    const auto& cue = track.cues[cueIndex];
                    if (cue.payloadSize < 4) continue;
                    if (resource.keyAt(cue.payload, Gear::readU32(data.data() + cue.payload)) != key) continue;
                    std::cout << entry.name << " track " << trackIndex << " object " << track.objectIndex << " cue "
                              << cueIndex << " frame " << cue.frame << '\n';
                }
            }
        }
}

void eventComponentsCheck(const LyN::BigFile::Library& lib, bool all) {
    std::unordered_set<u32> seen;
    size_t checked = 0;
    for (const auto& archive : lib.archives()) {
        for (const auto& entry : archive->entries()) {
            if (!seen.insert(entry.key).second || entry.name.size() < 4 ||
                entry.name.substr(entry.name.size() - 4) != ".eve")
                continue;
            auto bytes = lib.read(entry.key);
            if (!bytes) throw std::runtime_error(entry.name + ": unreadable component");
            const LyN::Resource::Resource event(std::move(*bytes));
            const auto at = event.data();
            if (event.tag() != "EVE" || at.size() < 0x16) throw std::runtime_error(entry.name + ": invalid component");
            const u32 key = event.keyAt(0x12, Gear::readU32(at.data() + 0x12));
            auto trackBytes = lib.read(key);
            if (!trackBytes) throw std::runtime_error(entry.name + ": absent TRE_ reference");
            const LyN::Resource::Resource list(std::move(*trackBytes));
            bool hasVideo = false;
            for (const auto& ref : list.refs()) {
                const std::string name = lib.nameOf(ref.key);
                if (name.size() >= 4 && name.substr(name.size() - 4) == ".bik") hasVideo = true;
            }

            if (!hasVideo && !all) continue;
            auto modifier = LyN::Events::EventModifier::load(lib, entry.key, 0);
            std::cout << entry.name << " list " << lib.nameOf(modifier->component().trackListKey) << " tracks "
                      << modifier->component().timeline.tracks.size() << '\n';
            ++checked;
        }
    }

    if (checked != (all ? 250u : 19u))
        throw std::runtime_error(all ? "expected 250 shipped event components"
                                     : "expected 19 shipped Bink event components");
}

}  // namespace

int main(int argc, char** argv) {
    Gear::installFatalHandler();
    if (argc < 2 || argc > 6) {
        std::cerr
            << "usage: zd_bink <Data folder> [clip.bik frame | --audio-audit | --tracks list.tre | --script-cues list.tre | --all-script-cues | --event-types list.tre | --event-audit list.tre | --event-hex list.tre [type] | --event-play-check event | --event-play-all-check | --cina-play-check event frames | --event-pose-check event frames | --event-sound-check event frames | --event-sound-clock-check event frames audio-delay-frames | --event-bindings event | --event-walk-check event from to | --event-param-check event world.wor frames | --animation-signals list.trl | --transport-check list.tre | --transport-sound-check list.tre loop-seconds | --event-lists-check | --cina-lists-check | --cina-users list.cina | --event-components-check | --all-event-components-check | --startup-check | --snapshot-check | --worker-check clip.bik]\n";
        return 2;
    }

    try {
        LyN::BigFile::Library lib(argv[1]);
        if (argc == 3 && std::string_view(argv[2]) == "--event-lists-check") {
            eventListsCheck(lib);
        } else if (argc == 3 && std::string_view(argv[2]) == "--event-play-all-check") {
            eventPlayAllCheck(lib, argv[1]);
        } else if (argc == 3 && std::string_view(argv[2]) == "--cina-lists-check") {
            cinaListsCheck(lib);
        } else if (argc == 4 && std::string_view(argv[2]) == "--cina-users") {
            cinaUsers(lib, argv[3]);
        } else if (argc == 3 && std::string_view(argv[2]) == "--event-components-check") {
            eventComponentsCheck(lib, false);
        } else if (argc == 3 && std::string_view(argv[2]) == "--all-event-components-check") {
            eventComponentsCheck(lib, true);
        } else if (argc == 3 && std::string_view(argv[2]) == "--all-script-cues") {
            allScriptCues(lib);
        } else if (argc == 3 && std::string_view(argv[2]) == "--audio-audit") {
            audioAudit(lib);
        } else if (argc == 4 && std::string_view(argv[2]) == "--worker-check") {
            workerCheck(lib, argv[3]);
        } else if (argc == 3 && std::string_view(argv[2]) == "--snapshot-check") {
            snapshotCheck();
        } else if (argc == 3 && std::string_view(argv[2]) == "--startup-check") {
            startupCheck(lib);
        } else if (argc == 4 && std::string_view(argv[2]) == "--tracks") {
            tracks(lib, argv[3]);
        } else if (argc == 4 && std::string_view(argv[2]) == "--script-cues") {
            scriptCues(lib, argv[3]);
        } else if ((argc == 4 || argc == 5) && std::string_view(argv[2]) == "--event-hex") {
            eventHex(lib, argv[3], argc == 5 ? std::stoi(argv[4]) : -1);
        } else if (argc == 4 && std::string_view(argv[2]) == "--event-types") {
            eventTypes(lib, argv[3]);
        } else if (argc == 4 && std::string_view(argv[2]) == "--event-audit") {
            eventAudit(lib, argv[3]);
        } else if (argc == 4 && std::string_view(argv[2]) == "--event-play-check") {
            eventPlaybackCheck(lib, argv[1], argv[3], true);
        } else if (argc == 5 && std::string_view(argv[2]) == "--cina-play-check") {
            cinaPlaybackCheck(lib, argv[1], argv[3], argv[4]);
        } else if (argc == 5 && std::string_view(argv[2]) == "--event-pose-check") {
            cinaPlaybackCheck(lib, argv[1], argv[3], argv[4], true);
        } else if (argc == 5 && std::string_view(argv[2]) == "--event-sound-check") {
            cinaPlaybackCheck(lib, argv[1], argv[3], argv[4], false, true);
        } else if (argc == 6 && std::string_view(argv[2]) == "--event-sound-clock-check") {
            cinaPlaybackCheck(lib, argv[1], argv[3], argv[4], false, true, {}, std::stoi(argv[5]));
        } else if (argc == 6 && std::string_view(argv[2]) == "--event-param-check") {
            cinaPlaybackCheck(lib, argv[1], argv[3], argv[5], false, false, argv[4]);
        } else if (argc == 6 && std::string_view(argv[2]) == "--event-walk-check") {
            eventWalkCheck(lib, argv[3], std::stoi(argv[4]), std::stoi(argv[5]));
        } else if (argc == 4 && std::string_view(argv[2]) == "--event-bindings") {
            eventBindings(lib, argv[3]);
        } else if (argc == 4 && std::string_view(argv[2]) == "--animation-signals") {
            animationSignals(lib, argv[3]);
        } else if (argc == 5 && std::string_view(argv[2]) == "--transport-sound-check") {
            transportSoundCheck(lib, argv[3], std::stof(argv[4]));
        } else if (argc == 4 && std::string_view(argv[2]) == "--transport-check") {
            transportCheck(lib, argv[3]);
        } else if (argc == 4) {
            check(lib, argv[2], std::stoi(argv[3]));
        } else {
            struct Expected {
                const char* clip;
                int frame;
                uint64_t hash;
            };

            const Expected expected[] = {
                {"LOGO_UBI_ZOMBIU.bik", 5, 0x95ff3a59861c0325ull},
                {"SR_Logo_1080p.PC.bik", 5, 0x81e48dcbf54b79d5ull},
                {"REBIRTH.PC.bik", 20, 0x303d0a8016c7bd4dull},
                {"MB_M01_BOB_Intro_CCTV_tex.PC.bik", 20, 0x7adc9e20992f55b9ull},
            };
            for (const auto& e : expected)
                if (check(lib, e.clip, e.frame) != e.hash)
                    throw std::runtime_error(std::string(e.clip) + ": decoded frame hash differs");
        }
    } catch (const std::exception& e) {
        std::cerr << "zd_bink: " << e.what() << "\n";
        return 1;
    }
}
