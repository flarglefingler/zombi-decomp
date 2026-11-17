#include "Sound/SnkKitModifier.h"

#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"
#include "Sound/SoundWorld.h"
#include "Objects/modifier.h"
#include "Sound/SLib/System/system.h"

// SnkKitModifier (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   SnkKitModifier.cpp                   (no class of its own)
//   SnkInterface.cpp                   (no class of its own)

namespace LyN::Sound {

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
    if (!flag && (owner()->flags & 0x10000)) return;
    if (SoundWorld* world = SoundWorld::active()) world->kitApplyChanged(*this, applies, flag);
}

void KitModifier::apply(f32 dt) {
    // 0x6E0240 (vt+0x38), run by the object pass (0x63D530) for the applied modifiers of an applied object
    if (SoundWorld* world = SoundWorld::active()) world->kitApply(*this, dt);
}

const SnkBank* SnkInterface::kitBankGet(MDF* kit, u32 bank) {
    const auto* k = dynamic_cast<const KitModifier*>(LyN::Objects::Modifier::from(kit));
    if (!k || !system_ || !k->kit().useBank || bank >= k->kit().banks.size()) return nullptr;
    if (const SnkBank* merged = k->mergedBank(bank)) return merged;
    return reinterpret_cast<const SnkBank*>(system_->bank(k->kit().banks[bank]).get());
}

void SnkInterface::kitBankSet(MDF* kit, u32 bank, const SnkBank* merged) {
    auto* k = dynamic_cast<KitModifier*>(LyN::Objects::Modifier::from(kit));
    if (k && merged) k->mergedBankSet(bank, merged);
}

}  // namespace LyN::Sound
