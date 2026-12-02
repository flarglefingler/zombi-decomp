// rabbids::Shape_Manager (the class is described in Shape_Manager.h): an outfit template's AI, the character's look.
// This file holds its three jobs: the picks (which shape, head, skin set, textile variation and accessory the outfit
// wears: picksMake), the set-up on a puppet (puppetSetup, 0x10278FD0: the shape worn, the colours and materials
// applied, the head and the accessory made and linked, parts shown or hidden by body part), and the material animation
// channels (the map of every part's material animation levels by group, and the calls that switch a group on or off
// by region or set and read one of its parameters: the wounds, the rain).
// Was: shape_manager.cpp, shape_manager_channels.cpp
// docs/player.md (The first-person body); docs/gameplay/zombies.md 7.7; docs/gameplay/gore.md 7.1, 7.2;
// docs/formats/material.md (Material animation instances).

#include "Rabbids/Puppet/Outfits/Shape_Manager.h"

#include "Rabbids/Effects/WeatherManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Managers/GameMaterialManagers.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/Puppet/Outfits/EnumManagers.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

namespace {
// The component classes of the modifiers the AI table's OBJ_MDFGet is asked for
constexpr i64 kTable = 7;   // the TBL modifier
constexpr i64 kVisual = 3;  // the visual modifier

// The bones a table link is made on (the name's hash; the channels' own list is channelBone below)
constexpr i64 kNeck = i64(i32(0x8023796Du));  // Neck: where the head is linked (0x10278FD0)
constexpr i64 kHead = 0x07C159A2;             // Head: where the accessory is linked (channel 1)
constexpr i64 kSpine2 = 0x1630ABF4;           // Spine2: the flashlight's link (channel 6)

// The enums' keys of the textile variations (rabbids::TextileVariation::m_VariationId's enum)
constexpr u32 kSkinSetEnum = 0x38D01994;  // a skin set's material set
constexpr u32 kTextileEnum = 0x38D01995;  // a textile's colour

// The body parts of rabbids::ObjectDefinition::m_BodyPartType (bits)
constexpr i32 kBodyPartHead = 1;
constexpr i32 kBodyPartLower = 2;  // the lower body
constexpr i32 kBodyPartUpper = 4;  // the arms (the upper body)
constexpr i32 kBodyPartHat = 0x40;  // the part shown by `hasHat`

// The puppet kinds (+0xB0)
constexpr i32 kThirdPerson = 0;  // the zombies' third person
constexpr i32 kFirstPerson = 1;

// The lists the characters manager picks from (0x102BD180's type)
constexpr i32 kListHeads = 1;
constexpr i32 kListSkinSets = 2;
constexpr i32 kListColours = 3;
constexpr i32 kListAccessories = 6;

// The armored's outfit family (0x44): no accessory, no hat (0x10278FD0)
constexpr i32 kArmoredFamily = 0x44;

// 0x1027A0C0: the skin set's head material of the police survivor, whose arms get a fixed colour
constexpr i32 kPoliceHeadMaterial = 0xB;

// The hat is shown half the time: 0x10046D90(0, 100) < 50
constexpr i32 kHatRollRange = 100;
constexpr i32 kHatRollShown = 50;

// All the body parts' regions (0x1027B550's mask, the rain channel)
constexpr u32 kAllRegions = 0x7F;

// The draw mask the depth range sets or clears on the visuals (0x1027B950)
constexpr i64 kDepthRangeDrawMask = 0x100;

// The material animation's integer parameters (MATANIM_GetInt / MATANIM_SetInt)
constexpr i64 kLevelCount = 0x10000002;   // how many levels the instance has
constexpr i64 kLevelEnable = 0x10000001;  // a level (-1: every level) on or off

// 0x1027AB00: m_Channel's bones (a table of the DLL's values: channel, bone)
u32 channelBone(i32 channel) {
    switch (channel) {
        case 0:
            return 0xDED10611;  // Hips
        case 1:
            return u32(kHead);  // Head
        case 2:
            return 0x8F39FA4E;  // Spine1
        case 3:
            return 0x530EC1CB;  // Spine
        case 4:
            return 0xF6BB36C7;  // LeftEye_FACE
        case 5:
            return 0x2DFB118A;  // RightEye_FACE
        case 6:
            return u32(kSpine2);  // Spine2
        default:
            return 0;
    }
}

i32 enumValue(const reflx::View& values, const char* name) {
    return values.structField(name).i32Field("m_value").value_or(0);
}

u32 enumKey(const reflx::View& values, const char* name) {
    return values.structField(name).u32Field("m_enumKey").value_or(0);
}

bool containsBodyPart(const std::vector<i32>& bodyParts, i32 bodyPart) {
    for (i32 candidate : bodyParts)
        if (candidate == bodyPart) return true;
    return false;
}

// An entry's object (the reference's, +4) while it's alive (+8 > 0)
OBJ* entryObject(const OBJRef* ref) {
    return ref ? g_AIFunctionTable->SCR_ObjRefResolve(const_cast<OBJRef*>(ref)) : nullptr;
}

// 0x10279D90 / 0x10279F80 / 0x1027A270: a material (id, from the materials' manager) put on a sub-material of the
// part's visual (MATANIM_CreateInstanceAnimSpec); nothing without a part or a material
void partMaterialSet(const CharactersCyclingManager* characters, OBJ* part, i32 materialId, i32 sub) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const EnumMtaManager* materials = characters ? characters->mtaManager() : nullptr;
    const MaterialRef ref = materials ? materials->material(materialId) : MaterialRef{};

