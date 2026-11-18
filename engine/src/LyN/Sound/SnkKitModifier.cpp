#include "Sound/SnkKitModifier.h"

#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"
#include "Objects/ObjectModifier.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "Sound/SoundWorld.h"

// The run-time sound kit modifier and the engine's snk::Interface.
//   KitModifier   load reads the .skm (parseSoundKit); the apply and the unload hand the kit's player to the sound
//                 world (SoundWorld::kitApply, kitApplyChanged, kitPlayerRelease), which steps it.
//   SnkInterface  0x6E5C40: the kit's bank of an index, by way of the sound system's bank cache.
// Was: kit_modifier.cpp (KitModifier), SnkInterface.cpp (SnkInterface).
// Docs: docs/formats/sound.md (the sound kit and its player).

namespace LyN::Sound {

namespace {

// +0x18 of a run-time object: the inactive bit (the object's sector went inactive, 0x632E70; KitPlayer::sectorOff)
constexpr u32 kObjectFlagSectorOff = 0x10000;

}  // namespace

std::unique_ptr<KitModifier> KitModifier::load(const LyN::BigFile::Library& library, u32 skmKey, u32 objectKey) {
    auto bytes = library.read(skmKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", skmKey));

    return std::make_unique<KitModifier>(skmKey, objectKey, parseSoundKit(LyN::Resource::Resource(std::move(*bytes))));
}

KitModifier::~KitModifier() {
    // 0x75F140 (vt+0x10) -> 0x8138E0: the instances of the player's list destroyed. Without a sound world there are
    // none (the world made them) or the sound system is gone
    if (player_)
        if (SoundWorld* world = SoundWorld::active()) world->kitPlayerRelease(*player_);
}

void KitModifier::applyChanged(bool applies, bool flag) {
    // ZOMBI.exe 0x75EFC0, the sound-kit modifier's vtable +0x9C.
    if (!owner()) return;
    if (flag && !(owner()->control & LyN::Objects::GameObject::kControlApplied)) return;
    if (!flag && (owner()->flags & kObjectFlagSectorOff)) return;

    if (SoundWorld* world = SoundWorld::active()) world->kitApplyChanged(*this, applies, flag);
}

void KitModifier::apply(f32 dt) {
    // 0x6E0240 (vt+0x38), run by the object pass (0x63D530) for the applied modifiers of an applied object
    if (SoundWorld* world = SoundWorld::active()) world->kitApply(*this, dt);
}

const SnkBank* SnkInterface::kitBankGet(MDF* kit, u32 bank) {
    const auto* kitModifier = dynamic_cast<const KitModifier*>(LyN::Objects::Modifier::from(kit));
    if (!kitModifier || !system_ || !kitModifier->kit().useBank || bank >= kitModifier->kit().banks.size())
        return nullptr;

    if (const SnkBank* merged = kitModifier->mergedBank(bank)) return merged;

    return reinterpret_cast<const SnkBank*>(system_->bank(kitModifier->kit().banks[bank]).get());
}

void SnkInterface::kitBankSet(MDF* kit, u32 bank, const SnkBank* merged) {
    auto* kitModifier = dynamic_cast<KitModifier*>(LyN::Objects::Modifier::from(kit));
    if (kitModifier && merged) kitModifier->mergedBankSet(bank, merged);
}

}  // namespace LyN::Sound
