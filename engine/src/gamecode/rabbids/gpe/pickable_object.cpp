#include "rabbids/gpe/pickable_object.h"

#include "rabbids/interfaces.h"

namespace rabbids {

PickableObject::PickableObject(const reflx::View& values) : Entity(values, kClassName) {
    // 0x1016A100's fields that the inventory reads (the callback's, the texts', m_Save, the scan's,
    // the heal's and the triggers' are the pickups' package)
    inventoryType_ = values.i32Field("m_Pickable_InventoryType").value_or(-1);
    capacityCount_ = values.i32Field("m_Pickable_CapacityCount").value_or(0);
    capacityMax_ = values.i32Field("m_Pickable_CapacityMax").value_or(0);
    templateItem_ = values.keyField("m_TemplateItem_Reference").value_or(0);
}

zd_OBJ* PickableObject::itemInstance() {
    // 0x10169600: none yet (or gone) and a template: the template duplicated (OBJ_Duplicate) and
    // referenced (0x1000B810)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* item = item_ ? ai.SCR_ObjRefResolve(item_) : nullptr;
    if (!item && templateItem_) {
        if (zd_OBJ* model = g_ai_EngineInterface->zd_ObjectGet(templateItem_)) {
            zd_OBJ* copy = ai.OBJ_Duplicate(model);
            item_ = copy ? ai.OBJ_ObjRefGet(copy) : nullptr;
            item = copy;
        }
    }
    return item;
}

}  // namespace rabbids