    if (!part || !ref.key) return;
    if (MDF* visual = ai.OBJ_MDFGet(part, kVisual, 0)) ai.MATANIM_CreateInstanceAnimSpec(visual, sub, &ref);
}

// The colour (id, from the colours' manager) of the part's visual: the instance colour, or with `extra` its textile
// colour (VIS_InstanceExtraSet, the RGBA's bytes as three floats of 0..1)
void partColourSet(const CharactersCyclingManager* characters, OBJ* part, i32 colourId, bool extra) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const EnumColorManager* colours = characters ? characters->colorManager() : nullptr;
    if (!part || !colourId || !colours) return;
    MDF* visual = ai.OBJ_MDFGet(part, kVisual, 0);
    if (!visual) return;
    const u32 rgba = colours->color(colourId);
    if (extra) {
        // the bytes: r in bits 0..7, g in 8..15, b in 16..23
        ai.VIS_InstanceExtraSet(visual, f32(rgba & 0xFF) / 255.0f, f32((rgba >> 8) & 0xFF) / 255.0f,
                                f32((rgba >> 16) & 0xFF) / 255.0f);
    } else {
        ai.VIS_InstanceColorSet(visual, rgba);
    }
}
}  // namespace

// ---------------------------------------------------------------------------------------------------------------
// Construction, reset and the picks

Shape_Manager::Shape_Manager(const reflx::View& values) {
    m_HeadsListId = enumValue(values, "m_HeadsListId");

    // m_Objects (0x10277B20: rabbids::ObjectDefinition, 0x24 bytes each)
    for (size_t i = 0, n = values.arraySize("m_Objects"); i < n; i++) {
        const reflx::View definitionValues = values.element("m_Objects", i);
        const Tuning definitionTuning(definitionValues, "rabbids::ObjectDefinition");
        const reflx::View objectIdValues = definitionValues.structField("m_ObjectId");
        const Tuning objectIdTuning(objectIdValues, "rabbids::ObjectId");

        objects_.push_back({definitionTuning.readInt("m_BodyPartType"),
                            objectIdTuning.readInt("m_Puppet"),
                            objectIdTuning.readInt("m_Id"),
                            objectIdTuning.readInt("m_Channel"),
                            objectIdTuning.readBool("m_DisplayObject"),
                            {}});
        for (size_t k = 0, m = definitionValues.arraySize("m_SubTab"); k < m; k++) {
            const Tuning subTuning(definitionValues.element("m_SubTab", k), "rabbids::ObjectSubId");
            objects_.back().subs.emplace_back(subTuning.readInt("m_SubEnum"), subTuning.readInt("m_SubIndex"));
        }
    }

    // m_ShapesTab (rabbids::ShapeData)
    for (size_t i = 0, n = values.arraySize("m_ShapesTab"); i < n; i++) {
        const reflx::View shapeValues = values.element("m_ShapesTab", i);
        ShapeData shape;
        shape.weight = shapeValues.f32Field("m_Weight").value_or(0.0f);
        shape.variantIndex = shapeValues.i32Field("m_VariantIndex").value_or(-1);
        for (size_t k = 0, m = shapeValues.arraySize("m_VariantsList"); k < m; k++) {
            const reflx::View variantValues = shapeValues.element("m_VariantsList", k);
            std::vector<Variation> variationTab;
            for (size_t j = 0, c = variantValues.arraySize("m_VariationTab"); j < c; j++) {
                const reflx::View variationValues = variantValues.element("m_VariationTab", j);
                Variation variation;
                variation.id = enumValue(variationValues, "m_VariationId");
                variation.key = enumKey(variationValues, "m_VariationId");
                for (size_t b = 0, bodyPartCount = variationValues.arraySize("m_BodyParts"); b < bodyPartCount; b++)
                    if (auto bodyPart = variationValues.keyElement("m_BodyParts", b))
                        variation.bodyParts.push_back(i32(*bodyPart));
                variation.materialSet = variationValues.i32Field("m_MaterialSetId").value_or(0);
                variation.color = variationValues.i32Field("m_ColorId").value_or(0);
                variationTab.push_back(std::move(variation));
            }

            shape.variants.push_back(std::move(variationTab));
        }

        shapes_.push_back(std::move(shape));
    }

    // m_SpawnData (rabbids::Entity_ChoosenSpawnData): what the reset (0x1026E790) leaves
    const reflx::View spawnValues = values.structField("m_SpawnData");
    spawn_.skinColor = enumValue(spawnValues, "m_SkinColor");
    spawn_.upBodyColor = enumValue(spawnValues, "m_UpBodyColor");
    spawn_.lowBodyColor = enumValue(spawnValues, "m_LowBodyColor");
}

void Shape_Manager::reset() {
    // 0x1027C7F0
    puppet_ = nullptr;
    puppetType_ = 0;
    headLink_ = -1;
    head_ = nullptr;

    // 0x1026E790
    spawn_.shape = -1;
    spawn_.head = 0;
    spawn_.skinSet = 0;
    spawn_.upBodyMat = 0;
    spawn_.lowBodyMat = 0;
    spawn_.accessory = 0;
    spawn_.hasHat = false;
    accessoryLink_ = -1;
    accessory_ = nullptr;
    noChannels_ = false;                                       // +0xF1
    drawMaskOn_ = drawMaskShapes_ = drawMaskPending_ = false;  // +0xA0..+0xA2
}

