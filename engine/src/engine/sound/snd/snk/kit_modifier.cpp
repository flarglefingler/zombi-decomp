#include "snd/snk/kit_modifier.h"

#include "core/log.h"
#include "obj/game_object.h"
#include "snd/world.h"

namespace snd {

std::unique_ptr<KitModifier> KitModifier::load(const big::Library& library, u32 skmKey, u32 objectKey) {
    auto bytes = library.read(skmKey);
    if (!bytes) throw core::LoadError(core::format("%08X: not in the archives", skmKey));
    return std::make_unique<KitModifier>(skmKey, objectKey, parseSoundKit(res::Resource(std::move(*bytes))));
}

void KitModifier::zd_ApplyChanged(bool applies, bool flag) {
    // ZOMBI.exe 0x75EFC0, the sound-kit modifier's vtable +0x9C.
    if (!owner()) return;
    if (flag && !(owner()->control & obj::GameObject::kControlApplied)) return;
    if (!flag && (owner()->flags & 0x10000)) return;
    if (SoundWorld* world = SoundWorld::active())
        world->kitApplyChanged(owner()->key(), fileKey(), applies, flag);
}

}  // namespace snd
