#include "Sound/SLib/SlibAI.h"

#include <algorithm>

#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"
#include "Objects/GameObject.h"
#include "Objects/ObjectModifier.h"
#include "Sound/SLib/Resources/Wave.h"
#include "Sound/SLib/System/SLibSystem.h"

// The engine's slib::ai: the gamecode's calls into SLib (Abi/SoundInterfaces.h, the exe's slib::ai_Implementation 0xD20FB0) over
// the sound system. Each method cites the exe routine it mirrors; the "SPY:" lines of the script sound natives are
// written under ZD_SND_LOG. Not merged with another file (no "Was:" line).
// Docs: docs/formats/sound.md (the gamecode's interface).

namespace LyN::Sound {

namespace {

// The exe's "SPY:" lines of the script sound natives (the PC build's slib::ai wrappers call a sink that is empty in
// retail, FUN_00403CA0): written here under ZD_SND_LOG, the one switch of the sound trace ([I]). A native whose line
// isn't written has no counterpart in this interface (SND_InstanceInsertActivate 1536, SightSet 1540, BankingSet 1541,
// HorizonSet 1542, the seek time 1554: the natives are not implemented, OT-1228).
bool spy() { return Gear::traceOn(Gear::Channel::Sound); }

// A kit is its instances' switch owner (SLib's instance +0x14C)
Owner ownerOf(MDF* kit) { return modifierOwner(LyN::Objects::Modifier::from(kit)); }

// The coded line numbers of the "SPY:" lines (the exe's own numbering: 1536, 1540 to 1542 and 1554 are the natives that
// have no line here, see spy())
constexpr int kSpyCodeSndPlay = 1532;             // 0xC330A7
constexpr int kSpyCodeSndInstanceStop = 1535;     // 0xC32D6E
constexpr int kSpyCodeSndInstanceParamSet = 1537; // 0xC32BC5
constexpr int kSpyCodeSndInstanceOwnerSet = 1538; // 0xC32B3F
constexpr int kSpyCodeSndInstancePosSet = 1539;   // 0xC32C54
constexpr int kSpyCodeSndInstancePause = 1555;    // 0xC3295E
constexpr int kSpyCodeSndInstanceResume = 1556;   // 0xC32A1E

// switchSet (0xC32510) takes a variable under this
constexpr u32 kSwitchVariableLimit = 0xFF;

// instanceParamSet (0xC32B90): the ids 0x6E to 0x7D are the instance's own parameters
constexpr u32 kInstanceParamFirst = 0x6E;
constexpr u32 kInstanceParamCount = 0x10;

// The SLib type of a multi-player (a sound set is 3, a scene mix 5, a micro 6)
constexpr u32 kSlibTypeMultiPlayer = 7;

// The merge's flags (0xC33120 -> 0x5D4E80): bit 0, the source's item wins over the target's
constexpr u32 kMergeSourceWins = 1;

}  // namespace

void SlibAi::switchSet(MDF* owner, i32 variable, i32 value) {
    // 0xC32510: with a switch manager (SLib +0x1814) and a variable under 0xFF
    if (!system_ || u32(variable) >= kSwitchVariableLimit) return;

    system_->setSwitch(ownerOf(owner), u32(variable), u32(value));
}

i32 SlibAi::play(const SLibSound* sound, u32 flags, MDF* owner) {
    // 0xC33040: the resource's play parameters with the kit as the switch owner (vt+0x10), played
    // by SLib (vt+4) with the flags the game's give (bit 2 SLib's 0x20, bit 8 -> 4, bit 4 -> 1, no bit 1 -> 2, bit 0x20 ->
    // 0x10) and always 0x20, the instance's handle: the start waits for SLib's next update (SA-035), so the follow that
    // comes after the play (SND_Play, the kit helper) joins no keyed probe. [I] The other flags aren't mirrored (the
    // game's calls pass only bits 1 and 2: no looping, no destroy-on-end handle), and the position is the kit's
    // object's until something makes the instance follow it (vt+0x90).
    if (!system_ || !sound) return 0;

    const auto* item = reinterpret_cast<const Bank::Item*>(sound);
    PlayParams params;
    params.deferred = true;  // 0xC33040: flags | 0x20
    params.owner = ownerOf(owner);
    if (const LyN::Objects::Modifier* kit = LyN::Objects::Modifier::from(owner); kit && kit->owner()) {
        params.positioned = true;
        params.position = kit->owner()->posGet();
    }

    const System::InstanceId id = system_->play(item->key, item->type, params);
    if (const LyN::Objects::Modifier* kit = LyN::Objects::Modifier::from(owner); id && kit && kit->owner())
        if (const u32 falloff = falloffOf(kit->owner())) system_->falloffSet(id, falloff);  // ours (co-op)
    if (id && spy()) Gear::logCoded("Sound", Gear::Severity::Msg, kSpyCodeSndPlay, "SPY:\tSCR SND_Play.");  // 0xC330A7
    if (id) started_.push_back(id);

    return i32(id);
}

void SlibAi::instanceParamSet(i32 instance, u32 id, f32 value) {
    // 0xC32B90: the ids 0x6E to 0x7D are the instance's own parameters, the line is written before the set (0xC32BC5)
    if (system_ && id - kInstanceParamFirst < kInstanceParamCount && spy())
        Gear::logCoded("Sound", Gear::Severity::Msg, kSpyCodeSndInstanceParamSet,
                       "SPY:\tSCR SND_InstanceParamSet idx=%d val=%.3f.", int(id) - int(kInstanceParamFirst),
                       double(value));

    if (system_) system_->setParam(System::InstanceId(instance), id, value);
}

void SlibAi::instanceOwnerSet(i32 instance, OBJ* object, i32 position, i32 orientation, i32 mode) {
    // 0xC32AF0: the instance's localizer takes the object for its position and orientation (the
    // instance's vt+0x2C). [I] The engine moves a following instance to the object each frame
    // (update); the orientation and the mode aren't mirrored.
    if (!system_ || !object || !instance || !position) return;
    if (LyN::Objects::GameObject::from(object)->destroyed) return;  // (+0x18 & 2: the exe reports it, 0xE)

    // 0xC32B3F: the exe passes a literal 0 for the key
    if (spy())
        Gear::logCoded("Sound", Gear::Severity::Msg, kSpyCodeSndInstanceOwnerSet,
                       "SPY:\tSCR SND_InstanceOwnerSet $k%08X.", 0u);

    system_->trackObject(System::InstanceId(instance), LyN::Objects::GameObject::from(object));
    if (const u32 falloff = falloffOf(LyN::Objects::GameObject::from(object)))
        system_->falloffSet(System::InstanceId(instance), falloff);  // ours (co-op)
    system_->followObject(System::InstanceId(instance), LyN::Objects::GameObject::from(object),
                          LyN::Objects::GameObject::from(object)->ref(), u32(mode),
                          position != 0);  // the instance's +0x84 (vt+0x2C's first argument)

    // (the instance's position object and bone, 0x5D5700: the object when the position is not asked for, or the bone)
    following_.push_back({System::InstanceId(instance), LyN::Objects::GameObject::from(object)->ref(), u32(mode)});
}

f32 SlibAi::soundDurationGet(const SLibSound* sound) {
    // 0xC323A0: the sound's wave's frames over its rate, 0 without a sound or a wave
    const auto* item = reinterpret_cast<const Bank::Item*>(sound);

    return system_ && item ? system_->duration(item->key, item->type) : 0.0f;
}

void SlibAi::instancePause(i32 instance) {
    // 0xC32950: the instance (0x5C4C70) flagged 0x800 (0x5D5470); the line is written whatever the instance (0xC3295E)
    if (spy()) Gear::logCoded("Sound", Gear::Severity::Msg, kSpyCodeSndInstancePause, "SPY:\tSCR SND_InstancePause.");
    if (system_) system_->pause(System::InstanceId(instance));
}

void SlibAi::instanceResume(i32 instance) {
    // 0xC32A10: the flag cleared (0x5D5930); the line is written whatever the instance (0xC32A1E)
    if (spy()) Gear::logCoded("Sound", Gear::Severity::Msg, kSpyCodeSndInstanceResume, "SPY:\tSCR SND_InstanceResume.");
    if (system_) system_->resume(System::InstanceId(instance));
}

void SlibAi::emitterRegister(OBJ* object, u32 bone) {
    // 0xC33640 -> 0x5CD200 (the registry of the environment part, +0x181C: the keyed probes' table)
    if (!system_ || !object) return;

    LyN::Objects::GameObject* gameObject = LyN::Objects::GameObject::from(object);
    system_->keyedWarm(gameObject, bone, gameObject->ref());
}

void SlibAi::instancePosSet(i32 instance, const Gear::Vec3* position) {
    // 0xC32C10: the instance's position (its vt+0x1C), which ends its following of an object (0x5D58A0 clears the
    // position object, 0x5C8370 the keyed probe)
    if (!system_ || !position) return;

    if (spy())  // 0xC32C54
        Gear::logCoded("Sound", Gear::Severity::Msg, kSpyCodeSndInstancePosSet,
                       "SPY:\tSCR SND_InstancePosSet (%.3f:%.3f:%.3f).", double(position->x), double(position->y),
                       double(position->z));

    following_.erase(
        std::remove_if(following_.begin(), following_.end(),
                       [&](const Following& following) { return following.instance == System::InstanceId(instance); }),
        following_.end());
    system_->setPosition(System::InstanceId(instance), *position);
}

u32 SlibAi::falloffOf(const LyN::Objects::GameObject* object) const {
    for (const auto& [marked, setKey] : falloffObjects_)
        if (marked == object) return setKey;

    return 0;
}

void SlibAi::objectFalloffSet(OBJ* object, u32 setKey) {
    // Ours (co-op, docs/after-finishing/coop.md 12.44): another player's body's sounds, heard by distance
    if (!object) return;

    const LyN::Objects::GameObject* gameObject = LyN::Objects::GameObject::from(object);
    std::erase_if(falloffObjects_, [&](const auto& entry) { return entry.first == gameObject; });
    if (setKey) falloffObjects_.push_back({gameObject, setKey});
}

void SlibAi::instanceFalloffSet(i32 instance, u32 setKey) {
    // Ours (co-op): one instance's (another player's voice)
    if (system_ && instance) system_->falloffSet(System::InstanceId(instance), setKey);
}

const SLibSound* SlibAi::bankItemGet(const SnkBank* bank, u32 item) {
    // 0xC33180: item `item` of the bank, none past its end or for an empty slot
    const auto* bankData = reinterpret_cast<const Bank*>(bank);
    if (!bankData || item >= bankData->items.size() || !bankData->items[item].key) return nullptr;

    return reinterpret_cast<const SLibSound*>(&bankData->items[item]);
}

const SnkBank* SlibAi::bankMerge(const SnkBank* target, const SnkBank* source, u32 flags) {
    // 0xC33120 -> 0x5D4E80: the flags' bit 0 and bit 1 (as 4); both banks needed, the target at least as long
    // as the source
    const auto* targetBank = reinterpret_cast<const Bank*>(target);
    const auto* sourceBank = reinterpret_cast<const Bank*>(source);
    if (!targetBank || !sourceBank || targetBank->items.size() < sourceBank->items.size()) return nullptr;

    auto merged = std::make_unique<Bank>(*targetBank);
    for (size_t i = 0; i < sourceBank->items.size(); i++) {
        if (sourceBank->items[i].key == 0) continue;

        // Bit 0 set: the source's item wins; clear: only where the target has none
        if ((flags & kMergeSourceWins) != 0 || merged->items[i].key == 0) merged->items[i] = sourceBank->items[i];
    }

    mergedBanks_.push_back(std::move(merged));

    return reinterpret_cast<const SnkBank*>(mergedBanks_.back().get());
}

void SlibAi::listenerPositionSet(u32 listener, const Gear::Vec3* position) {
    // 0xC333E0 -> 0x5E1010 (listener below 16). [I] SLib's +0x1808 taken as set
    if (listener >= kListenerCount || !position) return;

    listeners_[listener].position = *position;
    listeners_[listener].positionFixed = true;
}

void SlibAi::listenerObjectSet(u32 listener, OBJ* object) {
    // 0xC333C0 -> 0x5E0FA0 (listener below 16): the object for its position and orientation
    if (listener >= kListenerCount) return;

    listeners_[listener].object = object;
    listeners_[listener].positionFixed = false;
}

i32 SlibAi::switchVariableGet(const SLibSound* sound) const {
    // vt+0x38 (0xC32400): a multi-player's (SLib type 7) switch variable (0x5EB9D0), else −1
    const auto* item = reinterpret_cast<const Bank::Item*>(sound);
    if (!system_ || !item || item->type != kSlibTypeMultiPlayer) return -1;

    const std::shared_ptr<const MultiPlayer> multiPlayer = system_->multiPlayer(item->key);

    return multiPlayer ? i32(multiPlayer->variable) : -1;
}

void SlibAi::stop(const SLibSound* sound, OBJ* owner) {
    // 0xC32280: the live instances that play the sound and follow `owner` (an instance this
    // interface made follow an object, following_; else none) asked to stop
    const auto* item = reinterpret_cast<const Bank::Item*>(sound);
    if (!system_ || !item) return;

    const LyN::Objects::GameObject* wanted = owner ? LyN::Objects::GameObject::from(owner) : nullptr;
    for (const System::InstanceId id : system_->instances(item->key)) {
        const LyN::Objects::GameObject* follows = nullptr;
        for (const Following& following : following_)
            if (following.instance == id) follows = LyN::Objects::GameObject::resolve(following.object);

        if (follows == wanted) system_->stop(id);
    }
}

i64 SlibAi::state(i32 instance) const { return system_ && system_->playing(System::InstanceId(instance)) ? 1 : 0; }

void SlibAi::stop(i32 instance) {
    // 0xC32D60: the line is written whatever the instance (0xC32D6E), then the instance flagged 2 (0x5D5560)
    if (spy()) Gear::logCoded("Sound", Gear::Severity::Msg, kSpyCodeSndInstanceStop, "SPY:\tSCR SND_InstanceStop.");
    if (system_) system_->stop(System::InstanceId(instance));
}

void SlibAi::update() {
    if (!system_) return;

    following_.erase(std::remove_if(following_.begin(), following_.end(),
                                    [&](const Following& following) {
                                        return !system_->playing(following.instance) ||
                                               !LyN::Objects::GameObject::resolve(following.object);
                                    }),
                     following_.end());

    // 0x5D6220: the place of the instance's position object (0x5CD8E0: its bone's, when it has the bone)
    for (const Following& following : following_) {
        Gear::Vec3 where;

        // else it stays
        if (system_->objectPoint(following.object, following.bone, where))
            system_->followPosition(following.instance, where);
    }
}

}  // namespace LyN::Sound
