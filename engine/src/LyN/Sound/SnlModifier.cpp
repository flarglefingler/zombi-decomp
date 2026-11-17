#include "Sound/SnlModifier.h"

#include <cmath>

#include "Gear/Logging/Log.h"
#include "K3D/Curve.h"
#include "K3D/light.h"
#include "Objects/GameObject.h"
#include "Sound/SLib/System/modifier_owner.h"
#include "World/Objects.h"

// The music's code: SnlModifier's state machine (start, stop, a change from one entry to the next, the per-frame
// apply), the engine's snl::Interface over it (SnlInterface), and the .sld reader with its two lookups (SnlLink).
// The classes and the state values are in SnlModifier.h.
// Was: SnlModifier.cpp (SnlModifier), SnlInterface.cpp (SnlInterface), Link.cpp (SnlLink).
// Docs: docs/formats/sound.md, Music.

namespace LyN::Sound {

namespace {

// SLib's volumes are millibels (mB); a curve's value is in dB.
constexpr f32 kMillibelPerDecibel = 100.0f;  // SNL::i_GetVolume: round(curve(x) x 100) (0x778C20)
constexpr i32 kSilentVolume = -10000;        // the lowest volume: an old sound fades to it (0x777870)
constexpr i32 kNearlySilentVolume = -9999;   // an old sound committed below this is destroyed (0x777FC0)

// The .sld versions that added fields (SNL_Link::p_Callback_Load, 0x81A1B0).
constexpr u32 kLinkVersionFadeScales = 4;        // f_FadeOutScale, f_FadeInScale, f_AuxPunchScale
constexpr u32 kLinkVersionMixAndBackDelays = 5;  // the entry's scene mix, f_BackInDelay, f_BackOutDelay
constexpr u32 kLinkVersionTransitionMode = 6;    // u_TransitionMode
constexpr u32 kLinkVersionUnsupported = 7;       // the first version the loader refuses

i32 roundHalfAway(f32 value) { return i32(value <= 0 ? value - 0.5f : value + 0.5f); }

// The SNL modifier that a handle of the engine's snl::Interface names; null for any other kind of modifier.
SnlModifier* musicOf(MDF* handle) { return LyN::Objects::modifierOf<SnlModifier>(handle, kComponentMusic); }

}  // namespace

SnlModifier::SnlModifier(u32 fileKey, u32 objectKey, u32 linkKey, std::shared_ptr<const SnlLink> link)
    : LyN::Objects::Modifier(kComponentMusic, fileKey, objectKey), linkKey_(linkKey), link_(std::move(link)) {}

std::unique_ptr<SnlModifier> SnlModifier::load(const LyN::BigFile::Library& library, u32 snlKey, u32 objectKey) {
    // 0x819450: the modifier header (0x6ECBB0); u_Version, read only when the header's version is
    // 0 (Mng_Music.snl's is 4); the .sld's key (big::RefSerializer, +0x2C), which the resource manager
    // loads with 0x81A1B0 into +0x30
    auto bytes = library.read(snlKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", snlKey));

    const LyN::Resource::Resource snl(std::move(*bytes));
    snl.expectTag("SNL");

    LyN::Resource::Reader reader(snl.data());
    const LyN::K3D::ModifierHeader header = LyN::K3D::readModifierHeader(reader);
    if (header.mdfVersion == 0) reader.readU32();  // u_Version

    const size_t linkKeyOffset = reader.pos();
    const u32 linkKey = snl.keyAt(linkKeyOffset, reader.readU32());
    std::shared_ptr<const SnlLink> link;

    if (linkKey) {
        auto sld = library.read(linkKey);
        if (!sld) throw Gear::LoadError(Gear::format("%08X: its .sld %08X isn't in the archives", snlKey, linkKey));
        link = std::make_shared<const SnlLink>(SnlLink::parse(LyN::Resource::Resource(std::move(*sld))));
    }

    return std::make_unique<SnlModifier>(snlKey, objectKey, linkKey, std::move(link));
}

std::unique_ptr<LyN::Objects::Modifier> SnlModifier::copy() const {
    return std::make_unique<SnlModifier>(fileKey(), objectKey(), linkKey_, link_);
}

SnlModifier::~SnlModifier() {
    // 0x762590: each instance still in SLib's lists (0x5C37D0) destroyed (SLib vt+8): the
    // current's, the next's, +0xAC, their mixes, the stinger, the old and its stinger
    if (System* slib = system()) {
        for (const Instance* instance : {&curr_, &next_, &held_, &xtra_, &old_, &oldXtra_}) {
            slib->destroy(instance->sound);
            slib->destroy(instance->mix);
        }
    }
}

System* SnlModifier::system() const { return owner() ? owner()->world().eventSound() : nullptr; }

System::InstanceId SnlModifier::instancePlay(u32 type, u32 key, bool hole) {
    // 0x779160: SLib vt+4 (0x5C1CD0 -> 0x5C3860) with the modifier's flags (+0x34: 0x22, flag 0x20
    // the start at the next update); the release callback 0x7628A0 (it clears this modifier's slot
    // of the instance: [I] the engine's SLib has no callbacks, every use below tests the instance
    // still plays), the modifier the switch owner (+0x14C). No sound with `hole`: SLib's hole
    // (DAT_00D9B79C) with its +0x10 set to 1 s, and flag 1 (the instance loops: plays until it's
    // stopped). [I] The instances are given their position (+0xB8) as AllInstance_SetPosition
    // gives it every frame (0x5D58A0: a set position, +0xA0), so they start as positioned ones
    System* slib = system();
    if (!slib) return 0;

    PlayParams params;
    params.deferred = (playFlags_ & kPlayFlagStartAtNextUpdate) != 0;
    params.owner = modifierOwner(this);
    params.positioned = true;
    params.position = position_;

    // The hole's two arguments: its length in seconds (+0x10: 1 s) and that it loops (flag 1)
    if (!key) return hole ? slib->playHole(1.0f, true, params) : 0;

    return slib->play(key, type, params);
}

void SnlModifier::instanceDestroy(Instance& instance) {
    // 0x777C70: the sound destroyed (SLib vt+8), its mix stopped to end by itself (0x777840)
    if (!instance.sound) return;

    if (System* slib = system()) slib->destroy(instance.sound);
    instance.sound = 0;

    if (instance.mix) autoDestroy(instance.mix);
    instance.mix = 0;
    instance.volume = 0;
}

void SnlModifier::instanceStop(Instance& instance) {
    // 0x777D10: a playing sound's stop (its vt+8: its fade-out inserts; it stays in the slot until
    // Instance_Clean finds it over), its mix stopped to end by itself
    System* slib = system();
    if (!instance.sound || !slib || !slib->playing(instance.sound)) return;

    slib->stop(instance.sound);

    if (instance.mix) autoDestroy(instance.mix);
    instance.mix = 0;
}

void SnlModifier::autoDestroy(System::InstanceId id) {
    // 0x777840: SLib vt+0xC(instance, 0, 1) (0x5C1C80): its callback dropped, destroyed once it's
    // over (+4 | 0x10000000), stopped (its vt+8: a scene mix fades out over its curve)
    if (System* slib = system()) slib->stop(id);
}

Millibel SnlModifier::volumeGet(f32 time, f32 scale, u32 curveKey, bool* done) const {
    // 0x778C20: x = t / scale (t without a scale) within the curve's range, round(curve(x) x 100)
    System* slib = system();
    const auto curve = (curveKey && slib) ? slib->curve(curveKey) : nullptr;
    bool pastEnd = true;
    Millibel volume = 0;

    if (curve) {
        if (scale != 0.0f) time = time / scale;
        pastEnd = false;

        if (time < curve->minX) {
            time = curve->minX;
        } else if (curve->maxX < time) {
            pastEnd = true;
            time = curve->maxX;
        }

        volume = roundHalfAway(curve->evaluate(time) * kMillibelPerDecibel);
    }

    if (done) *done = pastEnd;

    return volume;
}

f32 SnlModifier::fadeLength(f32 scale, u32 curveKey) const {
    if (scale != 0.0f) return scale;

    System* slib = system();
    const auto curve = slib ? slib->curve(curveKey) : nullptr;

    return curve ? curve->maxX : 0.0f;
}

f32 SnlModifier::initTriggerClock(const Transition& transition) {
    // 0x7786A0: u_ModeStop 1 waits for the current wave's next cue (of u_TrigMarkerName, every
    // u_TrigModulo-th), 2 for its end: the clock starts that far before 0 (the sample position
    // against the cue's, over the rate), no earlier than min(f_XtraSoundDelay, f_FadeInDelay);
    // 0 starts at once. [I] Only 0 is mirrored: every shipped transition has u_ModeStop 0
    // (docs/deviations.md T177)
    // (a mode stop other than 0 changes at once: OT-0565, OT-0587)
    static_cast<void>(transition);

    return 0.0f;
}

void SnlModifier::nextInstancePlay(u32 entryIndex) {
    // 0x777D70: the entry's sound (a hole without one) and its mix, both delayed to the transition's
    // f_FadeInDelay from the clock (0x5D5820)
    const Transition* transition = link_->transition(u32(currIdx_), entryIndex);
    if (!transition) return;

    const f32 delay = transition->fadeInDelay - clock_;
    const SnlLink::Entry& entry = link_->entries[entryIndex];

    next_.sound = instancePlay(entry.soundType, entry.sound, true);
    next_.volume = 0;
    System* slib = system();

    // (0x5D55A0(1, 1): the instance's cue tracking, +4 | 0x80, which only the cue-synchronized
    // transitions read: [I] not mirrored, T177)
    if (next_.sound && slib) slib->startDelaySet(next_.sound, delay);

    if (entry.mix) {
        next_.mix = instancePlay(u32(SlibType::SceneMix), entry.mix, false);
        if (next_.mix && slib) slib->startDelaySet(next_.mix, delay);
    }
}

void SnlModifier::xtraInstancePlay(u32 entryIndex) {
    // 0x778610: the transition's stinger (u_Type, +0x3C), delayed to its f_XtraSoundDelay from the
    // clock. The slot is written over: a stinger still playing plays on, out of the slot
    const Transition* transition = link_->transition(u32(currIdx_), entryIndex);
    if (!transition || !transition->xtraSound) return;

    xtra_.sound = instancePlay(transition->xtraType, transition->xtraSound, false);

    if (xtra_.sound) {
        if (System* slib = system()) slib->startDelaySet(xtra_.sound, transition->xtraSoundDelay - clock_);
    }
}

void SnlModifier::currInstanceUpdateFadeOutVolume(const Transition& transition) {
    // 0x7779F0: the current's fade-out at the clock (its +0x24, every frame). Its aux sends get the
    // f_AuxPunch curve's volume (the set instance's +0x150..+0x15C): [I] not mirrored, no shipped
    // transition has that curve (T177)
    if (!curr_.sound) return;

    curr_.volume = volumeGet(clock_ - transition.fadeOutDelay, transition.fadeOutScale, transition.fadeOutCurve);
    if (System* slib = system()) slib->volumeAdd(curr_.sound, curr_.volume);
}

void SnlModifier::nextInstanceUpdateFadeInVolume(const Transition& transition) {
    // 0x777F40: the next's fade-in at the clock
    if (!next_.sound) return;

    next_.volume = volumeGet(clock_ - transition.fadeInDelay, transition.fadeInScale, transition.fadeInCurve);
    if (System* slib = system()) slib->volumeAdd(next_.sound, next_.volume);
}

void SnlModifier::updateVolume(const Transition& transition) {
    // 0x7785D0
    if (curr_.sound) currInstanceUpdateFadeOutVolume(transition);
    if (next_.sound) nextInstanceUpdateFadeInVolume(transition);
}

void SnlModifier::oldInstanceInit(u32 entryIndex) {
    // 0x7781B0: a start while changing. Back to the current entry: the next becomes the old; another:
    // the current becomes the old, the next the current. The stinger becomes the old one's
    if (i32(entryIndex) == currIdx_) {
        old_ = next_;
        next_.mix = 0;
        next_.sound = 0;
        oldIdx_ = nextIdx_;
        nextIdx_ = -1;
    } else {
        old_ = curr_;
        oldIdx_ = currIdx_;
        curr_ = next_;
        currIdx_ = nextIdx_;
        next_.mix = 0;
        next_.sound = 0;
        nextIdx_ = -1;
    }

    oldXtra_.sound = xtra_.sound;
    oldXtra_.volume = xtra_.volume;
    xtra_.sound = 0;
}

void SnlModifier::crossBackVolumeInit(const Transition* transition) {
    // 0x777870: the old fades from its volume to -10000 over f_BackOutDelay (0: destroyed at the next
    // apply), the current back from its volume to 0 over f_BackInDelay
    oldTime_ = 0;

    if (old_.sound) {
        oldRate_ = (!transition || transition->backOutDelay == 0.0f)
                       ? 0
                       : roundHalfAway(f32(kSilentVolume - old_.volume) / transition->backOutDelay);
    }

    backTime_ = 0;

    if (curr_.sound) {
        if (!transition || transition->backInDelay == 0.0f) {
            backRate_ = 0;
        } else {
            backFrom_ = curr_.volume;
            backRate_ = -roundHalfAway(f32(curr_.volume) / transition->backInDelay);
        }
    }
}

void SnlModifier::oldInstanceFadeOutUpdate() {
    // 0x777FC0: the old and its stinger fade out by +0x84 a second from their volume; one whose last
    // committed volume (+0x128) is below -9999, or without a rate, is destroyed
    System* slib = system();
    if (!slib || (!old_.sound && !oldXtra_.sound)) return;

    oldTime_ += slib->wallTime();

    for (Instance* instance : {&old_, &oldXtra_}) {
        if (!instance->sound) continue;

        if (slib->committedVolume(instance->sound) < kNearlySilentVolume || oldRate_ == 0) {
            instanceDestroy(*instance);
        } else {
            slib->volumeAdd(instance->sound, roundHalfAway(f32(oldRate_) * oldTime_) + instance->volume);
        }
    }
}

void SnlModifier::instanceClean() {
    // 0x777B60: the next's and the current's sound and mix that are over (0x5C2940) destroyed
    System* slib = system();
    if (!slib) return;

    for (System::InstanceId* id : {&next_.sound, &next_.mix, &curr_.sound, &curr_.mix}) {
        if (*id && !slib->playing(*id)) {
            slib->destroy(*id);
            *id = 0;
        }
    }
}

void SnlModifier::allInstanceSetPosition() {
    // 0x777090: every instance at +0xB8 (its vt+0x1C); the stinger's only while it's in SLib's lists
    System* slib = system();
    if (!slib) return;

    for (System::InstanceId id : {next_.sound, curr_.sound, xtra_.sound, old_.sound, oldXtra_.sound, held_.sound}) {
        if (id) slib->setPosition(id, position_);
    }
}

void SnlModifier::soundPositionSet(const Gear::Vec3& position) {
    // 0x762DC0
    position_ = position;
    allInstanceSetPosition();
}

System::InstanceId SnlModifier::startRq(u32 name) {
    // 0x778D20 (SNL::i_StartRq). One routine of the exe, kept whole: a switch over the state, from silence (0, 4),
    // from a playing entry to a transition (1, 5) and while a change runs (2, 3)
    if (!link_) return 0;

    const i32 found = link_->entryIdx(name);
    const u32 entryIndex = u32(found);  // -1: past the last
    if (entryIndex >= link_->entries.size()) return 0;

    const SnlLink::Entry& entry = link_->entries[entryIndex];

    switch (state_) {
        case kStateIdle:
        case kStateStopped: {
            // From silence: the entry's sound (a hole without one) and its mix, at once
            instanceDestroy(curr_);
            instanceDestroy(next_);

            curr_.sound = instancePlay(entry.soundType, entry.sound, true);
            if (!curr_.sound) return 0;
            if (entry.mix) curr_.mix = instancePlay(u32(SlibType::SceneMix), entry.mix, false);

            // (0x5D55A0(1, 1): the cue tracking, not mirrored)
            currIdx_ = i32(entryIndex);
            clock_ = 0;
            nextIdx_ = -1;
            state_ = kStatePlaying;

            return curr_.sound;
        }
        case kStatePlaying:
        case kStateChangeBack: {
            const Transition* transition = link_->transition(u32(currIdx_), entryIndex);
            if (!transition) {
                // The entry playing (or none): nothing; in a change back with nothing left, a start
                // from silence (whose instance isn't returned)
                if (state_ == kStateChangeBack && !next_.sound && !curr_.sound) {
                    state_ = kStateIdle;
                    startRq(entry.name);
                }

                return 0;
            }

            instanceDestroy(next_);
            clock_ = initTriggerClock(*transition);

            const Transition* back = link_->transition(entryIndex, u32(currIdx_));
            if (!held_.sound || !back || back->transitionMode != 1) {
                instanceDestroy(held_);
                heldIdx_ = -1;
                nextInstancePlay(entryIndex);
            } else {
                // NextInstance_Resume (0x777E70): the held sound taken back. [I] Transition mode 1
                // isn't mirrored (no shipped transition has it), so nothing is ever held (T177)
            }

            if (!next_.sound) return 0;

            nextIdx_ = i32(entryIndex);
            xtraInstancePlay(entryIndex);
            updateVolume(*transition);
            state_ = clock_ >= 0.0f ? kStateChanging : kStateWaitingForCue;

            return next_.sound;
        }
        case kStateWaitingForCue:
        case kStateChanging:
            // A start while changing: the changes' old ones dropped, the change taken as done or
            // reversed (0x7781B0), the old fading out (0x777870), then the start from there
            instanceDestroy(old_);
            instanceDestroy(oldXtra_);
            oldInstanceInit(entryIndex);
            crossBackVolumeInit(link_->transition(u32(currIdx_), u32(oldIdx_)));
            state_ = kStateChangeBack;

            return startRq(entry.name);
        default:
            state_ = kStateIdle;
            return 0;
    }
}

void SnlModifier::stopRq() {
    // 0x779090
    heldIdx_ = -1;
    nextIdx_ = -1;
    currIdx_ = -1;
    if (!link_ || state_ == kStateStopped || state_ == kStateIdle) return;

    instanceStop(curr_);
    instanceStop(next_);
    instanceStop(held_);
    instanceDestroy(xtra_);
    instanceDestroy(old_);
    instanceDestroy(oldXtra_);
    oldRate_ = 0;
    state_ = kStateStopped;
}

void SnlModifier::reinit() {
    // 0x7629D0 (after the modifier's own, 0x63EBC0): the sounds still in SLib's lists destroyed
    // (SLib vt+8: the current's, the next's, the held one's, the stinger, the old and its stinger,
    // and the held one's mix), the other mixes stopped to end by themselves (0x777840); every slot
    // cleared, the entries -1, the state 0
    if (System* slib = system()) {
        for (System::InstanceId id : {curr_.sound, next_.sound, held_.sound, xtra_.sound, old_.sound, oldXtra_.sound}) {
            slib->destroy(id);
        }

        for (System::InstanceId id : {curr_.mix, next_.mix}) {
            if (id) autoDestroy(id);
        }

        slib->destroy(held_.mix);

        for (System::InstanceId id : {xtra_.mix, old_.mix, oldXtra_.mix}) {
            if (id) autoDestroy(id);
        }
    }

    // (the slots' volumes, the clock and +0x58 are left as they were)
    for (Instance* instance : {&curr_, &next_, &xtra_, &old_, &oldXtra_, &held_}) {
        instance->mix = 0;
        instance->sound = 0;
    }

    heldIdx_ = -1;
    nextIdx_ = -1;
    currIdx_ = -1;
    state_ = kStateIdle;
}

void SnlModifier::apply(f32) {
    // 0x7771C0, while it has its link and SLib is up (SNL::Apply). One routine of the exe, kept whole: the stinger
    // and the old sounds first, then a switch over the state (the held states clean up; the changing states run the
    // clock, the two fades and the hand-over of the next to the current)
    System* slib = system();
    if (!link_ || !slib) return;

    if (xtra_.sound && !slib->playing(xtra_.sound)) {  // the stinger over: destroyed
        slib->destroy(xtra_.sound);
        xtra_.sound = 0;
    }

    oldInstanceFadeOutUpdate();

    switch (state_) {
        case kStatePlaying:
        case kStateStopped:
        case kStateChangeBack:
            instanceClean();
            if (!curr_.sound && !next_.sound && state_ != kStatePlaying) reinit();  // (vt+0x1C)

            if (state_ == kStateChangeBack && curr_.sound) {
                // A change back: the current back in from its volume over f_BackInDelay
                const Transition* transition = link_->transition(u32(currIdx_), u32(oldIdx_));
                if (!transition) {
                    reinit();
                } else {
                    backTime_ += slib->wallTime();

                    if (backTime_ <= transition->backInDelay) {
                        curr_.volume = roundHalfAway(f32(backRate_) * backTime_) + backFrom_;
                        slib->volumeAdd(curr_.sound, curr_.volume);
                    } else {
                        state_ = kStatePlaying;
                    }
                }
            }

            break;
        case kStateWaitingForCue:
        case kStateChanging: {
            f32 dt = slib->wallTime();
            const Transition* transition = link_->transition(u32(currIdx_), u32(nextIdx_));
            if (!transition) {
                reinit();
                break;
            }

            if (state_ == kStateChanging) {
                // Past the fade-out's start, the current's mix stopped to end by itself (transition
                // mode 1 would hold it: not mirrored)
                if (0.0f <= clock_ - transition->fadeOutDelay && curr_.mix && slib->playing(curr_.mix)) {
                    autoDestroy(curr_.mix);
                    curr_.mix = 0;
                }

                clock_ += dt;
            } else {
                // Waiting for the cue (TriggerClockUpdate 0x7782E0, not mirrored: state 2 needs a
                // cue-synchronized transition), the next's and the stinger's delays kept to the clock
                if (nextIdx_ != heldIdx_) {
                    const f32 delay = transition->fadeInDelay - clock_ + dt;
                    if (next_.sound) slib->startDelaySet(next_.sound, delay);
                    if (next_.mix) slib->startDelaySet(next_.mix, delay);
                }

                if (xtra_.sound) slib->startDelaySet(xtra_.sound, transition->xtraSoundDelay - clock_ + dt);
            }

            if (curr_.sound) {
                currInstanceUpdateFadeOutVolume(*transition);

                // Its fade-out over: silenced (+0x1C -10000) and destroyed (mode 1 would hold it)
                const bool fadedOut = transition->fadeOutCurve
                                          ? fadeLength(transition->fadeOutScale, transition->fadeOutCurve) <=
                                                clock_ - transition->fadeOutDelay
                                          : transition->fadeOutDelay <= clock_;

                if (fadedOut) {
                    slib->destroy(curr_.sound);
                    curr_.sound = 0;
                }
            }

            if (next_.sound) nextInstanceUpdateFadeInVolume(*transition);

            if (!curr_.sound) {
                // The next's fade-in over (strictly): it's the current
                const bool fadedIn = transition->fadeInCurve
                                         ? fadeLength(transition->fadeInScale, transition->fadeInCurve) <
                                               clock_ - transition->fadeInDelay
                                         : transition->fadeInDelay < clock_;

                if (fadedIn) {
                    currIdx_ = nextIdx_;
                    nextIdx_ = -1;
                    curr_.sound = next_.sound;
                    curr_.mix = next_.mix;
                    next_.mix = 0;
                    next_.sound = 0;
                    state_ = kStatePlaying;
                }
            }

            break;
        }
        default:
            break;
    }

    allInstanceSetPosition();
}

bool SnlInterface::start(MDF* handle, u32 name) {
    SnlModifier* music = musicOf(handle);

    return music && music->startRq(name) != 0;
}

void SnlInterface::stop(MDF* handle) {
    if (SnlModifier* music = musicOf(handle)) music->stopRq();
}

i32 SnlInterface::statusGet(MDF* handle) {
    // 0x6E58F0: +0x5C or +0x68
    SnlModifier* music = musicOf(handle);

    return music ? music->status() : 0;
}

void SnlInterface::posSet(MDF* handle, const Gear::Vec3* position) {
    if (SnlModifier* music = musicOf(handle); music && position) music->soundPositionSet(*position);
}

SnlLink SnlLink::parse(const LyN::Resource::Resource& resource) {
    // 0x81A1B0 (the serializer's labels are the fields' names)
    resource.expectTag(".sld");
    LyN::Resource::Reader reader(resource.data());
    SnlLink link;

    link.version = reader.readU32();  // u_Version
    if (link.version >= kLinkVersionUnsupported) {
        throw Gear::LoadError(Gear::format(".sld version %u not supported", link.version));
    }

    auto key = [&]() {  // big::RefSerializer
        const size_t keyOffset = reader.pos();
        return resource.keyAt(keyOffset, reader.readU32());
    };

    const u32 count = reader.readU32();  // po_New->mu_EntriesCount
    link.entries.resize(count);

    for (u32 i = 0; i < count; i++) {
        Entry& entry = link.entries[i];
        entry.name = i;
        entry.soundType = reader.readU32();  // u_Type
        entry.sound = key();
        if (link.version >= kLinkVersionMixAndBackDelays) entry.mix = key();  // loaded as a scene mix (type 5)
        if (link.version != 0) entry.name = reader.readU32();                 // po_New->mapt_Entries[i]->u_Name

        entry.transitionIdx.resize(count);  // ...->au_TransitionIdx (0x4EA410: count words)
        for (u32 j = 0; j < count; j++) entry.transitionIdx[j] = reader.readU32();
    }

    const u32 transitionCount = reader.readU32();  // po_New->mu_TransitionCount
    link.transitions.resize(transitionCount);

    for (u32 i = 0; i < transitionCount; i++) {
        Transition& record = link.transitions[i];

        record.userCount = reader.readU16();  // u_UserCount
        if (link.version >= kLinkVersionTransitionMode) {
            record.transitionMode = reader.readU16();  // u_TransitionMode
        }

        record.modeStop = reader.readU16();        // u_ModeStop
        record.trigModulo = reader.readU16();      // u_TrigModulo
        record.trigMarkerName = reader.readU32();  // u_TrigMarkerName
        record.fadeOutCurve = key();               // loaded by 0xB619F0 (a curve)
        if (link.version >= kLinkVersionFadeScales) {
            record.fadeOutScale = reader.readF32();  // f_FadeOutScale
        }

        record.fadeOutDelay = reader.readF32();       // f_FadeOutDelay
        record.syncPositionDelay = reader.readF32();  // f_SyncPositionDelay

        if (link.version >= kLinkVersionMixAndBackDelays) {
            record.backInDelay = reader.readF32();   // f_BackInDelay
            record.backOutDelay = reader.readF32();  // f_BackOutDelay
        }

        record.fadeInCurve = key();
        if (link.version >= kLinkVersionFadeScales) {
            record.fadeInScale = reader.readF32();  // f_FadeInScale
        }

        record.fadeInDelay = reader.readF32();  // f_FadeInDelay

        record.auxPunchCurve = key();
        if (link.version >= kLinkVersionFadeScales) {
            record.auxPunchScale = reader.readF32();  // f_AuxPunchScale
        }

        record.auxPunchDelay = reader.readF32();  // f_AuxPunchDelay

        record.xtraType = reader.readU32();        // u_Type
        record.xtraSound = key();                  // loaded as that type (0x5C4880)
        record.xtraSoundDelay = reader.readF32();  // f_XtraSoundDelay
    }

    // (Versions 1 and 3 to 5 have more after this, which 0x81A1B0 drops; the shipped file is version 6.)
    // (the tail of a version below 6 isn't read: OT-1240)

    // 0x819E00 (BuildEntriesLookup): u_Name -> index. [I] Of two entries of one name the first is
    // kept (the registry's insert 0xB7E6E0 isn't traced; the shipped names are all different)
    for (u32 i = 0; i < count; i++) link.lookup_.emplace(link.entries[i].name, i);

    return link;
}

i32 SnlLink::entryIdx(u32 name) const {
    const auto found = lookup_.find(name);

    return found == lookup_.end() ? -1 : i32(found->second);
}

const SnlLink::Transition* SnlLink::transition(u32 from, u32 to) const {
    // 0x81AE20
    if (from >= entries.size() || to >= entries.size() || from == to) return nullptr;

    const u32 index = entries[from].transitionIdx[to];

    return index < transitions.size() ? &transitions[index] : nullptr;
}

}  // namespace LyN::Sound