Shape_Manager::SpawnData Shape_Manager::spawnDataOf(const reflx::View& spawn) {
    // 0x1026E7C0: the shape (+0x10), the seven enums' values (+0x14..+0x48), +0x4C and +0x50
    SpawnData data;
    data.shape = spawn.i32Field("m_ShapeIdx").value_or(-1);
    data.head = enumValue(spawn, "m_HeadId");
    data.skinSet = enumValue(spawn, "m_SkinSet");
    data.skinColor = enumValue(spawn, "m_SkinColor");
    data.upBodyMat = enumValue(spawn, "m_UpBodyMat");
    data.upBodyColor = enumValue(spawn, "m_UpBodyColor");
    data.lowBodyMat = enumValue(spawn, "m_LowBodyMat");
    data.lowBodyColor = enumValue(spawn, "m_LowBodyColor");
    data.accessory = spawn.i32Field("m_AccessoryIdx").value_or(0);
    data.hasHat = spawn.boolField("m_bHasHat").value_or(false);

    return data;
}

void Shape_Manager::picksMake(i32 /*shape: [ebp+8], not read*/, i32 variant, i32 head, i32 skinSet, i32 skinColor,
                              i32 /*colours: only ever 0*/) {
    // 0x1027B110 (the shape argument, [ebp+8], isn't read)
    const CharactersCyclingManager* characters = CharactersCyclingManager::instance();
    if (spawn_.head == 0 && m_HeadsListId != 0 && !lookForced_) {
        // (with `head` nonzero, 0x102BD040's list entry of that index: [I] not mirrored, never here)
        spawn_.head = head == 0 && characters ? characters->listPick(kListHeads, m_HeadsListId) : 0;
    }

    spawn_.skinSet = skinSet;      // +0x64
    spawn_.skinColor = skinColor;  // +0x6C
    if (spawn_.shape != -1 || lookForced_) return;

    const size_t shapeCount = shapes_.size();
    if (shapeCount < 2) {
        if (shapeCount > 0) spawn_.shape = 0;
    } else {
        // The weights' sum as 0x102C78B0's: four lanes, (2 + 0) + (3 + 1), then the rest in order
        f32 sum = 0;
        size_t i = 0;
        if (shapeCount > 3) {
            f32 lane0 = 0, lane1 = 0, lane2 = 0, lane3 = 0;
            const size_t whole = shapeCount - (shapeCount & 3);
            for (; i < whole; i += 4) {
                lane0 = lane0 + shapes_[i].weight;
                lane1 = lane1 + shapes_[i + 1].weight;
                lane2 = lane2 + shapes_[i + 2].weight;
                lane3 = lane3 + shapes_[i + 3].weight;
            }

            sum = (lane2 + lane0) + (lane3 + lane1);
        }

        for (; i < shapeCount; i++) sum = sum + shapes_[i].weight;

        f32 draw = g_zd_RandomTable.next() * sum;
        for (size_t k = 0; k < shapeCount; k++) {
            draw = draw - shapes_[k].weight;
            if (draw <= 0.0f) {
                spawn_.shape = i32(k);
                break;
            }
        }
    }

    if (spawn_.shape == -1 || lookForced_ || spawn_.lowBodyColor != 0 || spawn_.upBodyColor != 0 ||
        spawn_.upBodyMat != 0 || spawn_.lowBodyMat != 0)
        return;

    ShapeData& shape = shapes_[size_t(spawn_.shape)];
    const i32 variantCount = i32(shape.variants.size());
    if (variantCount <= 0) return;
    if (variant == -1 || variantCount <= variant) variant = randomRange(0, variantCount);  // 0x10046D90
    shape.variantIndex = variant;

    for (Variation& variation : shape.variants[size_t(variant)]) {
        if (variation.key == kSkinSetEnum) {
            variation.materialSet = characters ? characters->listPick(kListSkinSets, variation.id) : 0;

            // 0x102BD1F0: the material set's textile set (the characters manager's +0xE8, 0x102C84E0;
            // the DLL has no null test, every level's kit has one), whose materials become the body's
            // material picks (0x102FE270: the enum copied), the lower body's for body part 2, the
            // upper's for 4. The setup's colour picks read them (0x10279D90)
            const EnumTextileSetManager* textileSets = characters ? characters->textileSets() : nullptr;
            const EnumTextileSetManager::TextileSet* textileSet =
                textileSets ? textileSets->find(variation.materialSet) : nullptr;

            if (textileSet) {
                const bool upper = containsBodyPart(variation.bodyParts, kBodyPartUpper);
                const bool lower = containsBodyPart(variation.bodyParts, kBodyPartLower);  // 0x1027A470
                if (lower) spawn_.lowBodyMat = textileSet->lowBody;                        // +0x84
                if (upper) spawn_.upBodyMat = textileSet->upBody;                          // +0x74
            }
        } else if (variation.key == kTextileEnum) {
            const bool upper = containsBodyPart(variation.bodyParts, kBodyPartUpper);
            const bool lower = containsBodyPart(variation.bodyParts, kBodyPartLower);
            variation.color = characters ? characters->listPick(kListColours, variation.id) : 0;
            if (lower) spawn_.lowBodyColor = variation.color;
            if (upper) spawn_.upBodyColor = variation.color;
        }
    }
}

i32 Shape_Manager::variantIndex() const {
    return spawn_.shape >= 0 && size_t(spawn_.shape) < shapes_.size() ? shapes_[size_t(spawn_.shape)].variantIndex : -1;
}

