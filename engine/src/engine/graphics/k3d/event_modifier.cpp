#include "k3d/event_modifier.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <span>

#include "core/log.h"
#include "obj/object.h"
#include "obj/game_object.h"
#include "snd/slib/system.h"
#include "bink/player.h"
#include "scr/evaluator.h"
#include "scr/native_host.h"
#include "wor/objects.h"
#include "ai/class_registrator.h"

namespace k3d {

EventModifier::EventModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const EventComponent> file)
    : obj::Modifier(obj::kComponentEvents, fileKey, objectKey), file_(std::move(file)), transport_(file_->timeline),
      soundInstances_(transport_.size()), videoPlayers_(transport_.size()), videoCueTimes_(transport_.size()) {}

EventModifier::~EventModifier() { stopAll(); }

void EventModifier::enterWorld() {
    callbacksSet([this](size_t track, size_t cue, f32 fraction) { applyCue(track, cue, fraction); },
                 [this](size_t track) { stopTrack(track); });
}

void EventModifier::stopTrack(size_t track) {
    if (track >= soundInstances_.size() || !owner()) return;
    if (snd::System* sound = owner()->world().eventSound(); sound && soundInstances_[track])
        sound->stop(soundInstances_[track]);
    soundInstances_[track] = 0;
    if (videoPlayers_[track]) videoPlayers_[track]->close();
    videoPlayers_[track].reset();
    videoCueTimes_[track] = 0;
}

obj::GameObject* EventModifier::targetObject(size_t track) const {
    if (!owner() || track >= file_->timeline.tracks.size()) return nullptr;
    const u32 id = file_->timeline.tracks[track].objectIndex;
    if (id == 0xffff || file_->bindings.empty()) return owner();
    const auto it = std::find_if(file_->bindings.begin(), file_->bindings.end(),
        [id](const EventComponent::Binding& b) { return b.id == id; });
    if (it == file_->bindings.end()) return nullptr;
    // 0x6FE970 -> 0x6FFBF0: type 1 is a direct OBJ pointer; type 2 is
    // resolved through OBJRef (0x606D50), which may have gone null.
    if (it->type == 1) return owner()->world().levelObject(it->key, false);
    if (it->type == 2) return owner()->world().loadedObject(it->key);
    return nullptr;
}

