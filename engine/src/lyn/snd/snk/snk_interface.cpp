#include "snd/snk/snk_interface.h"

#include "obj/modifier.h"
#include "snd/snk/kit_modifier.h"
#include "snd/slib/system.h"

namespace snd {

const zd_SNK_Bank* SnkInterface::zd_KitBankGet(zd_MDF* kit, u32 bank) {
    const auto* k = dynamic_cast<const KitModifier*>(obj::Modifier::from(kit));
    if (!k || !system_ || !k->kit().useBank || bank >= k->kit().banks.size()) return nullptr;
    if (const zd_SNK_Bank* merged = k->mergedBank(bank)) return merged;
    return reinterpret_cast<const zd_SNK_Bank*>(system_->bank(k->kit().banks[bank]).get());
}

void SnkInterface::zd_KitBankSet(zd_MDF* kit, u32 bank, const zd_SNK_Bank* merged) {
    auto* k = dynamic_cast<KitModifier*>(obj::Modifier::from(kit));
    if (k && merged) k->mergedBankSet(bank, merged);
}

}  // namespace snd
