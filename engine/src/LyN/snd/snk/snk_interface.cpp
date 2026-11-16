#include "snd/snk/snk_interface.h"

#include "obj/modifier.h"
#include "snd/snk/kit_modifier.h"
#include "snd/slib/system.h"

namespace snd {

const SnkBank* SnkInterface::kitBankGet(MDF* kit, u32 bank) {
    const auto* k = dynamic_cast<const KitModifier*>(obj::Modifier::from(kit));
    if (!k || !system_ || !k->kit().useBank || bank >= k->kit().banks.size()) return nullptr;
    if (const SnkBank* merged = k->mergedBank(bank)) return merged;
    return reinterpret_cast<const SnkBank*>(system_->bank(k->kit().banks[bank]).get());
}

void SnkInterface::kitBankSet(MDF* kit, u32 bank, const SnkBank* merged) {
    auto* k = dynamic_cast<KitModifier*>(obj::Modifier::from(kit));
    if (k && merged) k->mergedBankSet(bank, merged);
}

}  // namespace snd
