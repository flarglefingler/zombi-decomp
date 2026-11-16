#include "Rabbids/Puppet/Outfits/EnumManagers.h"

#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/Library/Random.h"
#include "Rabbids/Library/Interfaces.h"

// EnumManagers (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   EnumManagers.cpp             (no class of its own)
//   EnumManagers.cpp         (no class of its own)
//   EnumManagers.cpp               (no class of its own)
//   EnumManagers.cpp            (no class of its own)
//   EnumManagers.cpp          (no class of its own)
//   EnumManagers.cpp       (no class of its own)

namespace Rabbids {

EnumColorManager::EnumColorManager(const reflx::View& values) {
    for (size_t i = 0, n = values.arraySize("m_ColorsList"); i < n; ++i) {
        const reflx::View e = values.element("m_ColorsList", i);
        colors_.push_back(
            {e.structField("m_Id").i32Field("m_value").value_or(0), e.u32Field("m_Color").value_or(0x7F000000)});
    }
}

void EnumColorManager::init() {
    if (CharactersCyclingManager* c = CharactersCyclingManager::instance()) c->colorManagerSet(this);
}

u32 EnumColorManager::color(i32 id) const {
    // 0x102C60A0
    for (const Entry& entry : colors_)
        if (entry.id == id) return entry.rgba;
    return 0x7F000000;
}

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

EnumMtaManager::EnumMtaManager(const reflx::View& values) {
    for (size_t i = 0, n = values.arraySize("m_MtasList"); i < n; i++) {
        const reflx::View e = values.element("m_MtasList", i);

        // View::structField unwraps m_Mta's sole ai::MaterialRef child. A second
        // structField("ai::MaterialRef") looks for a nested child that is absent,
        // leaving every material key zero and the head on its .vii default.
        const u32 key = e.structField("m_Mta").keyField("m_key").value_or(0);
        mtas_.push_back({enumValue(e, "m_Id"), {key, 0}, enumValue(e, "m_DependancyId")});
    }
}

MaterialRef EnumMtaManager::material(i32 id) const {
    // 0x102C7070 copies both words of m_Mta; shipped references have a key and zero companion.
    for (const MtaId& m : mtas_)
        if (m.id == id) return m.material;
    return {};
}

void EnumMtaManager::init() {
    // 0x102C70D0
    if (CharactersCyclingManager* c = CharactersCyclingManager::instance()) c->mtaManagerSet(this);
}

i32 EnumMtaManager::dependancy(i32 id) const {
    // 0x102C7020
    for (const MtaId& m : mtas_)
        if (m.id == id) return m.dependancy;
    return 0;
}

EnumObjectManager::EnumObjectManager(const reflx::View& values) {
    type_ = enumValue(values, "m_MngType");
    id_ = enumValue(values, "m_MngId");
    for (size_t i = 0, n = values.arraySize("m_ObjectsList"); i < n; i++) {
        const reflx::View e = values.element("m_ObjectsList", i);
        ObjectId o;
        o.id = enumValue(e, "m_Id");
        o.object = e.keyField("m_Object").value_or(0);
        o.dependancy = enumValue(e, "m_DependancyId");
        o.weight = e.f32Field("m_Weight").value_or(0.0f);
        o.headAccessoryList = enumValue(e, "m_HeadAccessoryList");
        objects_.push_back(o);
    }
}

EnumObjectManager::~EnumObjectManager() {
    if (CharactersCyclingManager* c = CharactersCyclingManager::instance()) c->enumObjectManagerRemove(this);
}

void EnumObjectManager::init() {
    // 0x102C7AA0: with the AI manager and its characters manager
    if (CharactersCyclingManager* c = CharactersCyclingManager::instance()) c->enumObjectManagerAdd(this);
}

OBJ* EnumObjectManager::object(const ObjectId& e) const {
    // (m_Object resolved: [I] the model of that key, docs/deviations.md T9)
    return e.object ? g_ai_EngineInterface->objectGet(e.object) : nullptr;
}

OBJ* EnumObjectManager::objectById(i32 id) const {
    // 0x102C7850
    for (const ObjectId& e : objects_)
        if (e.id == id) return object(e);
    return nullptr;
}

OBJ* EnumObjectManager::pick(i32* id) const {
    // 0x102C78B0: the weights' sum, four running sums when there are more than three (addps over
    // four lanes, then movhlps / addps / shufps 0xF5 / addss: (2 + 0) + (3 + 1)), then the rest in
    // order
    const size_t n = objects_.size();
    f32 sum = 0;
    size_t i = 0;

    if (n > 3) {
        f32 s0 = 0, s1 = 0, s2 = 0, s3 = 0;
        const size_t whole = n - (n & 3);
        for (; i < whole; i += 4) {
            s0 = s0 + objects_[i].weight;
            s1 = s1 + objects_[i + 1].weight;
            s2 = s2 + objects_[i + 2].weight;
            s3 = s3 + objects_[i + 3].weight;
        }

        sum = (s2 + s0) + (s3 + s1);
    }

    for (; i < n; i++) sum = sum + objects_[i].weight;
    f32 r = g_zd_RandomTable.next() * sum;
    for (const ObjectId& e : objects_) {
        r = r - e.weight;
        if (r <= 0.0001f) {
            *id = e.id;
            return object(e);
        }
    }

    return nullptr;
}

i32 EnumObjectManager::dependancy(i32 id) const {
    for (const ObjectId& e : objects_)
        if (e.id == id) return e.dependancy;
    return 0;
}

i32 EnumObjectManager::headAccessoryList(i32 id) const {
    for (const ObjectId& e : objects_)
        if (e.id == id) return e.headAccessoryList;
    return 0;
}

EnumSkinSetManager::EnumSkinSetManager(const reflx::View& values) {
    for (size_t i = 0, n = values.arraySize("m_SkinSetList"); i < n; i++) {
        const reflx::View e = values.element("m_SkinSetList", i);
        sets_.push_back({enumValue(e, "m_SetId"), enumValue(e, "m_HeadId"), enumValue(e, "m_UpBodyId"),
                         enumValue(e, "m_LowBodyId")});
    }
}

void EnumSkinSetManager::init() {
    // 0x102C8040
    if (CharactersCyclingManager* c = CharactersCyclingManager::instance()) c->skinSetManagerSet(this);
}

const EnumSkinSetManager::SkinSet* EnumSkinSetManager::find(i32 id) const {
    // 0x102C84E0
    for (const SkinSet& s : sets_)
        if (s.id == id) return &s;
    return nullptr;
}

EnumTextileSetManager::EnumTextileSetManager(const reflx::View& values) {
    for (size_t i = 0, n = values.arraySize("m_TextileSetList"); i < n; i++) {
        const reflx::View e = values.element("m_TextileSetList", i);
        sets_.push_back({enumValue(e, "m_SetId"), enumValue(e, "m_UpBodyId"), enumValue(e, "m_LowBodyId"),
                         enumValue(e, "m_OtherId")});
    }
}

void EnumTextileSetManager::init() {
    // 0x102C8520
    if (CharactersCyclingManager* c = CharactersCyclingManager::instance()) c->textileSetManagerSet(this);
}

const EnumTextileSetManager::TextileSet* EnumTextileSetManager::find(i32 id) const {
    // 0x102C84E0
    for (const TextileSet& s : sets_)
        if (s.id == id) return &s;
    return nullptr;
}

}  // namespace Rabbids