// ---------------------------------------------------------------------------------------------------------------
// The head and the accessory: release, render control, lookups

void Shape_Manager::release() {
    // 0x1027AF40
    if (!head_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (puppet_) {
        MDF* table = ai.OBJ_MDFGet(puppet_, kTable, 0);
        if (headLink_ != -1 && ai.TBL_LinkExists(table, headLink_) != 0) ai.TBL_LinkDestroy(table, headLink_);
        headLink_ = -1;
        if (accessoryLink_ != -1 && ai.TBL_LinkExists(table, accessoryLink_) != 0)
            ai.TBL_LinkDestroy(table, accessoryLink_);
        accessoryLink_ = -1;
    }

    if (OBJ* headObject = ai.SCR_ObjRefResolve(head_)) ai.OBJ_DestroyRequest(headObject);
    head_ = nullptr;
    if (OBJ* accessoryObject = accessory_ ? ai.SCR_ObjRefResolve(accessory_) : nullptr)
        ai.OBJ_DestroyRequest(accessoryObject);
}

void Shape_Manager::renderControlChanged(ai::Model* model) {
    // 0x102788D0 -> 0x1027B090: the object's (+0x1C) vt+0x70 (its render bit 0x20) and vt+0x68 (its
    // applied bit 0x400), then 0x10278EB0(applied, render)
    auto* self = dynamic_cast<Shape_Manager*>(model);
    if (!self || !self->object) return;
    self->partsControlSet(self->object->controlAppliedGet(), self->object->controlRenderGet());
}

void Shape_Manager::partsControlSet(bool apply, bool render) {
    // 0x10278EB0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (OBJ* part : {headObject(), accessoryObject()}) {
        if (!part) continue;
        ai.OBJ_ControlApplySet(part, apply ? 1 : 0);
        ai.OBJ_ControlRenderSet(part, render ? 1 : 0);
    }
}

OBJ* Shape_Manager::headObject() const { return head_ ? g_AIFunctionTable->SCR_ObjRefResolve(head_) : nullptr; }

OBJ* Shape_Manager::accessoryObject() const {
    return accessory_ ? g_AIFunctionTable->SCR_ObjRefResolve(accessory_) : nullptr;
}

OBJ* Shape_Manager::partObject(i32 bodyPart) const {
    // 0x1027AE30 with 0x1027A9A0 and 0x1027ADC0
    const ObjectDefinition* definition = nullptr;
    for (const ObjectDefinition& candidate : objects_)
        if (candidate.bodyPartType == bodyPart && candidate.puppet == puppetType_) {
            definition = &candidate;
            break;
        }

    if (!definition || definition->channel == -1 || definition->id == -1 || !puppet_) return nullptr;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* part = ai.TBL_ObjGetById(ai.OBJ_MDFGet(puppet_, kTable, 0), i64(i32(channelBone(definition->channel))),
                                  definition->id);

    if (accessory_ && bodyPart == kBodyPartHat && part && part == ai.SCR_ObjRefResolve(accessory_)) return nullptr;

    return part;
}

i32 Shape_Manager::partSub(i32 bodyPart, i32 subEnum) const {
    for (const ObjectDefinition& definition : objects_)
        if (definition.bodyPartType == bodyPart && definition.puppet == puppetType_) {  // 0x1027A9A0
            for (const auto& [candidateEnum, index] : definition.subs)                  // 0x1027AA10
                if (candidateEnum == subEnum) return index;
            return -1;
        }

    return -1;
}

OBJ* Shape_Manager::torchObjectGet() const {
    // Casual_Third_H_M_Reg_TEST.shp shape 18 and Casual_Third_H_F_Reg.shp shape 19
    // each link ChCom_H_M_Reg_Accs_flashlight_00.obj at Spine2, id 1. The link
    // is made by TBL_SetShape (0x69EC70); it is not a Shape_Manager body part.
    return puppet_ ? g_AIFunctionTable->TBL_ObjGetById(g_AIFunctionTable->OBJ_MDFGet(puppet_, kTable, 0), kSpine2, 1)
                   : nullptr;
}

i32 Shape_Manager::regionOf(OBJ* object, MDF* table) const {
    // 0x1027A8C0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (const ObjectDefinition& definition : objects_)
        if (ai.TBL_ObjGetById(table, i64(i32(channelBone(definition.channel))), definition.id) == object)
            return definition.bodyPartType;

    return 0;
}

// ---------------------------------------------------------------------------------------------------------------
// The set-up on a puppet (0x10278FD0)

void Shape_Manager::puppetSetup(OBJ* other, OBJ* puppet, i32 kind, bool accessories) {
    // 0x10278FD0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    CharactersCyclingManager* characters = CharactersCyclingManager::instance();
    puppet_ = puppet;    // 0x1000B810: +0xAC
    puppetType_ = kind;  // +0xB0
    if (spawn_.shape == -1) picksMake(-1, -1, 0, 0, 0, 0);  // 0x1027B110(-1, -1, 0, 0, 0, 0)

    if (!puppet || spawn_.shape == -1) {
        setupState_ = 2;
    } else {
        MDF* table = ai.OBJ_MDFGet(puppet, kTable, 0);
        const i64 tableShapeCount = ai.TBL_NumShapesGet(table);

        if (spawn_.shape < tableShapeCount) ai.TBL_SetShape(table, spawn_.shape);

        // The rest only when m_ShapesTab has as many shapes as the table (+0x50 == n)
        if (spawn_.shape < tableShapeCount && i64(shapes_.size()) == tableShapeCount) {
            garmentsApply(characters);

            bool linked = true;
            if (!head_) {
                headObjectMake(table, kind, accessories, characters);
                linked = head_ != nullptr;
            }

            if (linked) headLinkMake(other, table, kind);
        }

        setupState_ = 0;
    }

    if (puppet && kind == kFirstPerson) partsShow(kBodyPartLower, false);  // 0x1027B7F0(2, 0)
    setUp_ = true;
}

