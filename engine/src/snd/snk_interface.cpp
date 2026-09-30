#include "snd/snk_interface.h"

#include "obj/modifier.h"
#include "snd/kit_modifier.h"
#include "snd/system.h"

namespace snd {

const zd_SNK_Bank* SnkInterface::zd_KitBankGet(zd_MDF* kit, u32 bank) {
    const auto* k = dynamic_cast<const KitModifier*>(obj::Modifier::from(kit));
    if (!k || !system_ || !k->kit().useBank || bank >= k->kit().banks.size()) return nullptr;
    return reinterpret_cast<const zd_SNK_Bank*>(system_->bank(k->kit().banks[bank]).get());
}

}  // namespace snd
