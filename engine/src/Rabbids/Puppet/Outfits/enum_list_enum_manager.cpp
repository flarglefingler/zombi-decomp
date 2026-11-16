#include "Rabbids/Puppet/Outfits/enum_list_enum_manager.h"

#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/Library/Random.h"

namespace Rabbids {

namespace {
i32 enumValue(const reflx::View& v, const char* name) { return v.structField(name).i32Field("m_value").value_or(0); }
}  // namespace

EnumListEnumManager::EnumListEnumManager(const reflx::View& values) {
    type_ = enumValue(values, "m_MngType");
    for (size_t i = 0, n = values.arraySize("m_List"); i < n; i++) {
        const reflx::View l = values.element("m_List", i);
        List list;
        list.id = enumValue(l, "m_Id");
        for (size_t k = 0, m = l.arraySize("m_EnumList"); k < m; k++) {
            const reflx::View c = l.element("m_EnumList", k);
            list.choices.push_back({enumValue(c, "m_Id"), c.f32Field("m_Weight").value_or(0.0f)});
        }

        lists_.push_back(std::move(list));
    }
}

void EnumListEnumManager::init() {
    // 0x102C69C0
    if (CharactersCyclingManager* c = CharactersCyclingManager::instance()) c->enumListAdd(this);
}

i32 EnumListEnumManager::pick(i32 id) const {
    // 0x102C6850
    const List* list = nullptr;
    for (const List& l : lists_)
        if (l.id == id) {
            list = &l;
            break;
        }
    if (!list || list->choices.empty()) return 0;

    // The weights' sum: four at a time into one running sum when there are more than three, then
    // the rest in order
    const size_t n = list->choices.size();
    f32 sum = 0;
    size_t i = 0;

    if (n > 3) {
        const size_t groups = (n - 4) / 4 + 1;
        for (size_t g = 0; g < groups; g++, i += 4)
            sum = sum + list->choices[i].weight + list->choices[i + 1].weight + list->choices[i + 2].weight +
                  list->choices[i + 3].weight;
    }

    for (; i < n; i++) sum = sum + list->choices[i].weight;
    f32 r = g_zd_RandomTable.next() * sum;
    for (const Choice& c : list->choices) {
        r = r - c.weight;
        if (r <= 0.0f) return c.id;
    }

    return 0;
}

}  // namespace Rabbids
