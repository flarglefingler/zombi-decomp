#include "snd/snk/kit_modifier.h"

#include "core/log.h"

namespace snd {

std::unique_ptr<KitModifier> KitModifier::load(const big::Library& library, u32 skmKey, u32 objectKey) {
    auto bytes = library.read(skmKey);
    if (!bytes) throw core::LoadError(core::format("%08X: not in the archives", skmKey));
    return std::make_unique<KitModifier>(skmKey, objectKey, parseSoundKit(res::Resource(std::move(*bytes))));
}

}  // namespace snd
