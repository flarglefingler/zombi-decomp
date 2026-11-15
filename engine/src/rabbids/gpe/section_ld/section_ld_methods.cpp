// rabbids::Section_LD's script method (registration 0x10247710): Test_Section_LD_PathChosen.

#include <cstring>

#include "rabbids/gpe/section_ld/section_ld.h"
#include "rabbids/scripts/methods.h"

namespace rabbids {

namespace {

i32 pathChosen(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Test_Section_LD_PathChosen (0x10246BE0 -> 0x102471B0): the first int of the trigger's parameter struct equals
    // the path chosen last (+0x4C, 0 until one is). The registration's record names no parameter class and the DLL
    // names no field, so the first field of the struct is read, as a 32-bit integer
    const auto* section = dynamic_cast<const Section_LD*>(instance);
    const reflx::View* params = methodParams(p);
    if (!section || !params) return 0;
    const reflx::Node* root = params->rawNode();
    if (!root || root->children.empty() || root->children.front().value.size() < sizeof(i32)) return 0;
    i32 wanted = 0;
    std::memcpy(&wanted, root->children.front().value.data(), sizeof wanted);

    return wanted == i32(section->chosen()) ? 1 : 0;
}

// The registration's one record (0x10247710: {"Test_Section_LD_PathChosen", hash, 0, 0x10246BE0})
reflx::zd_Method g_methods[] = {
    {"Test_Section_LD_PathChosen", 0, 0, &pathChosen},
};

}  // namespace

void Section_LD::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