// The colours and materials: with no material or colour picked (+0x8C, +0x84, +0x7C,
// +0x74 all 0), each variation's (0x10278F60, no random); else the body's materials
// (0x10279D90(+0x74, +0x84)) and colours (0x102794E0(+0x7C, +0x8C), no random).
// 0x10279D90 picks, for the upper then the lower body, a material's colour when it has
// none yet: the material's colour list (0x102BCE70, m_DependancyId), one draw of the
// list's (0x102BD180(3, list)). The selected material and colour reach the
// visual through 0x102BD130, 0x10279F80 and 0x1027A270 below.
void Shape_Manager::garmentsApply(const CharactersCyclingManager* characters) {
    if (spawn_.lowBodyColor == 0 && spawn_.lowBodyMat == 0 && spawn_.upBodyColor == 0 && spawn_.upBodyMat == 0) return;

    const EnumMtaManager* materials = characters ? characters->mtaManager() : nullptr;
    auto materialColourPick = [&](i32 material, i32& colour) {
        if (material == 0) return;
        const i32 colourList = materials ? materials->dependancy(material) : 0;  // 0x102BCE70
        if (colourList != 0 && colour == 0) colour = characters->listPick(kListColours, colourList);
    };

    materialColourPick(spawn_.upBodyMat, spawn_.upBodyColor);    // +0x74, +0x7C
    materialColourPick(spawn_.lowBodyMat, spawn_.lowBodyColor);  // +0x84, +0x8C

    // 0x10279D90 puts the garments' material on the sub-material their part
    // definition gives the garment (0x1027AA10(definition, 1)), none without one;
    // 0x102794E0 sets their textile colour through VIS_InstanceExtraSet. ([I, T20]
    // 0x10279F80's MATANIM_DeclareNeededMaterial and kept list aren't mirrored.)
    if (const i32 sub = partSub(kBodyPartUpper, 1); sub != -1)
        partMaterialSet(characters, partObject(kBodyPartUpper), spawn_.upBodyMat, sub);
    if (const i32 sub = partSub(kBodyPartLower, 1); sub != -1)
        partMaterialSet(characters, partObject(kBodyPartLower), spawn_.lowBodyMat, sub);
    partColourSet(characters, partObject(kBodyPartUpper), spawn_.upBodyColor, true);
    partColourSet(characters, partObject(kBodyPartLower), spawn_.lowBodyColor, true);
}

// The head, with no head object yet (+0xC0): in first person the skin coloured, in third person a head made from
// the head id's object (0x102C7850) and its skin and accessory.
void Shape_Manager::headObjectMake(MDF* table, i32 kind, bool accessories, const CharactersCyclingManager* characters) {
    EnumObjectManager* heads = characters ? characters->heads() : nullptr;
    const i32 headId = spawn_.head;
    OBJ* headTemplate = headId != 0 && heads ? heads->objectById(headId) : nullptr;  // 0x102C7850

    if (kind == kFirstPerson) {
        firstPersonSkinApply(characters);
    } else if (headId != 0 && headTemplate) {
        thirdPersonHeadMake(table, kind, accessories, characters, heads, headTemplate);
    }
}

// 0x10278FD0 -> 0x1027A0C0 colours the first-person skin: the lower part with
// the skin colour (+0x6C); the arms (4) with RGBA(0x89, 0x79, 0x75, 0xFF) when
// the skin set's (+0x64, 0x102BD1E0) head material (+8) is 11, the police
// survivor's, whatever the colour, else with the skin colour. (Its
// 0x1027A270 calls with the garment colours (+0x7C on 4, +0x8C on 2) repeat
// 0x102794E0's above.)
void Shape_Manager::firstPersonSkinApply(const CharactersCyclingManager* characters) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const EnumSkinSetManager* skinSets = characters ? characters->skinSets() : nullptr;
    const EnumSkinSetManager::SkinSet* skinSet = skinSets ? skinSets->find(spawn_.skinSet) : nullptr;

    partColourSet(characters, partObject(kBodyPartLower), spawn_.skinColor, false);
    OBJ* arms = partObject(kBodyPartUpper);

    // COLOR_SetRGBA (ABI 254, 0x64B130) packs r | g << 8 | b << 16 | a << 24 (the
    // table has no COLOR_ entries; partColourSet unpacks its colours itself likewise)
    constexpr u32 kPoliceArms = 0xFF757989u;
    if (MDF* visual =
            arms && skinSet && skinSet->head == kPoliceHeadMaterial ? ai.OBJ_MDFGet(arms, kVisual, 0) : nullptr)
        ai.VIS_InstanceColorSet(visual, kPoliceArms);
    else
        partColourSet(characters, arms, spawn_.skinColor, false);
}

