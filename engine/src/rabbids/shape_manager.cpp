#include "rabbids/shape_manager.h"

#include "rabbids/interfaces.h"
#include "rabbids/tuning.h"

namespace rabbids {

namespace {
constexpr i64 kTable = 7;  // the TBL modifier's component class

// 0x1027AB00: m_Channel's bones
u32 channelBone(i32 channel) {
    switch (channel) {
        case 0: return 0xDED10611;  // Hips
        case 1: return 0x07C159A2;  // Head
        case 2: return 0x8F39FA4E;  // Spine1
        case 3: return 0x530EC1CB;  // Spine
        case 4: return 0xF6BB36C7;  // LeftEye_FACE
        case 5: return 0x2DFB118A;  // RightEye_FACE
        case 6: return 0x1630ABF4;  // Spine2
        default: return 0;
    }
}
}  // namespace

Shape_Manager::Shape_Manager(const reflx::View& values) {
    // m_Objects (0x10277B20: rabbids::ObjectDefinition, 0x24 bytes each)
    for (size_t i = 0, n = values.arraySize("m_Objects"); i < n; i++) {
        const reflx::View d = values.element("m_Objects", i);
        const Tuning t(d, "rabbids::ObjectDefinition");
        const reflx::View id = d.structField("m_ObjectId");
        const Tuning ti(id, "rabbids::ObjectId");
        objects_.push_back({t.i("m_BodyPartType"), ti.i("m_Puppet"), ti.i("m_Id"), ti.i("m_Channel"), ti.b("m_DisplayObject")});
    }
}

void Shape_Manager::zd_PuppetSetup(zd_OBJ* puppet, i32 shape, i32 puppetType) {
    // 0x10278FD0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    puppet_ = puppet;          // 0x1000B810: +0xAC
    puppetType_ = puppetType;  // +0xB0
    if (!puppet || shape < 0) return;  // (+0xEC = 2; a shape of -1 is picked at random first, 0x1027B110)
    zd_MDF* table = ai.OBJ_MDFGet(puppet, kTable, 0);
    if (shape < ai.TBL_NumShapesGet(table)) ai.TBL_SetShape(table, shape);
    if (puppetType == 1) zd_PartsShow(2, false);  // 0x1027B7F0(2, 0)
}

void Shape_Manager::zd_PartsShow(u32 bodyParts, bool show) {
    // 0x1027B7F0: only with a puppet; the first match only
    if (!puppet_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (const ObjectDefinition& d : objects_) {
        if (!(u32(d.bodyPartType) & bodyParts) || puppetType_ != d.puppet) continue;
        zd_MDF* table = ai.OBJ_MDFGet(puppet_, kTable, 0);
        if (zd_OBJ* o = ai.TBL_ObjGetById(table, i64(i32(channelBone(d.channel))), d.id)) {
            ai.OBJ_ControlRenderSet(o, show ? 1 : 0);
            ai.OBJ_ControlApplySet(o, show ? 1 : 0);
        }
        return;
    }
}

}  // namespace rabbids
