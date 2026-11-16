#include "Rabbids/Flow/basic_global.h"

#include "Rabbids/Library/Interfaces.h"

namespace rabbids {
namespace {
BasicGlobal* g_basicGlobal = nullptr; // 0x1018DB00 / 0x1018DCF0
}


BasicGlobal::BasicGlobal(const reflx::View& values) : m_Fonts(values.keyField("m_Fonts").value_or(0)) {
    g_basicGlobal = this;
}

BasicGlobal::~BasicGlobal() {
    if (g_basicGlobal == this) g_basicGlobal = nullptr;
}

BasicGlobal* BasicGlobal::instance() { return g_basicGlobal; }

void BasicGlobal::update(f32 dt) {
    // 0x1018DE90
    menus_.update(dt);
}

void BasicGlobal::reset() {
    // 0x1018DF00 (also 0x1018DE10's attach): the referenced font object's
    // first visual supplies STR's material in a played session.
    if (!m_Fonts || !g_ai_EngineInterface || !g_AIFunctionTable) return;
    OBJ* fonts = g_ai_EngineInterface->levelObjectGet(m_Fonts);
    MDF* visual = fonts ? g_AIFunctionTable->OBJ_MDFGet(fonts, 3, 0) : nullptr;
    if (MAT* material = visual ? g_AIFunctionTable->VIS_MaterialGet(visual) : nullptr)
        g_AIFunctionTable->STR_MaterialSet(material);
}

}  // namespace rabbids
