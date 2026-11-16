#include "Rabbids/Puppet/Outfits/enum_object_manager.h"

#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Library/Random.h"

namespace Rabbids {

namespace {
// An enum field's value (data::EnumRef's m_value)
i32 enumValue(const reflx::View& v, const char* name) { return v.structField(name).i32Field("m_value").value_or(0); }
}  // namespace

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

}  // namespace Rabbids
