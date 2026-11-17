#include "Rabbids/Puppet/Outfits/EnumManagers.h"

#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Library/Library.h"

// EnumManagers (source): the six outfit lists that the characters cycling manager registers with: colours
// (EnumColorManager), weighted enum-id lists (EnumListEnumManager), materials (EnumMtaManager), weighted
// objects (EnumObjectManager), skin sets (EnumSkinSetManager) and textile sets (EnumTextileSetManager). Each is
// built from its reflected values and registers itself with the cycling manager at its init.
// Was: enum_color_manager.h / .cpp, enum_list_enum_manager.h / .cpp, enum_mta_manager.h / .cpp,
// enum_object_manager.h / .cpp, enum_skin_set_manager.h / .cpp, enum_textile_set_manager.h / .cpp.
// Specified by docs/gameplay/zombies.md 3.1, 7.7.

namespace Rabbids {

namespace {

// The colour the DLL returns for an id that is not in the list (0x102C60A0), and the default of an entry
// without a m_Color.
constexpr u32 kColorAbsent = 0x7F000000;

// The weights' sum is made four weights at a time (the DLL's addps over four lanes) when the list has more than
// three entries (0x102C6850, 0x102C78B0).
constexpr size_t kWeightsPerGroup = 4;

// EnumObjectManager::pick stops at the first entry whose running remainder falls to this or below (0x102C78B0).
constexpr f32 kObjectPickThreshold = 0.0001f;

// The m_value of the reflected enum struct `fieldName` of `values` (0 when absent).
i32 enumValue(const reflx::View& values, const char* fieldName) {
    return values.structField(fieldName).i32Field("m_value").value_or(0);
}

}  // namespace

EnumColorManager::EnumColorManager(const reflx::View& values) {
    for (size_t i = 0, n = values.arraySize("m_ColorsList"); i < n; ++i) {
        const reflx::View entry = values.element("m_ColorsList", i);
        colors_.push_back({entry.structField("m_Id").i32Field("m_value").value_or(0),
                           entry.u32Field("m_Color").value_or(u32(kColorAbsent))});
    }
}

void EnumColorManager::init() {
    if (CharactersCyclingManager* charactersManager = CharactersCyclingManager::instance()) {
        charactersManager->colorManagerSet(this);
    }
}

u32 EnumColorManager::color(i32 id) const {
    // 0x102C60A0
    for (const Entry& entry : colors_) {
        if (entry.id == id) return entry.rgba;
    }

    return kColorAbsent;
}

EnumListEnumManager::EnumListEnumManager(const reflx::View& values) {
    type_ = enumValue(values, "m_MngType");
    for (size_t i = 0, n = values.arraySize("m_List"); i < n; i++) {
        const reflx::View listValues = values.element("m_List", i);
        List list;
        list.id = enumValue(listValues, "m_Id");
        for (size_t k = 0, m = listValues.arraySize("m_EnumList"); k < m; k++) {
            const reflx::View choiceValues = listValues.element("m_EnumList", k);
            list.choices.push_back({enumValue(choiceValues, "m_Id"), choiceValues.f32Field("m_Weight").value_or(0.0f)});
        }

        lists_.push_back(std::move(list));
    }
}

void EnumListEnumManager::init() {
    // 0x102C69C0
    if (CharactersCyclingManager* charactersManager = CharactersCyclingManager::instance()) {
        charactersManager->enumListAdd(this);
    }
}

i32 EnumListEnumManager::pick(i32 id) const {
    // 0x102C6850
    const List* list = nullptr;
    for (const List& candidate : lists_) {
        if (candidate.id == id) {
            list = &candidate;
            break;
        }
    }

    if (!list || list->choices.empty()) return 0;

    // The weights' sum: four at a time into one running sum when there are more than three, then
    // the rest in order
    const size_t count = list->choices.size();
    f32 sum = 0;
    size_t i = 0;

    if (count > kWeightsPerGroup - 1) {
        const size_t groups = (count - kWeightsPerGroup) / kWeightsPerGroup + 1;
        for (size_t group = 0; group < groups; group++, i += kWeightsPerGroup) {
            sum = sum + list->choices[i].weight + list->choices[i + 1].weight + list->choices[i + 2].weight +
                  list->choices[i + 3].weight;
        }
    }

    for (; i < count; i++) sum = sum + list->choices[i].weight;

    // One draw times the sum, then the first choice whose running remainder falls to 0 or below
    f32 remainder = g_zd_RandomTable.next() * sum;
    for (const Choice& choice : list->choices) {
        remainder = remainder - choice.weight;
        if (remainder <= 0.0f) return choice.id;
    }

    return 0;
}

EnumMtaManager::EnumMtaManager(const reflx::View& values) {
    for (size_t i = 0, n = values.arraySize("m_MtasList"); i < n; i++) {
        const reflx::View entry = values.element("m_MtasList", i);

        // View::structField unwraps m_Mta's sole ai::MaterialRef child. A second
        // structField("ai::MaterialRef") looks for a nested child that is absent,
        // leaving every material key zero and the head on its .vii default.
        const u32 key = entry.structField("m_Mta").keyField("m_key").value_or(0);
        mtas_.push_back({enumValue(entry, "m_Id"), {key, 0}, enumValue(entry, "m_DependancyId")});
    }
}

MaterialRef EnumMtaManager::material(i32 id) const {
    // 0x102C7070 copies both words of m_Mta; shipped references have a key and zero companion.
    for (const MtaId& mta : mtas_) {
        if (mta.id == id) return mta.material;
    }

    return {};
}

void EnumMtaManager::init() {
    // 0x102C70D0
    if (CharactersCyclingManager* charactersManager = CharactersCyclingManager::instance()) {
        charactersManager->mtaManagerSet(this);
    }
}

i32 EnumMtaManager::dependancy(i32 id) const {
    // 0x102C7020
    for (const MtaId& mta : mtas_) {
        if (mta.id == id) return mta.dependancy;
    }

    return 0;
}

EnumObjectManager::EnumObjectManager(const reflx::View& values) {
    type_ = enumValue(values, "m_MngType");
    id_ = enumValue(values, "m_MngId");
    for (size_t i = 0, n = values.arraySize("m_ObjectsList"); i < n; i++) {
        const reflx::View entry = values.element("m_ObjectsList", i);
        ObjectId object;
        object.id = enumValue(entry, "m_Id");
        object.object = entry.keyField("m_Object").value_or(0);
        object.dependancy = enumValue(entry, "m_DependancyId");
        object.weight = entry.f32Field("m_Weight").value_or(0.0f);
        object.headAccessoryList = enumValue(entry, "m_HeadAccessoryList");
        objects_.push_back(object);
    }
}

EnumObjectManager::~EnumObjectManager() {
    if (CharactersCyclingManager* charactersManager = CharactersCyclingManager::instance()) {
        charactersManager->enumObjectManagerRemove(this);
    }
}

void EnumObjectManager::init() {
    // 0x102C7AA0: with the AI manager and its characters manager
    if (CharactersCyclingManager* charactersManager = CharactersCyclingManager::instance()) {
        charactersManager->enumObjectManagerAdd(this);
    }
}

OBJ* EnumObjectManager::object(const ObjectId& entry) const {
    // (m_Object resolved: [I] the model of that key, docs/deviations.md T9)
    return entry.object ? g_ai_EngineInterface->objectGet(entry.object) : nullptr;
}

OBJ* EnumObjectManager::objectById(i32 id) const {
    // 0x102C7850
    for (const ObjectId& entry : objects_) {
        if (entry.id == id) return object(entry);
    }

    return nullptr;
}

OBJ* EnumObjectManager::pick(i32* id) const {
    // 0x102C78B0: the weights' sum, four running sums when there are more than three (addps over
    // four lanes, then movhlps / addps / shufps 0xF5 / addss: (2 + 0) + (3 + 1)), then the rest in
    // order
    const size_t count = objects_.size();
    f32 sum = 0;
    size_t i = 0;

    if (count > kWeightsPerGroup - 1) {
        f32 lane0 = 0, lane1 = 0, lane2 = 0, lane3 = 0;
        const size_t whole = count - (count & (kWeightsPerGroup - 1));
        for (; i < whole; i += kWeightsPerGroup) {
            lane0 = lane0 + objects_[i].weight;
            lane1 = lane1 + objects_[i + 1].weight;
            lane2 = lane2 + objects_[i + 2].weight;
            lane3 = lane3 + objects_[i + 3].weight;
        }

        sum = (lane2 + lane0) + (lane3 + lane1);
    }

    for (; i < count; i++) sum = sum + objects_[i].weight;

    // One draw times the sum, then the first entry whose running remainder falls to the threshold or below
    f32 remainder = g_zd_RandomTable.next() * sum;
    for (const ObjectId& entry : objects_) {
        remainder = remainder - entry.weight;
        if (remainder <= kObjectPickThreshold) {
            *id = entry.id;
            return object(entry);
        }
    }

    return nullptr;
}

i32 EnumObjectManager::dependancy(i32 id) const {
    // 0x102C7800
    for (const ObjectId& entry : objects_) {
        if (entry.id == id) return entry.dependancy;
    }

    return 0;
}

i32 EnumObjectManager::headAccessoryList(i32 id) const {
    // 0x102C77B0
    for (const ObjectId& entry : objects_) {
        if (entry.id == id) return entry.headAccessoryList;
    }

    return 0;
}

EnumSkinSetManager::EnumSkinSetManager(const reflx::View& values) {
    for (size_t i = 0, n = values.arraySize("m_SkinSetList"); i < n; i++) {
        const reflx::View entry = values.element("m_SkinSetList", i);
        sets_.push_back({enumValue(entry, "m_SetId"), enumValue(entry, "m_HeadId"), enumValue(entry, "m_UpBodyId"),
                         enumValue(entry, "m_LowBodyId")});
    }
}

void EnumSkinSetManager::init() {
    // 0x102C8040
    if (CharactersCyclingManager* charactersManager = CharactersCyclingManager::instance()) {
        charactersManager->skinSetManagerSet(this);
    }
}

const EnumSkinSetManager::SkinSet* EnumSkinSetManager::find(i32 id) const {
    // 0x102C84E0
    for (const SkinSet& skinSet : sets_) {
        if (skinSet.id == id) return &skinSet;
    }

    return nullptr;
}

EnumTextileSetManager::EnumTextileSetManager(const reflx::View& values) {
    for (size_t i = 0, n = values.arraySize("m_TextileSetList"); i < n; i++) {
        const reflx::View entry = values.element("m_TextileSetList", i);
        sets_.push_back({enumValue(entry, "m_SetId"), enumValue(entry, "m_UpBodyId"), enumValue(entry, "m_LowBodyId"),
                         enumValue(entry, "m_OtherId")});
    }
}

void EnumTextileSetManager::init() {
    // 0x102C8520
    if (CharactersCyclingManager* charactersManager = CharactersCyclingManager::instance()) {
        charactersManager->textileSetManagerSet(this);
    }
}

const EnumTextileSetManager::TextileSet* EnumTextileSetManager::find(i32 id) const {
    // 0x102C84E0
    for (const TextileSet& textileSet : sets_) {
        if (textileSet.id == id) return &textileSet;
    }

    return nullptr;
}

}  // namespace Rabbids
