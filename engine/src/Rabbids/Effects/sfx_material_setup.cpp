#include "Rabbids/Effects/sfx_material_setup.h"

#include "Rabbids/Library/Interfaces.h"

namespace Rabbids {

namespace {
constexpr i64 kVisual = 3;                // OBJ_MDFGet's visual class
constexpr i64 kTable = 7;                 // ... and the table's
constexpr i64 kLayerActive = 0x10000001;  // MATANIM_SetInt's parameter that switches a layer
}  // namespace

SFX_MaterialSetup::SFX_MaterialSetup(const reflx::View& values) {
    m_GetVisualFromTBL = values.boolField("m_GetVisualFromTBL").value_or(false);
    m_BoneHavingVisualInTBL = values.i32Field("m_BoneHavingVisualInTBL").value_or(0);
    m_BoneChannelId = values.i32Field("m_BoneChannelId").value_or(0);
    for (size_t v = 0, nv = values.arraySize("m_Visual"); v < nv; v++) {
        const reflx::View visual = values.element("m_Visual", v);
        std::vector<std::vector<u8>> levels;
        for (size_t l = 0, nl = visual.arraySize("m_Level"); l < nl; l++) {
            const reflx::View level = visual.element("m_Level", l);
            std::vector<u8> subs;
            for (size_t s = 0, ns = level.arraySize("m_Sub"); s < ns; s++)
                subs.push_back(level.byteElement("m_Sub", s).value_or(0));
            levels.push_back(std::move(subs));
        }

        m_Visual.push_back(std::move(levels));
    }
}

void SFX_MaterialSetup::update(f32) {
    // 0x1011ECE0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* target = object;
    if (m_GetVisualFromTBL) {
        // The object linked to the bone of the table
        MDF* table = ai.OBJ_MDFGet(object, kTable, 0);
        if (!table) return;
        target = ai.TBL_ObjGetById(table, m_BoneHavingVisualInTBL, m_BoneChannelId);
    }

    if (!target) return;

    for (size_t v = 0; v < m_Visual.size(); v++) {
        MDF* visual = ai.OBJ_MDFGet(target, kVisual, i64(v));
        if (!visual) return;
        for (size_t l = 0; l < m_Visual[v].size(); l++) {
            // The instance of the `.mat` entry (made on the first call), its layers on or off
            const i64 instance = ai.MATANIM_CreateInstanceAnim(visual, i64(l));
            const std::vector<u8>& subs = m_Visual[v][l];
            for (size_t layer = 0; layer < subs.size(); layer++)
                ai.MATANIM_SetInt(instance, i32(layer), kLayerActive, subs[layer]);
        }
    }
}

}  // namespace Rabbids