void EventModifier::applyCue(size_t track, size_t cue, f32) {
    if (!owner()) return;
    const auto& ref = file_->timeline.tracks[track];
    if (ref.type == 1) {
        // 0x839450 dispatches the cue's compiled SCR words with the linked
        // target from 0x6FE970 as its current object. Keep the shared engine
        // evaluator and native host: these are the same opcodes as an .efc.
        const auto it = std::find_if(file_->scripts.begin(), file_->scripts.end(),
            [track](const EventScriptTrack& t) { return t.trackIndex == track; });
        obj::GameObject* target = targetObject(track);
        if (it == file_->scripts.end() || cue >= it->cues.size() || !target || it->cues[cue].words.empty()) return;
        scr::WorldNativeHost host(owner()->world());
        const scr::Variables empty{};
        scr::Evaluator eval(empty, nullptr, nullptr, &host, owner()->world().scrObjectWord(target));
        eval.setEventCueFraction(transport_.state(track).cueDuration > 0
            ? transport_.state(track).cueTime / transport_.state(track).cueDuration : 0);
        const auto& words = it->cues[cue].words;
        // EVE's script runner (0x839450) seeds the current OBJ from the
        // track binding. When the compiled expression starts with a literal
        // zero followed by select-OBJ, it skips that three-word header before
        // dispatching the remaining operations; evaluating the header would
        // select a null OBJ instead of the bound one.
        const bool boundObjectHeader = words.size() >= 3 && words[0] == 0x00190000 &&
                                       words[1] == 0 && words[2] == 0x080C0000;
        const std::span<const u32> body(words.data() + (boundObjectHeader ? 3 : 0),
                                        words.size() - (boundObjectHeader ? 3 : 0));
        const scr::EvalResult result = eval.run(body);
        if (result.status != scr::EvalResult::Returned)
            LOG_WARN("EVE %08X track %zu cue %zu: SCR %08X %s", fileKey(), track, cue,
                     result.opcode, result.reason.c_str());
    } else if (ref.type == 10) {
        // 0x839CD0: the cue's type and resource are passed to SLib. The old
        // instance is stopped when the resource changes, and vt+0x54 (0x83A030)
        // stops it when the track ends.
        const auto it = std::find_if(file_->sounds.begin(), file_->sounds.end(),
            [track](const EventSoundTrack& t) { return t.trackIndex == track; });
        if (it == file_->sounds.end() || cue >= it->cues.size()) return;
        snd::System* sound = owner()->world().eventSound();
        if (!sound) return;
        const EventSoundCue& c = it->cues[cue];
        if ((transport_.state(track).flags & 4) == 0 && c.resourceKey) {
            if (soundInstances_[track]) sound->stop(soundInstances_[track]);
            snd::PlayParams params;
            if (obj::GameObject* target = targetObject(track); target && target != owner()) {
                params.positioned = true;
                params.position = target->zd_PosGet();
            }
            soundInstances_[track] = sound->play(c.resourceKey, c.slibType, params);
        }
        if (soundInstances_[track])
            if (obj::GameObject* target = targetObject(track); target && target != owner())
                sound->setPosition(soundInstances_[track], target->zd_PosGet());
    } else if (ref.type == 11) {
        // Type-11 cue's vt+0x38 is 0x61DAC0, an empty function. Its data
        // (0x83A100) is editor/comment metadata, including the rebirth list.
        return;
    } else if (ref.type == 24) {
        // 0x796900 advances the active clip until the cue changes; 0x796ED0
        // closes it on track stop. Full-screen and texture tracks share this.
        const auto it = std::find_if(file_->videos.begin(), file_->videos.end(),
            [track](const EventVideoTrack& t) { return t.trackIndex == track; });
        if (it == file_->videos.end() || cue >= it->cues.size()) return;
        const EventVideoCue& c = it->cues[cue];
        if (!c.clipKey) return;
        const f32 cueTime = transport_.state(track).cueTime;
        if (!videoPlayers_[track] || (transport_.state(track).flags & 4) == 0) {
            snd::System* sound = owner()->world().eventSound();
            videoPlayers_[track] = std::make_unique<bink::Player>(owner()->world().library(), c.clipKey,
                                                                  sound ? &sound->mixer() : nullptr);
            videoCueTimes_[track] = 0;
        }
        videoPlayers_[track]->update(std::max(0.0f, cueTime - videoCueTimes_[track]));
        videoCueTimes_[track] = cueTime;
    } else if (ref.type == 22 || ref.type == 21) {
        // Type 22's 0x83B340 calls 0x700CD0 with the cue's reflected
        // ai::Trigger stock. Type 21's 0x841960 uses the optional trigger
        // in its metadata, after 0x463890 delivers the OLI dialogue cue.
        // Both stocks use 0x7AC550's KUHC framing. The DLL registered the
        // same ai::Trigger executor with the class registry at library start.
        const auto data = file_->trackList.data();
        size_t pos = 0, size = 0;
        if (ref.type == 22 && cue < ref.cues.size()) {
            pos = ref.cues[cue].payload + 4;  // 0x83B2C0: version, then CHUK
            size = ref.cues[cue].payloadSize - 4;
        } else if (ref.type == 21 && ref.metadataSize > 8) {
            pos = ref.metadata + 8;  // 0x8415D0: version, flags, CHUK
            size = ref.metadataSize - 8;
        }
        if (size >= 16 && pos <= data.size() && size <= data.size() - pos &&
            std::memcmp(data.data() + pos, "KUHC", 4) == 0) {
            i32 result = -2;
            if (ref.type == 22) {
                result = owner()->world().classes().eventTriggerRun(data.data() + pos, size, owner());
            } else if (cue < ref.cues.size() && ref.cues[cue].payloadSize >= 8) {
                const size_t cuePos = ref.cues[cue].payload;
                const u32 stored = core::readU32(data.data() + cuePos);
                const u32 lineKey = file_->trackList.keyAt(cuePos, stored);
                result = owner()->world().classes().eventDialogueRun(
                    data.data() + pos, size, owner(), lineKey, transport_.state(track).cueDuration);
            }
            if (std::getenv("ZD_EVE_TRACE"))
                LOG_INFO("EVE %08X track %zu cue %zu: %s -> %d", fileKey(), track, cue,
                         ref.type == 22 ? "trigger" : "dialogue", result);
        }
    }
}

