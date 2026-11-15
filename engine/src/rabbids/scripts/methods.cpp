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

std::span<u8> methodStockOut(const reflx::zd_MethodParams* p) {
    // [I] zd_MethodParams keeps the PC's const view of a trigger's struct; 0x6688B0's stock is
    // the caller's writable SCR storage (the engine's SCR_CallAINativeOperation passes it from a mutable span).
    const auto stock = methodStock(p);
    return {const_cast<u8*>(stock.data()), stock.size()};
}

u32 stockWord(std::span<const u8> stock, size_t offset) {
    if (offset > stock.size() || stock.size() - offset < 4) return 0;
    u32 word = 0;
    std::memcpy(&word, stock.data() + offset, 4);
    return word;
}

f32 stockFloat(std::span<const u8> stock, size_t offset) {
    const u32 word = stockWord(stock, offset);
    f32 value = 0;
    std::memcpy(&value, &word, 4);
    return value;
}

void stockWordSet(std::span<u8> stock, size_t offset, u32 value) {
    if (offset > stock.size() || stock.size() - offset < 4) return;
    std::memcpy(stock.data() + offset, &value, 4);
}

zd_OBJ* stockObject(std::span<const u8> stock, size_t offset) {
    const u32 word = stockWord(stock, offset);
    return word && g_ai_EngineInterface ? g_ai_EngineInterface->zd_ScrObjectGet(word) : nullptr;
}

void stockObjectSet(std::span<u8> stock, size_t offset, zd_OBJ* object) {
    stockWordSet(stock, offset, object && g_ai_EngineInterface ? g_ai_EngineInterface->zd_ScrObjectWordGet(object) : 0);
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
