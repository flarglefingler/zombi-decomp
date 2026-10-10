#include "rabbids/scripts/methods.h"

#include <cstring>

namespace rabbids {

void methodsRegister(const char* className, std::span<reflx::zd_Method> methods) {
    const u32 cls = reflx::hashName(className);
    for (reflx::zd_Method& m : methods) {
        m.hash = reflx::hashName(m.name);  // (0x1000B040 with 0x20)
        g_reflx_ClassRegistratorInterface->zd_MethodRegister(cls, &m);
    }
}

const reflx::View* methodParams(const reflx::zd_MethodParams* p) {
    const ai::Trigger* t = ai::Trigger::from(p);
    return t && t->params().valid() ? &t->params() : nullptr;
}

std::span<const u8> methodStock(const reflx::zd_MethodParams* p) {
    return p && p->data && p->size == 0x8c && p->classHash == 0xA423B612u
               ? std::span<const u8>(static_cast<const u8*>(p->data), p->size)
               : std::span<const u8>{};
}

u32 stockWord(std::span<const u8> stock, size_t offset) {
    if (offset > stock.size() || stock.size() - offset < 4) return 0;
    u32 word = 0;
    std::memcpy(&word, stock.data() + offset, 4);
    return word;
}

zd_OBJ* paramObject(const reflx::View& v, const char* name) {
    const u32 key = v.keyField(name).value_or(0);
    return key ? g_AIFunctionTable->OBJ_IsLoaded(key) : nullptr;
}

std::vector<zd_OBJ*> paramObjects(const reflx::View& v, const char* name) {
    std::vector<zd_OBJ*> out;
    for (size_t i = 0, n = v.arraySize(name); i < n; i++) {
        const u32 key = v.keyElement(name, i).value_or(0);
        out.push_back(key ? g_AIFunctionTable->OBJ_IsLoaded(key) : nullptr);
    }
    return out;
}

}  // namespace rabbids