std::vector<EventVideoFrame> EventModifier::videoFrames() const {
    std::vector<EventVideoFrame> out;
    for (const auto& track : file_->videos) {
        const size_t i = track.trackIndex;
        if (i < videoPlayers_.size() && videoPlayers_[i] && videoPlayers_[i]->frame())
            out.push_back({track.targetKey, track.videoTarget, track.fullScreen, videoPlayers_[i]->frame()});
    }
    return out;
}

void EventModifier::apply(f32 dt) {
    // 0x770770 is the class-13 per-object apply. The world attaches the
    // family consumers before it advances a track, so no cue is lost.
    if (applyCue_) advance(dt);
}

u32 EventModifier::currentFrameNumber() const {
    // EVE_GetCurrentFrameNumber (0x772320) takes the greatest current
    // frame among tracks whose running bit is set.
    u32 frame = 0;
    const f32 delay = file_->timeline.frameDelay;
    if (!(delay > 0)) return 0;
    for (size_t i = 0; i < transport_.size(); ++i) {
        if (!transport_.running(i)) continue;
        const auto& state = transport_.state(i);
        const auto& track = file_->timeline.tracks[i];
        if (track.cues.empty()) continue;
        const f32 time = f32(track.cues[state.cueIndex].frame) * delay + state.cueTime;
        frame = std::max(frame, u32(u16((time / delay + 0.5f) - 0.0001f))); // 0x6FF0D0
    }
    return frame;
}

std::unique_ptr<EventModifier> EventModifier::load(const big::Library& library, u32 key, u32 objectKey) {
    auto bytes = library.read(key);
    if (!bytes) throw core::LoadError(core::format("%08X: event component not in archives", key));
    const res::Resource event(std::move(*bytes));
    event.expectTag("EVE");
    if (event.version() != 4 || event.data().size() < 0x16)
        throw core::LoadError("EVE: unsupported version or short component");
    // 0x6C9C50 registers EVE as the class-13 modifier. The common MDF header
    // occupies 0x12 bytes (0x6ECC80); the next reference resolves to TRE_.
    const u32 stored = core::readU32(event.data().data() + 0x12);
    const u32 trackListKey = event.keyAt(0x12, stored);
    auto trackBytes = library.read(trackListKey);
    if (!trackBytes) throw core::LoadError(core::format("EVE: TRE_ %08X is absent", trackListKey));
    res::Resource trackList(std::move(*trackBytes));
    trackList.expectTag("TRE_");
    auto timeline = parseEventTimeline(trackList);
    if (!timeline) throw core::LoadError(core::format("EVE: TRE_ %08X has an unsupported serializer", trackListKey));
    auto sounds = parseEventSoundTracks(trackList, library);
    auto videos = parseEventVideoTracks(trackList, library);
    auto scripts = parseEventScriptTracks(trackList);
    std::vector<EventComponent::Binding> bindings;
    const auto data = event.data();
    if (data.size() < 0x1e) throw core::LoadError("EVE: short binding header");
    const u32 flags = core::readU32(data.data() + 0x16);
    if (flags & ~7u) throw core::LoadError("EVE: unknown binding header flags");
    const size_t countOffset = 0x1a + ((flags & 1) ? 44 : 0) + ((flags & 2) ? 88 : 0) + ((flags & 4) ? 176 : 0);
    if (countOffset + 4 > data.size()) throw core::LoadError("EVE: short binding count");
    const u32 count = core::readU32(data.data() + countOffset);
    if (count > 1024 || data.size() != countOffset + 4 + size_t(count) * 12 + 4)
        throw core::LoadError("EVE: binding list does not reach its footer");
    for (u32 i = 0; i < count; ++i) {
        const size_t at = countOffset + 4 + size_t(i) * 12;
        const u32 type = core::readU32(data.data() + at + 4);
        if (type != 1 && type != 2) throw core::LoadError("EVE: unknown binding type");
        const u32 stored = core::readU32(data.data() + at + 8);
        bindings.push_back({core::readU32(data.data() + at), type, event.keyAt(at + 8, stored)});
    }
    auto file = std::make_shared<EventComponent>(EventComponent{trackListKey, std::move(*timeline), std::move(trackList),
                                                              std::move(sounds), std::move(videos), std::move(scripts),
                                                              std::move(bindings)});
    return std::make_unique<EventModifier>(key, objectKey, std::move(file));
}

std::unique_ptr<obj::Modifier> EventModifier::copy() const {
    auto result = std::make_unique<EventModifier>(fileKey(), objectKey(), file_);
    result->setId(id());
    return result;
}

}  // namespace k3d
