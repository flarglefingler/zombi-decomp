#include "rabbids/vfx/sfx_material_setup.h"

#include "rabbids/interfaces.h"

namespace rabbids {

namespace {
constexpr i64 kVisual = 3;                // OBJ_MDFGet's visual class
constexpr i64 kTable = 7;                 // ... and the table's
constexpr i64 kLayerActive = 0x10000001;  // MATANIM_SetInt's parameter that switches a layer
}  // namespace

SFX_MaterialSetup::SFX_MaterialSetup(const reflx::View& values) {
    fromTable_ = values.boolField("m_GetVisualFromTBL").value_or(false);
    bone_ = values.i32Field("m_BoneHavingVisualInTBL").value_or(0);
    boneId_ = values.i32Field("m_BoneChannelId").value_or(0);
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

        visuals_.push_back(std::move(levels));
    }
}

void SFX_MaterialSetup::zd_Update(f32) {
    // 0x1011ECE0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* target = object;
    if (fromTable_) {
        // The object linked to the bone of the table
        zd_MDF* table = ai.OBJ_MDFGet(object, kTable, 0);
        if (!table) return;
        target = ai.TBL_ObjGetById(table, bone_, boneId_);
    }

    if (!target) return;

    for (size_t v = 0; v < visuals_.size(); v++) {
        zd_MDF* visual = ai.OBJ_MDFGet(target, kVisual, i64(v));
        if (!visual) return;
        for (size_t l = 0; l < visuals_[v].size(); l++) {
            // The instance of the `.mat` entry (made on the first call), its layers on or off
            const i64 instance = ai.MATANIM_CreateInstanceAnim(visual, i64(l));
            const std::vector<u8>& subs = visuals_[v][l];
            for (size_t layer = 0; layer < subs.size(); layer++)
                ai.MATANIM_SetInt(instance, i32(layer), kLayerActive, subs[layer]);
        }
    }
}

}  // namespace rabbids
