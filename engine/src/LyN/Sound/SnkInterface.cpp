#include "Sound/Snk/SnkInterface.h"

#include "Objects/modifier.h"
#include "Sound/Snk/kit_modifier.h"
#include "Sound/SLib/system.h"

namespace LyN::Sound {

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