// The third-person head: the shape's default head (Neck, id 1) out of sight, the head's object copied (+0xC0 its
// reference), its skin set and skin colour picked and applied, then (unless the family is the armored's) its
// accessory and the hat's part.
void Shape_Manager::thirdPersonHeadMake(MDF* table, i32 kind, bool accessories,
                                        const CharactersCyclingManager* characters, EnumObjectManager* heads,
                                        OBJ* headTemplate) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The shape's default head (Neck, id 1) out of sight
    if (OBJ* defaultHead = ai.TBL_ObjGetById(table, kNeck, 1)) ai.OBJ_ControlRenderSet(defaultHead, 0);
    head_ = ai.OBJ_ObjRefGet(ai.OBJ_Duplicate(headTemplate));

    headSkinApply(kind, characters, heads);

    if (family_ != kArmoredFamily) headAccessoryMake(table, accessories, characters, heads);
}

// Its skin set and the head material's colour (0x102BCE90, 0x102BD180(2, …),
// 0x102BD1E0, 0x102BCE70, 0x102BD180(3, …)); their application follows
// 0x10279880 and 0x1027A0C0 below.
void Shape_Manager::headSkinApply(i32 kind, const CharactersCyclingManager* characters, EnumObjectManager* heads) {
    const i32 dependancy = heads->dependancy(spawn_.head);
    if (spawn_.skinSet == 0) spawn_.skinSet = characters->listPick(kListSkinSets, dependancy);
    const EnumSkinSetManager* skinSets = characters->skinSets();
    const EnumSkinSetManager::SkinSet* skinSet = skinSets ? skinSets->find(spawn_.skinSet) : nullptr;
    if (!skinSet) return;

    const EnumMtaManager* materials = characters->mtaManager();
    const i32 colourList = materials ? materials->dependancy(skinSet->head) : 0;
    if (spawn_.skinColor == 0) spawn_.skinColor = characters->listPick(kListColours, colourList);

    // 0x10279880 puts the skin on the sub-material each part definition (the
    // head 1, the upper body 4, the lower 2) gives the skin
    // (0x1027AA10(definition, 0)), 0 without one. 0x1027A0C0 colours all
    // three instances.
    // 0x10279880 calls 0x102BD320 on each skin material for
    // kind 0. The shipped association manager maps the saved
    // survivor's human skin to zombie skin (0x102C89F0).
    const MaterialAssociationManager* associations = characters->materialAssociations();
    auto skinMaterial = [&](i32 id) {
        return kind == kThirdPerson && associations ? associations->zombieMaterial(id) : id;
    };

    auto skinSub = [this](i32 bodyPart) {
        const i32 sub = partSub(bodyPart, 0);
        return sub == -1 ? 0 : sub;
    };

    partMaterialSet(characters, headObject(), skinMaterial(skinSet->head), skinSub(kBodyPartHead));
    partMaterialSet(characters, partObject(kBodyPartUpper), skinMaterial(skinSet->upBody), skinSub(kBodyPartUpper));
    partMaterialSet(characters, partObject(kBodyPartLower), skinMaterial(skinSet->lowBody), skinSub(kBodyPartLower));
    partColourSet(characters, headObject(), spawn_.skinColor, false);
    partColourSet(characters, partObject(kBodyPartUpper), spawn_.skinColor, false);
    partColourSet(characters, partObject(kBodyPartLower), spawn_.skinColor, false);
}

// The head's accessory: with `accessories` and none picked (+0x94) one from the head's accessory list, its object
// copied and linked to the table on Head (+0xE8; +0xE4 its reference) and rendered; the hat's part shown half the
// time when there's no accessory.
void Shape_Manager::headAccessoryMake(MDF* table, bool accessories, const CharactersCyclingManager* characters,
                                      EnumObjectManager* heads) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    bool none = false;
    const i32 accessoryList = heads->headAccessoryList(spawn_.head);  // 0x102BCE20

    if (accessoryList == 0) {
        none = true;
    } else {
        if (accessories && spawn_.accessory == 0 && !lookForced_)
            spawn_.accessory = characters->listPick(kListAccessories, accessoryList);
        if (spawn_.accessory == 0) {
            none = true;
        } else if (EnumObjectManager* accessoryObjects = characters->accessories()) {
            if (OBJ* accessoryTemplate = accessoryObjects->objectById(spawn_.accessory)) {
                OBJ* accessory = ai.OBJ_Duplicate(accessoryTemplate);
                accessoryLink_ = ai.TBL_LinkCreate(table, kHead, accessory);
                ai.OBJ_ControlRenderSet(accessory, 1);
                accessory_ = ai.OBJ_ObjRefGet(accessory);
            }
        }
    }

    if (OBJ* hatPart = partObject(kBodyPartHat)) {
        if (accessories && !lookForced_) spawn_.hasHat = none ? randomRange(0, kHatRollRange) < kHatRollShown : false;
        ai.OBJ_ControlRenderSet(hatPart, spawn_.hasHat ? 1 : 0);
    }
}

// The other puppet's link to this head undone (0x10278FD0 with `other`), then the
// head linked to the table on Neck and rendered unless in first person
void Shape_Manager::headLinkMake(OBJ* other, MDF* table, i32 kind) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (other) {
        MDF* otherTable = ai.OBJ_MDFGet(other, kTable, 0);
        if (headLink_ != -1 && ai.TBL_LinkExists(otherTable, headLink_) != 0) ai.TBL_LinkDestroy(otherTable, headLink_);
        headLink_ = -1;
    }

    OBJ* headObject = ai.SCR_ObjRefResolve(head_);
    headLink_ = ai.TBL_LinkCreate(table, kNeck, headObject);
    ai.OBJ_ControlRenderSet(headObject, kind != kFirstPerson ? 1 : 0);
}

