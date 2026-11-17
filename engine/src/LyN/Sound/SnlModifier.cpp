#include "Sound/SnlModifier.h"

#include <cmath>

#include "Gear/Logging/Log.h"
#include "K3D/Curve.h"
#include "K3D/light.h"
#include "Objects/GameObject.h"
#include "Sound/SLib/System/modifier_owner.h"
#include "World/Objects.h"

// SnlModifier (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   SnlModifier.cpp                    (no class of its own)
//   SnlInterface.cpp                   (no class of its own)
//   Link.cpp                           (no class of its own)

namespace LyN::Sound {

namespace {
i32 roundHalfAway(f32 f) { return i32(f <= 0 ? f - 0.5f : f + 0.5f); }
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
    LyN::Resource::Reader r(snl.data());
    const LyN::K3D::ModifierHeader header = LyN::K3D::readModifierHeader(r);
    if (header.mdfVersion == 0) r.readU32();  // u_Version
    const size_t at = r.pos();
    const u32 linkKey = snl.keyAt(at, r.readU32());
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
    if (System* s = system())
        for (const Instance* i : {&curr_, &next_, &held_, &xtra_, &old_, &oldXtra_}) {
            s->destroy(i->sound);
            s->destroy(i->mix);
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
    System* s = system();
    if (!s) return 0;
    PlayParams p;
    p.deferred = (playFlags_ & 0x20) != 0;
    p.owner = modifierOwner(this);
    p.positioned = true;
    p.position = position_;
    if (!key) return hole ? s->playHole(1.0f, true, p) : 0;

    return s->play(key, type, p);
}

void SnlModifier::instanceDestroy(Instance& i) {
    // 0x777C70: the sound destroyed (SLib vt+8), its mix stopped to end by itself (0x777840)
    if (!i.sound) return;
    if (System* s = system()) s->destroy(i.sound);
    i.sound = 0;
    if (i.mix) autoDestroy(i.mix);
    i.mix = 0;
    i.volume = 0;
}

void SnlModifier::instanceStop(Instance& i) {
    // 0x777D10: a playing sound's stop (its vt+8: its fade-out inserts; it stays in the slot until
    // Instance_Clean finds it over), its mix stopped to end by itself
    System* s = system();
    if (!i.sound || !s || !s->playing(i.sound)) return;
    s->stop(i.sound);
    if (i.mix) autoDestroy(i.mix);
    i.mix = 0;
}

void SnlModifier::autoDestroy(System::InstanceId id) {
    // 0x777840: SLib vt+0xC(instance, 0, 1) (0x5C1C80): its callback dropped, destroyed once it's
    // over (+4 | 0x10000000), stopped (its vt+8: a scene mix fades out over its curve)
    if (System* s = system()) s->stop(id);
}

Millibel SnlModifier::volumeGet(f32 t, f32 scale, u32 curveKey, bool* done) const {
    // 0x778C20: x = t / scale (t without a scale) within the curve's range, round(curve(x) x 100)
    System* s = system();
    const auto c = (curveKey && s) ? s->curve(curveKey) : nullptr;
    bool over = true;
    Millibel mb = 0;

    if (c) {
        if (scale != 0.0f) t = t / scale;
        over = false;
        if (t < c->minX) {
            t = c->minX;
        } else if (c->maxX < t) {
            over = true;
            t = c->maxX;
        }

        mb = roundHalfAway(c->evaluate(t) * 100.0f);
    }

    if (done) *done = over;
    return mb;
}

f32 SnlModifier::fadeLength(f32 scale, u32 curveKey) const {
    if (scale != 0.0f) return scale;
    System* s = system();
    const auto c = s ? s->curve(curveKey) : nullptr;
    return c ? c->maxX : 0.0f;
}

f32 SnlModifier::initTriggerClock(const Transition& t) {
    // 0x7786A0: u_ModeStop 1 waits for the current wave's next cue (of u_TrigMarkerName, every
    // u_TrigModulo-th), 2 for its end: the clock starts that far before 0 (the sample position
    // against the cue's, over the rate), no earlier than min(f_XtraSoundDelay, f_FadeInDelay);
    // 0 starts at once. [I] Only 0 is mirrored: every shipped transition has u_ModeStop 0
    // (docs/deviations.md T177)
    // (a mode stop other than 0 changes at once: OT-0565, OT-0587)
    static_cast<void>(t);

    return 0.0f;
}

void SnlModifier::nextInstancePlay(u32 idx) {
    // 0x777D70: the entry's sound (a hole without one) and its mix, both delayed to the transition's
    // f_FadeInDelay from the clock (0x5D5820)
    const Transition* t = link_->transition(u32(currIdx_), idx);
    if (!t) return;
    const f32 delay = t->fadeInDelay - clock_;
    const SnlLink::Entry& e = link_->entries[idx];
    next_.sound = instancePlay(e.soundType, e.sound, true);
    next_.volume = 0;
    System* s = system();

    // (0x5D55A0(1, 1): the instance's cue tracking, +4 | 0x80, which only the cue-synchronized
    // transitions read: [I] not mirrored, T177)
    if (next_.sound && s) s->startDelaySet(next_.sound, delay);
    if (e.mix) {
        next_.mix = instancePlay(u32(SlibType::SceneMix), e.mix, false);
        if (next_.mix && s) s->startDelaySet(next_.mix, delay);
    }
}

void SnlModifier::xtraInstancePlay(u32 idx) {
    // 0x778610: the transition's stinger (u_Type, +0x3C), delayed to its f_XtraSoundDelay from the
    // clock. The slot is written over: a stinger still playing plays on, out of the slot
    const Transition* t = link_->transition(u32(currIdx_), idx);
    if (!t || !t->xtraSound) return;
    xtra_.sound = instancePlay(t->xtraType, t->xtraSound, false);
    if (xtra_.sound)
        if (System* s = system()) s->startDelaySet(xtra_.sound, t->xtraSoundDelay - clock_);
}

void SnlModifier::currInstanceUpdateFadeOutVolume(const Transition& t) {
    // 0x7779F0: the current's fade-out at the clock (its +0x24, every frame). Its aux sends get the
    // f_AuxPunch curve's volume (the set instance's +0x150..+0x15C): [I] not mirrored, no shipped
    // transition has that curve (T177)
    if (!curr_.sound) return;
    curr_.volume = volumeGet(clock_ - t.fadeOutDelay, t.fadeOutScale, t.fadeOutCurve);
    if (System* s = system()) s->volumeAdd(curr_.sound, curr_.volume);
}

void SnlModifier::nextInstanceUpdateFadeInVolume(const Transition& t) {
    // 0x777F40: the next's fade-in at the clock
    if (!next_.sound) return;
    next_.volume = volumeGet(clock_ - t.fadeInDelay, t.fadeInScale, t.fadeInCurve);
    if (System* s = system()) s->volumeAdd(next_.sound, next_.volume);
}

void SnlModifier::updateVolume(const Transition& t) {
    // 0x7785D0
    if (curr_.sound) currInstanceUpdateFadeOutVolume(t);
    if (next_.sound) nextInstanceUpdateFadeInVolume(t);
}

void SnlModifier::oldInstanceInit(u32 idx) {
    // 0x7781B0: a start while changing. Back to the current entry: the next becomes the old; another:
    // the current becomes the old, the next the current. The stinger becomes the old one's
    if (i32(idx) == currIdx_) {
        old_ = next_;
        next_.sound = next_.mix = 0;
        oldIdx_ = nextIdx_;
        nextIdx_ = -1;
    } else {
        old_ = curr_;
        oldIdx_ = currIdx_;
        curr_ = next_;
        currIdx_ = nextIdx_;
        next_.sound = next_.mix = 0;
        nextIdx_ = -1;
    }

    oldXtra_.sound = xtra_.sound;
    oldXtra_.volume = xtra_.volume;
    xtra_.sound = 0;
}

void SnlModifier::crossBackVolumeInit(const Transition* t) {
    // 0x777870: the old fades from its volume to -10000 over f_BackOutDelay (0: destroyed at the next
    // apply), the current back from its volume to 0 over f_BackInDelay
    oldTime_ = 0;
    if (old_.sound)
        oldRate_ = (!t || t->backOutDelay == 0.0f) ? 0 : roundHalfAway(f32(-10000 - old_.volume) / t->backOutDelay);
    backTime_ = 0;
    if (curr_.sound) {
        if (!t || t->backInDelay == 0.0f) {
            backRate_ = 0;
        } else {
            backFrom_ = curr_.volume;
            backRate_ = -roundHalfAway(f32(curr_.volume) / t->backInDelay);
        }
    }
}

void SnlModifier::oldInstanceFadeOutUpdate() {
    // 0x777FC0: the old and its stinger fade out by +0x84 a second from their volume; one whose last
    // committed volume (+0x128) is below -9999, or without a rate, is destroyed
    System* s = system();
    if (!s || (!old_.sound && !oldXtra_.sound)) return;
    oldTime_ += s->wallTime();
    for (Instance* i : {&old_, &oldXtra_}) {
        if (!i->sound) continue;
        if (s->committedVolume(i->sound) < -9999 || oldRate_ == 0) {
            instanceDestroy(*i);
        } else {
            s->volumeAdd(i->sound, roundHalfAway(f32(oldRate_) * oldTime_) + i->volume);
        }
    }
}

void SnlModifier::instanceClean() {
    // 0x777B60: the next's and the current's sound and mix that are over (0x5C2940) destroyed
    System* s = system();
    if (!s) return;
    for (System::InstanceId* id : {&next_.sound, &next_.mix, &curr_.sound, &curr_.mix}) {
        if (*id && !s->playing(*id)) {
            s->destroy(*id);
            *id = 0;
        }
    }
}

void SnlModifier::allInstanceSetPosition() {
    // 0x777090: every instance at +0xB8 (its vt+0x1C); the stinger's only while it's in SLib's lists
    System* s = system();
    if (!s) return;
    for (System::InstanceId id : {next_.sound, curr_.sound, xtra_.sound, old_.sound, oldXtra_.sound, held_.sound})
        if (id) s->setPosition(id, position_);
}

void SnlModifier::soundPositionSet(const Gear::Vec3& position) {
    // 0x762DC0
    position_ = position;
    allInstanceSetPosition();
}

System::InstanceId SnlModifier::startRq(u32 name) {
    // 0x778D20
    if (!link_) return 0;
    const i32 found = link_->entryIdx(name);
    const u32 idx = u32(found);  // -1: past the last
    if (idx >= link_->entries.size()) return 0;
    const SnlLink::Entry& e = link_->entries[idx];
    switch (state_) {
        case 0:
        case 4: {
            // From silence: the entry's sound (a hole without one) and its mix, at once
            instanceDestroy(curr_);
            instanceDestroy(next_);
            curr_.sound = instancePlay(e.soundType, e.sound, true);
            if (!curr_.sound) return 0;
            if (e.mix) curr_.mix = instancePlay(u32(SlibType::SceneMix), e.mix, false);

            // (0x5D55A0(1, 1): the cue tracking, not mirrored)
            currIdx_ = i32(idx);
            clock_ = 0;
            nextIdx_ = -1;
            state_ = 1;

            return curr_.sound;
        }
        case 1:
        case 5: {
            const Transition* t = link_->transition(u32(currIdx_), idx);
            if (!t) {
                // The entry playing (or none): nothing; in a change back with nothing left, a start
                // from silence (whose instance isn't returned)
                if (state_ == 5 && !next_.sound && !curr_.sound) {
                    state_ = 0;
                    startRq(e.name);
                }

                return 0;
            }

            instanceDestroy(next_);
            clock_ = initTriggerClock(*t);
            const Transition* back = link_->transition(idx, u32(currIdx_));
            if (!held_.sound || !back || back->transitionMode != 1) {
                instanceDestroy(held_);
                heldIdx_ = -1;
                nextInstancePlay(idx);
            } else {
                // NextInstance_Resume (0x777E70): the held sound taken back. [I] Transition mode 1
                // isn't mirrored (no shipped transition has it), so nothing is ever held (T177)
            }

            if (!next_.sound) return 0;
            nextIdx_ = i32(idx);
            xtraInstancePlay(idx);
            updateVolume(*t);
            state_ = clock_ >= 0.0f ? 3 : 2;

            return next_.sound;
        }
        case 2:
        case 3:
            // A start while changing: the changes' old ones dropped, the change taken as done or
            // reversed (0x7781B0), the old fading out (0x777870), then the start from there
            instanceDestroy(old_);
            instanceDestroy(oldXtra_);
            oldInstanceInit(idx);
            crossBackVolumeInit(link_->transition(u32(currIdx_), u32(oldIdx_)));
            state_ = 5;

            return startRq(e.name);
        default:
            state_ = 0;
            return 0;
    }
}

void SnlModifier::stopRq() {
    // 0x779090
    currIdx_ = nextIdx_ = heldIdx_ = -1;
    if (!link_ || state_ == 4 || state_ == 0) return;
    instanceStop(curr_);
    instanceStop(next_);
    instanceStop(held_);
    instanceDestroy(xtra_);
    instanceDestroy(old_);
    instanceDestroy(oldXtra_);
    oldRate_ = 0;
    state_ = 4;
}

void SnlModifier::reinit() {
    // 0x7629D0 (after the modifier's own, 0x63EBC0): the sounds still in SLib's lists destroyed
    // (SLib vt+8: the current's, the next's, the held one's, the stinger, the old and its stinger,
    // and the held one's mix), the other mixes stopped to end by themselves (0x777840); every slot
    // cleared, the entries -1, the state 0
    if (System* s = system()) {
        for (System::InstanceId id : {curr_.sound, next_.sound, held_.sound, xtra_.sound, old_.sound, oldXtra_.sound})
            s->destroy(id);
        for (System::InstanceId id : {curr_.mix, next_.mix})
            if (id) autoDestroy(id);
        s->destroy(held_.mix);
        for (System::InstanceId id : {xtra_.mix, old_.mix, oldXtra_.mix})
            if (id) autoDestroy(id);
    }

    // (the slots' volumes, the clock and +0x58 are left as they were)
    for (Instance* i : {&curr_, &next_, &xtra_, &old_, &oldXtra_, &held_}) i->sound = i->mix = 0;
    currIdx_ = nextIdx_ = heldIdx_ = -1;
    state_ = 0;
}

void SnlModifier::apply(f32) {
    // 0x7771C0, while it has its link and SLib is up
    System* s = system();
    if (!link_ || !s) return;
    if (xtra_.sound && !s->playing(xtra_.sound)) {  // the stinger over: destroyed
        s->destroy(xtra_.sound);
        xtra_.sound = 0;
    }

    oldInstanceFadeOutUpdate();
    switch (state_) {
        case 1:
        case 4:
        case 5:
            instanceClean();
            if (!curr_.sound && !next_.sound && state_ != 1) reinit();  // (vt+0x1C)
            if (state_ == 5 && curr_.sound) {
                // A change back: the current back in from its volume over f_BackInDelay
                const Transition* t = link_->transition(u32(currIdx_), u32(oldIdx_));
                if (!t) {
                    reinit();
                } else {
                    backTime_ += s->wallTime();
                    if (backTime_ <= t->backInDelay) {
                        curr_.volume = roundHalfAway(f32(backRate_) * backTime_) + backFrom_;
                        s->volumeAdd(curr_.sound, curr_.volume);
                    } else {
                        state_ = 1;
                    }
                }
            }

            break;
        case 2:
        case 3: {
            f32 dt = s->wallTime();
            const Transition* t = link_->transition(u32(currIdx_), u32(nextIdx_));
            if (!t) {
                reinit();
                break;
            }

            if (state_ == 3) {
                // Past the fade-out's start, the current's mix stopped to end by itself (transition
                // mode 1 would hold it: not mirrored)
                if (0.0f <= clock_ - t->fadeOutDelay && curr_.mix && s->playing(curr_.mix)) {
                    autoDestroy(curr_.mix);
                    curr_.mix = 0;
                }

                clock_ += dt;
            } else {
                // Waiting for the cue (TriggerClockUpdate 0x7782E0, not mirrored: state 2 needs a
                // cue-synchronized transition), the next's and the stinger's delays kept to the clock
                if (nextIdx_ != heldIdx_) {
                    const f32 delay = t->fadeInDelay - clock_ + dt;
                    if (next_.sound) s->startDelaySet(next_.sound, delay);
                    if (next_.mix) s->startDelaySet(next_.mix, delay);
                }

                if (xtra_.sound) s->startDelaySet(xtra_.sound, t->xtraSoundDelay - clock_ + dt);
            }

            if (curr_.sound) {
                currInstanceUpdateFadeOutVolume(*t);

                // Its fade-out over: silenced (+0x1C -10000) and destroyed (mode 1 would hold it)
                const bool over = t->fadeOutCurve
                                      ? fadeLength(t->fadeOutScale, t->fadeOutCurve) <= clock_ - t->fadeOutDelay
                                      : t->fadeOutDelay <= clock_;

                if (over) {
                    s->destroy(curr_.sound);
                    curr_.sound = 0;
                }
            }

            if (next_.sound) nextInstanceUpdateFadeInVolume(*t);
            if (!curr_.sound) {
                // The next's fade-in over (strictly): it's the current
                const bool in = t->fadeInCurve ? fadeLength(t->fadeInScale, t->fadeInCurve) < clock_ - t->fadeInDelay
                                               : t->fadeInDelay < clock_;
                if (in) {
                    currIdx_ = nextIdx_;
                    nextIdx_ = -1;
                    curr_.sound = next_.sound;
                    curr_.mix = next_.mix;
                    next_.sound = next_.mix = 0;
                    state_ = 1;
                }
            }

            break;
        }
        default:
            break;
    }

    allInstanceSetPosition();
}

namespace {
SnlModifier* music(MDF* handle) { return LyN::Objects::modifierOf<SnlModifier>(handle, kComponentMusic); }
}  // namespace

bool SnlInterface::start(MDF* snl, u32 name) {
    SnlModifier* m = music(snl);
    return m && m->startRq(name) != 0;
}

void SnlInterface::stop(MDF* snl) {
    if (SnlModifier* m = music(snl)) m->stopRq();
}

i32 SnlInterface::statusGet(MDF* snl) {
    // 0x6E58F0: +0x5C or +0x68
    SnlModifier* m = music(snl);
    return m ? m->status() : 0;
}

void SnlInterface::posSet(MDF* snl, const Gear::Vec3* position) {
    if (SnlModifier* m = music(snl); m && position) m->soundPositionSet(*position);
}

SnlLink SnlLink::parse(const LyN::Resource::Resource& resource) {
    // 0x81A1B0 (the serializer's labels are the fields' names)
    resource.expectTag(".sld");
    LyN::Resource::Reader r(resource.data());
    SnlLink l;
    l.version = r.readU32();  // u_Version
    if (l.version >= 7) throw Gear::LoadError(Gear::format(".sld version %u not supported", l.version));
    auto key = [&]() {  // big::RefSerializer
        const size_t at = r.pos();
        return resource.keyAt(at, r.readU32());
    };

    const u32 count = r.readU32();  // po_New->mu_EntriesCount
    l.entries.resize(count);
    for (u32 i = 0; i < count; i++) {
        Entry& e = l.entries[i];
        e.name = i;
        e.soundType = r.readU32();  // u_Type
        e.sound = key();
        if (l.version >= 5) e.mix = key();  // loaded as a scene mix (type 5)
        if (l.version != 0) e.name = r.readU32();  // po_New->mapt_Entries[i]->u_Name
        e.transitionIdx.resize(count);         // ...->au_TransitionIdx (0x4EA410: count words)
        for (u32 j = 0; j < count; j++) e.transitionIdx[j] = r.readU32();
    }

    const u32 transitions = r.readU32();  // po_New->mu_TransitionCount
    l.transitions.resize(transitions);
    for (u32 i = 0; i < transitions; i++) {
        Transition& t = l.transitions[i];
        t.userCount = r.readU16();  // u_UserCount
        if (l.version >= 6) t.transitionMode = r.readU16();  // u_TransitionMode
        t.modeStop = r.readU16();         // u_ModeStop
        t.trigModulo = r.readU16();       // u_TrigModulo
        t.trigMarkerName = r.readU32();   // u_TrigMarkerName
        t.fadeOutCurve = key();           // loaded by 0xB619F0 (a curve)
        if (l.version >= 4) t.fadeOutScale = r.readF32();  // f_FadeOutScale
        t.fadeOutDelay = r.readF32();     // f_FadeOutDelay
        t.syncPositionDelay = r.readF32();  // f_SyncPositionDelay
        if (l.version >= 5) {
            t.backInDelay = r.readF32();  // f_BackInDelay
            t.backOutDelay = r.readF32(); // f_BackOutDelay
        }

        t.fadeInCurve = key();
        if (l.version >= 4) t.fadeInScale = r.readF32();  // f_FadeInScale
        t.fadeInDelay = r.readF32();      // f_FadeInDelay
        t.auxPunchCurve = key();
        if (l.version >= 4) t.auxPunchScale = r.readF32();  // f_AuxPunchScale
        t.auxPunchDelay = r.readF32();    // f_AuxPunchDelay
        t.xtraType = r.readU32();         // u_Type
        t.xtraSound = key();              // loaded as that type (0x5C4880)
        t.xtraSoundDelay = r.readF32();   // f_XtraSoundDelay
    }

    // (Versions 1 and 3 to 5 have more after this, which 0x81A1B0 drops; the shipped file is version 6.)
    // (the tail of a version below 6 isn't read: OT-1240)

    // 0x819E00 (BuildEntriesLookup): u_Name -> index. [I] Of two entries of one name the first is
    // kept (the registry's insert 0xB7E6E0 isn't traced; the shipped names are all different)
    for (u32 i = 0; i < count; i++) l.lookup_.emplace(l.entries[i].name, i);
    return l;
}

i32 SnlLink::entryIdx(u32 name) const {
    const auto it = lookup_.find(name);
    return it == lookup_.end() ? -1 : i32(it->second);
}

const SnlLink::Transition* SnlLink::transition(u32 from, u32 to) const {
    // 0x81AE20
    if (from >= entries.size() || to >= entries.size() || from == to) return nullptr;
    const u32 index = entries[from].transitionIdx[to];
    return index < transitions.size() ? &transitions[index] : nullptr;
}

}  // namespace LyN::Sound