// ---------------------------------------------------------------------------------------------------------------
// The parts by body part

void Shape_Manager::partSlot(i32 bodyPart, i32* channel, i32* id) const {
    // 0x1027AAC0 (0x1027A9A0: the first entry of that body part and the puppet's kind)
    *channel = -1;
    *id = -1;
    for (const ObjectDefinition& definition : objects_)
        if (definition.bodyPartType == bodyPart && definition.puppet == puppetType_) {
            *channel = definition.channel;
            *id = definition.id;
            return;
        }
}

u32 Shape_Manager::channelBoneGet(i32 channel) { return channelBone(channel); }

void Shape_Manager::partsShow(u32 bodyParts, bool show) {
    // 0x1027B7F0: only with a puppet; the first match only
    if (!puppet_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (const ObjectDefinition& definition : objects_) {
        if (!(u32(definition.bodyPartType) & bodyParts) || puppetType_ != definition.puppet) continue;
        MDF* table = ai.OBJ_MDFGet(puppet_, kTable, 0);
        if (OBJ* part = ai.TBL_ObjGetById(table, i64(i32(channelBone(definition.channel))), definition.id)) {
            ai.OBJ_ControlRenderSet(part, show ? 1 : 0);
            ai.OBJ_ControlApplySet(part, show ? 1 : 0);
        }

        return;
    }
}

void Shape_Manager::partMaterialLevelSet(u32 bodyParts, i32 sub, i32 level) {
    // 0x1027B660: the first matching object of this puppet kind, its visual's animation.
    if (!puppet_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (const ObjectDefinition& definition : objects_) {
        if (!(u32(definition.bodyPartType) & bodyParts) || puppetType_ != definition.puppet) continue;
        MDF* table = ai.OBJ_MDFGet(puppet_, kTable, 0);
        OBJ* part = ai.TBL_ObjGetById(table, i64(i32(channelBone(definition.channel))), definition.id);
        MDF* visual = part ? ai.OBJ_MDFGet(part, kVisual, 0) : nullptr;
        const i64 anim = visual ? ai.MATANIM_CreateInstanceAnim(visual, sub) : 0;

        if (anim) {
            if (level != -1) ai.MATANIM_SetInt(anim, -1, kLevelEnable, 0);
            ai.MATANIM_SetInt(anim, level, kLevelEnable, 1);
        }

        return;
    }
}

// ---------------------------------------------------------------------------------------------------------------
// The update and the draw masks

void Shape_Manager::update(f32) {
    // 0x10278D90
    if (setUp_ && puppet_) {
        setupState_++;
        if (setupState_ > 1) {
            channelMapBuild(puppet_);
            setUp_ = false;
            if (!noChannels_) {
                // 0x10278D90: after the map is made, the AI manager's weather
                // state (+0x84/+0xDC) selects the matching rain channel.
                if (const WeatherManager* weather = WeatherManager::instance(); weather && weather->state())
                    channelSet(weather->state(), true, kAllRegions);
                const std::vector<QueuedChannelSet> queued = std::move(queued_);
                queued_.clear();
                for (const QueuedChannelSet& call : queued) channelSet(call.channel, call.on, call.regions);
            }
        }
    }

    // 0x10278D90's end: with +0xA2 and a live puppet, the parts' draw masks, the flag cleared
    if (drawMaskPending_ && puppet_) {
        drawMasksApply();
        drawMaskPending_ = false;
    }
}

void Shape_Manager::drawMasksSet(bool on, bool shapes, OBJ* puppet) {
    // 0x1007F720
    drawMaskOn_ = on;
    drawMaskShapes_ = shapes;
    drawMaskPending_ = true;
    if (!puppet_) puppet_ = puppet;
}

void Shape_Manager::drawMasksApply() {
    // 0x1027B950
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MDF* table = puppet_ ? ai.OBJ_MDFGet(puppet_, kTable, 0) : nullptr;
    if (!table || !drawMaskShapes_) return;

    const i64 maskSet = drawMaskOn_ ? kDepthRangeDrawMask : 0;
    const i64 maskClear = drawMaskOn_ ? 0 : kDepthRangeDrawMask;
    const i64 shapeObjectCount = ai.TBL_NumShapeObjsGet(table);

    if (shapeObjectCount > 0) {
        std::vector<OBJ*> objects(size_t(shapeObjectCount), nullptr);
        ai.TBL_ShapeObjsGet(table, objects.data(), shapeObjectCount);
        for (OBJ* shapeObject : objects) {
            const i64 modifierCount = ai.OBJ_MdfCountGet(shapeObject);
            for (i64 rank = 0; rank < modifierCount; rank++)
                if (MDF* modifier = ai.OBJ_MdfByRankGet(shapeObject, rank);
                    modifier && ai.MDF_GetType(modifier) == kVisual)
                    ai.VIS_DrawMaskSet(modifier, maskSet, maskClear);
        }
    }

    for (const OBJRef* ref : {head_, accessory_})
        if (OBJ* refObject = ref ? entryObject(ref) : nullptr)
            if (MDF* visual = ai.OBJ_MDFGet(refObject, kVisual, 0)) ai.VIS_DrawMaskSet(visual, maskSet, maskClear);
}

// ---------------------------------------------------------------------------------------------------------------
// The material animation channels

// rabbids::Shape_Manager's material animation channels (docs/gameplay/gore.md 7.1; docs/formats/
// material.md, Material animation instances): the map of its puppet's parts' material animation levels
// by group, made at the second update after the set-up (0x10278D90 -> 0x1027A4B0), and the calls that
// switch a group on or off by region, set or read one of its parameters (0x1027B550, 0x1027B490,
// 0x1027AB70), which the puppets forward (0x102742D0, 0x102742F0, 0x10274290).

void Shape_Manager::channelAdd(OBJ* object, MDF* visual, i64 inst, i64 sub, i64 level, i32 region, i32 group) {
    // 0x10279720: the group's node (made with its state off), the entry appended (its object's
    // reference, 0x1000B810); group 0's state on
    Channel& channel = channels_[group];
    channel.entries.push_back({g_AIFunctionTable->OBJ_ObjRefGet(object), visual, sub, level, inst, region});
    if (group == 0) channel.on = true;
}

void Shape_Manager::channelMapBuild(OBJ* puppet) {
    // 0x1027A4B0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    channels_.clear();

    // One object's first visual: each .mat entry's instance and each of its levels
    auto add = [&](OBJ* object, MDF* table, bool shape) {
        MDF* visual = object ? ai.OBJ_MDFGet(object, kVisual, 0) : nullptr;
        if (!visual) return;
        const i64 subCount = ai.MAT_SubCountGet(ai.VIS_MaterialGet(visual));

        // the shape objects' region (0x1027A8C0), the head's and the accessory's 1
        const i32 region = shape ? regionOf(object, table) : 1;
        for (i64 sub = 0; sub < subCount; sub++) {
            const i64 inst = ai.MATANIM_CreateInstanceAnim(visual, sub);
            if (!inst) continue;
            const i64 levelCount = ai.MATANIM_GetInt(inst, 0, kLevelCount);
            for (i64 level = 0; level < levelCount; level++)
                channelAdd(object, visual, inst, sub, level, region,
                           i32(ai.MATANIM_CustomBitsGetInst(visual, inst, level)));
        }
    };

    if (MDF* table = puppet ? ai.OBJ_MDFGet(puppet, kTable, 0) : nullptr) {
        const i64 shapeObjectCount = ai.TBL_NumShapeObjsGet(table);
        if (shapeObjectCount > 0) {
            std::vector<OBJ*> objects(size_t(shapeObjectCount), nullptr);
            ai.TBL_ShapeObjsGet(table, objects.data(), shapeObjectCount);
            for (OBJ* shapeObject : objects) add(shapeObject, table, true);
        }
    }

    if (head_) add(ai.SCR_ObjRefResolve(head_), nullptr, false);
    if (accessory_) add(ai.SCR_ObjRefResolve(accessory_), nullptr, false);
}

void Shape_Manager::channelSet(i32 channel, bool on, u32 regions) {
    // 0x1027B550
    auto found = channels_.find(channel);
    if (found == channels_.end()) {
        if (channels_.empty() && !noChannels_) queued_.push_back({channel, regions, on});  // 0x1026B9C0
        return;
    }

    Channel& group = found->second;
    if (group.on == on) return;
    group.on = on;
    for (const ChannelEntry& entry : group.entries)
        if (entryObject(entry.object) && entry.visual && entry.inst && (u32(entry.region) & regions))
            g_AIFunctionTable->MATANIM_SetInt(entry.inst, i32(entry.level), kLevelEnable, on ? 1 : 0);
}

void Shape_Manager::channelFloatSet(i32 channel, i32 param, f32 value) {
    // 0x1027B490
    auto found = channels_.find(channel);
    if (found == channels_.end()) return;
    for (const ChannelEntry& entry : found->second.entries)
        if (entryObject(entry.object) && entry.visual && entry.inst)
            g_AIFunctionTable->MATANIM_SetFloat(entry.inst, entry.level, param, value);
}

f32 Shape_Manager::channelFloatGet(i32 channel, i32 param) const {
    // 0x1027AB70
    auto found = channels_.find(channel);
    if (found == channels_.end()) return 0.0f;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (const ChannelEntry& entry : found->second.entries) {
        OBJ* entryObj = entryObject(entry.object);
        if (!entryObj || !ai.OBJ_IsRender(entryObj) || !entry.visual || !entry.inst) continue;
        if (i32(ai.MATANIM_GetInt(entry.inst, entry.level, kLevelEnable)) == 0) continue;  // (its low 32 bits)
        return ai.MATANIM_GetFloat(entry.inst, entry.level, param);
    }

    return 0.0f;
}

i32 Shape_Manager::channelProjectionAdd(i32 region, i32 channel, const TextureProjectorDesc* desc, i32 rank,
                                        bool attach) {
    // 0x10279FF0
    auto found = channels_.find(channel);
    if (found == channels_.end()) return 0;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    i32 reached = 0;
    for (const ChannelEntry& entry : found->second.entries) {
        if (entry.region != region || !entry.visual) continue;
        ai.MATANIM_SetInt(entry.inst, i32(entry.level), kLevelEnable, 1);
        ai.MATANIM_AddProjDesc(entry.inst, entry.level, desc, rank, attach ? 1 : 0);
        reached++;
    }

    return reached;
}

i32 Shape_Manager::channelEntries(i32 channel, u32 regions) const {
    auto found = channels_.find(channel);
    i32 count = 0;
    if (found != channels_.end())
        for (const ChannelEntry& entry : found->second.entries) count += (u32(entry.region) & regions) ? 1 : 0;

    return count;
}

bool Shape_Manager::channelOn(i32 channel) const {
    auto found = channels_.find(channel);
    return found != channels_.end() && found->second.on;
}

}  // namespace Rabbids
