#include "Rabbids/Puppet/Outfits/Shape_Manager.h"

#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/Puppet/Outfits/EnumManagers.h"
#include "Rabbids/Managers/material_association_manager.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Library/Random.h"
#include "Rabbids/Reflection/Tuning.h"

// Shape_Manager (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Shape_Manager.cpp                  (no class of its own)
//   Shape_Manager.cpp         (no class of its own)

namespace Rabbids {

namespace {
constexpr i64 kTable = 7;  // the TBL modifier's component class
constexpr i64 kNeck = i64(i32(0x8023796Du)), kHead = 0x07C159A2;
constexpr u32 kSkinSetEnum = 0x38D01994, kTextileEnum = 0x38D01995;

// 0x1027AB00: m_Channel's bones
u32 channelBone(i32 channel) {
    switch (channel) {
        case 0:
            return 0xDED10611;  // Hips
        case 1:
            return 0x07C159A2;  // Head
        case 2:
            return 0x8F39FA4E;  // Spine1
        case 3:
            return 0x530EC1CB;  // Spine
        case 4:
            return 0xF6BB36C7;  // LeftEye_FACE
        case 5:
            return 0x2DFB118A;  // RightEye_FACE
        case 6:
            return 0x1630ABF4;  // Spine2
        default:
            return 0;
    }
}

i32 enumValue(const reflx::View& v, const char* name) { return v.structField(name).i32Field("m_value").value_or(0); }
u32 enumKey(const reflx::View& v, const char* name) { return v.structField(name).u32Field("m_enumKey").value_or(0); }

bool has(const std::vector<i32>& v, i32 x) {
    for (i32 e : v)
        if (e == x) return true;
    return false;
}
}  // namespace

Shape_Manager::Shape_Manager(const reflx::View& values) {
    m_HeadsListId = enumValue(values, "m_HeadsListId");

    // m_Objects (0x10277B20: rabbids::ObjectDefinition, 0x24 bytes each)
    for (size_t i = 0, n = values.arraySize("m_Objects"); i < n; i++) {
        const reflx::View d = values.element("m_Objects", i);
        const Tuning t(d, "rabbids::ObjectDefinition");
        const reflx::View id = d.structField("m_ObjectId");
        const Tuning ti(id, "rabbids::ObjectId");

        objects_.push_back(
            {t.i("m_BodyPartType"), ti.i("m_Puppet"), ti.i("m_Id"), ti.i("m_Channel"), ti.b("m_DisplayObject"), {}});
        for (size_t k = 0, m = d.arraySize("m_SubTab"); k < m; k++) {
            const Tuning ts(d.element("m_SubTab", k), "rabbids::ObjectSubId");
            objects_.back().subs.emplace_back(ts.i("m_SubEnum"), ts.i("m_SubIndex"));
        }
    }

    // m_ShapesTab (rabbids::ShapeData)
    for (size_t i = 0, n = values.arraySize("m_ShapesTab"); i < n; i++) {
        const reflx::View d = values.element("m_ShapesTab", i);
        ShapeData s;
        s.weight = d.f32Field("m_Weight").value_or(0.0f);
        s.variantIndex = d.i32Field("m_VariantIndex").value_or(-1);
        for (size_t k = 0, m = d.arraySize("m_VariantsList"); k < m; k++) {
            const reflx::View v = d.element("m_VariantsList", k);
            std::vector<Variation> tab;
            for (size_t j = 0, c = v.arraySize("m_VariationTab"); j < c; j++) {
                const reflx::View e = v.element("m_VariationTab", j);
                Variation var;
                var.id = enumValue(e, "m_VariationId");
                var.key = enumKey(e, "m_VariationId");
                for (size_t b = 0, nb = e.arraySize("m_BodyParts"); b < nb; b++)
                    if (auto x = e.keyElement("m_BodyParts", b)) var.bodyParts.push_back(i32(*x));
                var.materialSet = e.i32Field("m_MaterialSetId").value_or(0);
                var.color = e.i32Field("m_ColorId").value_or(0);
                tab.push_back(std::move(var));
            }

            s.variants.push_back(std::move(tab));
        }

        shapes_.push_back(std::move(s));
    }

    // m_SpawnData (rabbids::Entity_ChoosenSpawnData): what the reset (0x1026E790) leaves
    const reflx::View sd = values.structField("m_SpawnData");
    spawn_.skinColor = enumValue(sd, "m_SkinColor");
    spawn_.upBodyColor = enumValue(sd, "m_UpBodyColor");
    spawn_.lowBodyColor = enumValue(sd, "m_LowBodyColor");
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
    noChannels_ = false;  // +0xF1
    drawMaskOn_ = drawMaskShapes_ = drawMaskPending_ = false;  // +0xA0..+0xA2
}

Shape_Manager::SpawnData Shape_Manager::spawnDataOf(const reflx::View& spawn) {
    // 0x1026E7C0: the shape (+0x10), the seven enums' values (+0x14..+0x48), +0x4C and +0x50
    SpawnData d;
    d.shape = spawn.i32Field("m_ShapeIdx").value_or(-1);
    auto e = [&](const char* name) { return spawn.structField(name).i32Field("m_value").value_or(0); };
    d.head = e("m_HeadId");
    d.skinSet = e("m_SkinSet");
    d.skinColor = e("m_SkinColor");
    d.upBodyMat = e("m_UpBodyMat");
    d.upBodyColor = e("m_UpBodyColor");
    d.lowBodyMat = e("m_LowBodyMat");
    d.lowBodyColor = e("m_LowBodyColor");
    d.accessory = spawn.i32Field("m_AccessoryIdx").value_or(0);
    d.hasHat = spawn.boolField("m_bHasHat").value_or(false);

    return d;
}

void Shape_Manager::picksMake(i32, i32 variant, i32 head, i32 skinSet, i32 skinColor, i32) {
    // 0x1027B110 (the shape argument, [ebp+8], isn't read)
    const CharactersCyclingManager* ccm = CharactersCyclingManager::instance();
    if (spawn_.head == 0 && m_HeadsListId != 0) {
        // (with `head` nonzero, 0x102BD040's list entry of that index: [I] not mirrored, never here)
        spawn_.head = head == 0 && ccm ? ccm->listPick(1, m_HeadsListId) : 0;
    }

    spawn_.skinSet = skinSet;      // +0x64
    spawn_.skinColor = skinColor;  // +0x6C
    if (spawn_.shape != -1) return;
    const size_t n = shapes_.size();
    if (n < 2) {
        if (n > 0) spawn_.shape = 0;
    } else {
        // The weights' sum as 0x102C78B0's: four lanes, (2 + 0) + (3 + 1), then the rest in order
        f32 sum = 0;
        size_t i = 0;
        if (n > 3) {
            f32 s0 = 0, s1 = 0, s2 = 0, s3 = 0;
            const size_t whole = n - (n & 3);
            for (; i < whole; i += 4) {
                s0 = s0 + shapes_[i].weight;
                s1 = s1 + shapes_[i + 1].weight;
                s2 = s2 + shapes_[i + 2].weight;
                s3 = s3 + shapes_[i + 3].weight;
            }

            sum = (s2 + s0) + (s3 + s1);
        }

        for (; i < n; i++) sum = sum + shapes_[i].weight;
        f32 r = g_zd_RandomTable.next() * sum;
        for (size_t k = 0; k < n; k++) {
            r = r - shapes_[k].weight;
            if (r <= 0.0f) {
                spawn_.shape = i32(k);
                break;
            }
        }
    }

    if (spawn_.shape == -1 || spawn_.lowBodyColor != 0 || spawn_.upBodyColor != 0 || spawn_.upBodyMat != 0 ||
        spawn_.lowBodyMat != 0)
        return;
    ShapeData& s = shapes_[size_t(spawn_.shape)];
    const i32 count = i32(s.variants.size());
    if (count <= 0) return;
    if (variant == -1 || count <= variant) variant = randomRange(0, count);  // 0x10046D90
    s.variantIndex = variant;
    for (Variation& v : s.variants[size_t(variant)]) {
        if (v.key == kSkinSetEnum) {
            v.materialSet = ccm ? ccm->listPick(2, v.id) : 0;

            // 0x102BD1F0: the material set's textile set (the characters manager's +0xE8, 0x102C84E0;
            // the DLL has no null test, every level's kit has one), whose materials become the body's
            // material picks (0x102FE270: the enum copied), the lower body's for body part 2, the
            // upper's for 4. The setup's colour picks read them (0x10279D90)
            const EnumTextileSetManager* sets = ccm ? ccm->textileSets() : nullptr;
            if (const EnumTextileSetManager::TextileSet* set = sets ? sets->find(v.materialSet) : nullptr) {
                const bool upper = has(v.bodyParts, 4), lower = has(v.bodyParts, 2);  // 0x1027A470
                if (lower) spawn_.lowBodyMat = set->lowBody;                         // +0x84
                if (upper) spawn_.upBodyMat = set->upBody;                           // +0x74
            }
        } else if (v.key == kTextileEnum) {
            const bool upper = has(v.bodyParts, 4), lower = has(v.bodyParts, 2);
            v.color = ccm ? ccm->listPick(3, v.id) : 0;
            if (lower) spawn_.lowBodyColor = v.color;
            if (upper) spawn_.upBodyColor = v.color;
        }
    }
}

i32 Shape_Manager::variantIndex() const {
    return spawn_.shape >= 0 && size_t(spawn_.shape) < shapes_.size() ? shapes_[size_t(spawn_.shape)].variantIndex : -1;
}

void Shape_Manager::release() {
    // 0x1027AF40
    if (!head_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (puppet_) {
        MDF* table = ai.OBJ_MDFGet(puppet_, 7, 0);
        if (headLink_ != -1 && ai.TBL_LinkExists(table, headLink_) != 0) ai.TBL_LinkDestroy(table, headLink_);
        headLink_ = -1;
        if (accessoryLink_ != -1 && ai.TBL_LinkExists(table, accessoryLink_) != 0)
            ai.TBL_LinkDestroy(table, accessoryLink_);
        accessoryLink_ = -1;
    }

    if (OBJ* o = ai.SCR_ObjRefResolve(head_)) ai.OBJ_DestroyRequest(o);
    head_ = nullptr;
    if (OBJ* o = accessory_ ? ai.SCR_ObjRefResolve(accessory_) : nullptr) ai.OBJ_DestroyRequest(o);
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
    for (OBJ* o : {headObject(), accessoryObject()}) {
        if (!o) continue;
        ai.OBJ_ControlApplySet(o, apply ? 1 : 0);
        ai.OBJ_ControlRenderSet(o, render ? 1 : 0);
    }
}

OBJ* Shape_Manager::headObject() const { return head_ ? g_AIFunctionTable->SCR_ObjRefResolve(head_) : nullptr; }
OBJ* Shape_Manager::accessoryObject() const {
    return accessory_ ? g_AIFunctionTable->SCR_ObjRefResolve(accessory_) : nullptr;
}

OBJ* Shape_Manager::partObject(i32 bodyPart) const {
    // 0x1027AE30 with 0x1027A9A0 and 0x1027ADC0
    const ObjectDefinition* d = nullptr;
    for (const ObjectDefinition& o : objects_)
        if (o.bodyPartType == bodyPart && o.puppet == puppetType_) {
            d = &o;
            break;
        }
    if (!d || d->channel == -1 || d->id == -1 || !puppet_) return nullptr;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* o = ai.TBL_ObjGetById(ai.OBJ_MDFGet(puppet_, kTable, 0), i64(i32(channelBone(d->channel))), d->id);
    if (accessory_ && bodyPart == 0x40 && o && o == ai.SCR_ObjRefResolve(accessory_)) return nullptr;

    return o;
}

i32 Shape_Manager::partSub(i32 bodyPart, i32 subEnum) const {
    for (const ObjectDefinition& o : objects_)
        if (o.bodyPartType == bodyPart && o.puppet == puppetType_) {  // 0x1027A9A0
            for (const auto& [e, index] : o.subs)                         // 0x1027AA10
                if (e == subEnum) return index;
            return -1;
        }

    return -1;
}

OBJ* Shape_Manager::torchObjectGet() const {
    // Casual_Third_H_M_Reg_TEST.shp shape 18 and Casual_Third_H_F_Reg.shp shape 19
    // each link ChCom_H_M_Reg_Accs_flashlight_00.obj at Spine2, id 1. The link
    // is made by TBL_SetShape (0x69EC70); it is not a Shape_Manager body part.
    return puppet_ ? g_AIFunctionTable->TBL_ObjGetById(g_AIFunctionTable->OBJ_MDFGet(puppet_, kTable, 0), 0x1630ABF4, 1)
                   : nullptr;
}

i32 Shape_Manager::regionOf(OBJ* object, MDF* table) const {
    // 0x1027A8C0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (const ObjectDefinition& d : objects_)
        if (ai.TBL_ObjGetById(table, i64(i32(channelBone(d.channel))), d.id) == object) return d.bodyPartType;

    return 0;
}

void Shape_Manager::puppetSetup(OBJ* other, OBJ* puppet, i32 kind, bool accessories) {
    // 0x10278FD0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    CharactersCyclingManager* ccm = CharactersCyclingManager::instance();
    puppet_ = puppet;     // 0x1000B810: +0xAC
    puppetType_ = kind;   // +0xB0
    if (spawn_.shape == -1) picksMake(-1, -1, 0, 0, 0, 0);  // 0x1027B110(-1, -1, 0, 0, 0, 0)
    if (!puppet || spawn_.shape == -1) {
        setupState_ = 2;
    } else {
        MDF* table = ai.OBJ_MDFGet(puppet, kTable, 0);
        const i64 n = ai.TBL_NumShapesGet(table);
        bool linked = false;

        if (spawn_.shape < n) ai.TBL_SetShape(table, spawn_.shape);

        // The rest only when m_ShapesTab has as many shapes as the table (+0x50 == n)
        if (spawn_.shape < n && i64(shapes_.size()) == n) {
            auto materialSet = [&](OBJ* part, i32 id, i32 sub) {
                const EnumMtaManager* mta = ccm ? ccm->mtaManager() : nullptr;
                const MaterialRef ref = mta ? mta->material(id) : MaterialRef{};
                if (!part || !ref.key) return;
                if (MDF* visual = ai.OBJ_MDFGet(part, 3, 0)) ai.MATANIM_CreateInstanceAnimSpec(visual, sub, &ref);
            };

            auto colorSet = [&](OBJ* part, i32 id, bool extra) {
                const EnumColorManager* colors = ccm ? ccm->colorManager() : nullptr;
                if (!part || !id || !colors) return;
                MDF* visual = ai.OBJ_MDFGet(part, 3, 0);
                if (!visual) return;
                const u32 rgba = colors->color(id);
                if (extra) {
                    ai.VIS_InstanceExtraSet(visual, f32(rgba & 0xFF) / 255.0f, f32((rgba >> 8) & 0xFF) / 255.0f,
                                            f32((rgba >> 16) & 0xFF) / 255.0f);
                } else {
                    ai.VIS_InstanceColorSet(visual, rgba);
                }
            };

            // The colours and materials: with no material or colour picked (+0x8C, +0x84, +0x7C,
            // +0x74 all 0), each variation's (0x10278F60, no random); else the body's materials
            // (0x10279D90(+0x74, +0x84)) and colours (0x102794E0(+0x7C, +0x8C), no random).
            // 0x10279D90 picks, for the upper then the lower body, a material's colour when it has
            // none yet: the material's colour list (0x102BCE70, m_DependancyId), one draw of the
            // list's (0x102BD180(3, list)). The selected material and colour reach the
            // visual through 0x102BD130, 0x10279F80 and 0x1027A270 below.
            if (spawn_.lowBodyColor != 0 || spawn_.lowBodyMat != 0 || spawn_.upBodyColor != 0 ||
                spawn_.upBodyMat != 0) {
                const EnumMtaManager* mta = ccm ? ccm->mtaManager() : nullptr;
                auto materialColour = [&](i32 material, i32& colour) {
                    if (material == 0) return;
                    const i32 colours = mta ? mta->dependancy(material) : 0;  // 0x102BCE70
                    if (colours != 0 && colour == 0) colour = ccm->listPick(3, colours);
                };

                materialColour(spawn_.upBodyMat, spawn_.upBodyColor);    // +0x74, +0x7C
                materialColour(spawn_.lowBodyMat, spawn_.lowBodyColor);  // +0x84, +0x8C

                // 0x10279D90 puts the garments' material on the sub-material their part
                // definition gives the garment (0x1027AA10(definition, 1)), none without one;
                // 0x102794E0 sets their textile colour through VIS_InstanceExtraSet. ([I, T20]
                // 0x10279F80's MATANIM_DeclareNeededMaterial and kept list aren't mirrored.)
                if (const i32 sub = partSub(4, 1); sub != -1) materialSet(partObject(4), spawn_.upBodyMat, sub);
                if (const i32 sub = partSub(2, 1); sub != -1) materialSet(partObject(2), spawn_.lowBodyMat, sub);
                colorSet(partObject(4), spawn_.upBodyColor, true);
                colorSet(partObject(2), spawn_.lowBodyColor, true);
            }

            if (!head_) {
                EnumObjectManager* heads = ccm ? ccm->heads() : nullptr;
                const i32 headId = spawn_.head;
                OBJ* headTemplate = headId != 0 && heads ? heads->objectById(headId) : nullptr;  // 0x102C7850

                if (kind == 1) {
                    // 0x10278FD0 -> 0x1027A0C0 colours the first-person skin: the lower part with
                    // the skin colour (+0x6C); the arms (4) with RGBA(0x89, 0x79, 0x75, 0xFF) when
                    // the skin set's (+0x64, 0x102BD1E0) head material (+8) is 11, the police
                    // survivor's, whatever the colour, else with the skin colour. (Its
                    // 0x1027A270 calls with the garment colours (+0x7C on 4, +0x8C on 2) repeat
                    // 0x102794E0's above.)
                    const EnumSkinSetManager* sets = ccm ? ccm->skinSets() : nullptr;
                    const EnumSkinSetManager::SkinSet* set = sets ? sets->find(spawn_.skinSet) : nullptr;
                    colorSet(partObject(2), spawn_.skinColor, false);
                    OBJ* arms = partObject(4);

                    // COLOR_SetRGBA (ABI 254, 0x64B130) packs r | g << 8 | b << 16 | a << 24 (the
                    // table has no COLOR_ entries; colorSet unpacks its colours itself likewise)
                    constexpr u32 kPoliceArms = 0xFF757989u;
                    if (MDF* visual = arms && set && set->head == 0xB ? ai.OBJ_MDFGet(arms, 3, 0) : nullptr)
                        ai.VIS_InstanceColorSet(visual, kPoliceArms);
                    else
                        colorSet(arms, spawn_.skinColor, false);
                } else if (headId != 0 && headTemplate) {
                    // The shape's default head (Neck, id 1) out of sight
                    if (OBJ* def = ai.TBL_ObjGetById(table, kNeck, 1)) ai.OBJ_ControlRenderSet(def, 0);
                    head_ = ai.OBJ_ObjRefGet(ai.OBJ_Duplicate(headTemplate));

                    // Its skin set and the head material's colour (0x102BCE90, 0x102BD180(2, …),
                    // 0x102BD1E0, 0x102BCE70, 0x102BD180(3, …)); their application follows
                    // 0x10279880 and 0x1027A0C0 below.
                    const i32 dependancy = heads->dependancy(headId);
                    if (spawn_.skinSet == 0) spawn_.skinSet = ccm->listPick(2, dependancy);
                    const EnumSkinSetManager* sets = ccm->skinSets();
                    if (const EnumSkinSetManager::SkinSet* set = sets ? sets->find(spawn_.skinSet) : nullptr) {
                        const EnumMtaManager* mta = ccm->mtaManager();
                        const i32 colours = mta ? mta->dependancy(set->head) : 0;
                        if (spawn_.skinColor == 0) spawn_.skinColor = ccm->listPick(3, colours);

                        // 0x10279880 puts the skin on the sub-material each part definition (the
                        // head 1, the upper body 4, the lower 2) gives the skin
                        // (0x1027AA10(definition, 0)), 0 without one. 0x1027A0C0 colours all
                        // three instances.
                        // 0x10279880 calls 0x102BD320 on each skin material for
                        // kind 0. The shipped association manager maps the saved
                        // survivor's human skin to zombie skin (0x102C89F0).
                        const MaterialAssociationManager* associations = ccm->materialAssociations();
                        auto skinMaterial = [&](i32 id) {
                            return kind == 0 && associations ? associations->zombieMaterial(id) : id;
                        };

                        auto skinSub = [this](i32 bodyPart) {
                            const i32 sub = partSub(bodyPart, 0);
                            return sub == -1 ? 0 : sub;
                        };

                        materialSet(headObject(), skinMaterial(set->head), skinSub(1));
                        materialSet(partObject(4), skinMaterial(set->upBody), skinSub(4));
                        materialSet(partObject(2), skinMaterial(set->lowBody), skinSub(2));
                        colorSet(headObject(), spawn_.skinColor, false);
                        colorSet(partObject(4), spawn_.skinColor, false);
                        colorSet(partObject(2), spawn_.skinColor, false);
                    }

                    if (family_ != 0x44) {
                        bool none = false;
                        const i32 list = heads->headAccessoryList(headId);  // 0x102BCE20
                        if (list == 0) {
                            none = true;
                        } else {
                            if (accessories && spawn_.accessory == 0) spawn_.accessory = ccm->listPick(6, list);
                            if (spawn_.accessory == 0) {
                                none = true;
                            } else if (EnumObjectManager* acc = ccm->accessories()) {
                                if (OBJ* t = acc->objectById(spawn_.accessory)) {
                                    OBJ* a = ai.OBJ_Duplicate(t);
                                    accessoryLink_ = ai.TBL_LinkCreate(table, kHead, a);
                                    ai.OBJ_ControlRenderSet(a, 1);
                                    accessory_ = ai.OBJ_ObjRefGet(a);
                                }
                            }
                        }

                        if (OBJ* part = partObject(0x40)) {
                            if (accessories) spawn_.hasHat = none ? randomRange(0, 100) < 50 : false;
                            ai.OBJ_ControlRenderSet(part, spawn_.hasHat ? 1 : 0);
                        }
                    }
                }

                linked = head_ != nullptr;
            } else {
                linked = true;
            }

            if (linked) {
                // The other puppet's link to this head undone (0x10278FD0 with `other`), then the
                // head linked to the table on Neck and rendered unless in first person
                if (other) {
                    MDF* t = ai.OBJ_MDFGet(other, kTable, 0);
                    if (headLink_ != -1 && ai.TBL_LinkExists(t, headLink_) != 0) ai.TBL_LinkDestroy(t, headLink_);
                    headLink_ = -1;
                }

                OBJ* h = ai.SCR_ObjRefResolve(head_);
                headLink_ = ai.TBL_LinkCreate(table, kNeck, h);
                ai.OBJ_ControlRenderSet(h, kind != 1 ? 1 : 0);
            }
        }

        setupState_ = 0;
    }

    if (puppet && kind == 1) partsShow(2, false);  // 0x1027B7F0(2, 0)
    setUp_ = true;
}

void Shape_Manager::partSlot(i32 bodyPart, i32* channel, i32* id) const {
    // 0x1027AAC0 (0x1027A9A0: the first entry of that body part and the puppet's kind)
    *channel = -1;
    *id = -1;
    for (const ObjectDefinition& o : objects_)
        if (o.bodyPartType == bodyPart && o.puppet == puppetType_) {
            *channel = o.channel;
            *id = o.id;
            return;
        }
}

u32 Shape_Manager::channelBoneGet(i32 channel) { return channelBone(channel); }

void Shape_Manager::partsShow(u32 bodyParts, bool show) {
    // 0x1027B7F0: only with a puppet; the first match only
    if (!puppet_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (const ObjectDefinition& d : objects_) {
        if (!(u32(d.bodyPartType) & bodyParts) || puppetType_ != d.puppet) continue;
        MDF* table = ai.OBJ_MDFGet(puppet_, kTable, 0);
        if (OBJ* o = ai.TBL_ObjGetById(table, i64(i32(channelBone(d.channel))), d.id)) {
            ai.OBJ_ControlRenderSet(o, show ? 1 : 0);
            ai.OBJ_ControlApplySet(o, show ? 1 : 0);
        }

        return;
    }
}

void Shape_Manager::partMaterialLevelSet(u32 bodyParts, i32 sub, i32 level) {
    // 0x1027B660: the first matching object of this puppet kind, its visual's animation.
    if (!puppet_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (const ObjectDefinition& d : objects_) {
        if (!(u32(d.bodyPartType) & bodyParts) || puppetType_ != d.puppet) continue;
        MDF* table = ai.OBJ_MDFGet(puppet_, kTable, 0);
        OBJ* part = ai.TBL_ObjGetById(table, i64(i32(channelBone(d.channel))), d.id);
        MDF* visual = part ? ai.OBJ_MDFGet(part, 3, 0) : nullptr;
        const i64 anim = visual ? ai.MATANIM_CreateInstanceAnim(visual, sub) : 0;

        if (anim) {
            if (level != -1) ai.MATANIM_SetInt(anim, -1, 0x10000001, 0);
            ai.MATANIM_SetInt(anim, level, 0x10000001, 1);
        }

        return;
    }
}

}  // namespace Rabbids

// rabbids::Shape_Manager's material animation channels (docs/gameplay/gore.md 7.1; docs/formats/
// material.md, Material animation instances): the map of its puppet's parts' material animation levels
// by group, made at the second update after the set-up (0x10278D90 -> 0x1027A4B0), and the calls that
// switch a group on or off by region, set or read one of its parameters (0x1027B550, 0x1027B490,
// 0x1027AB70), which the puppets forward (0x102742D0, 0x102742F0, 0x10274290).
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Effects/WeatherManager.h"

namespace Rabbids {

namespace {
constexpr i64 kVisual = 3;
constexpr i64 kLevelCount = 0x10000002, kLevelEnable = 0x10000001;

// An entry's object (the reference's, +4) while it's alive (+8 > 0)
OBJ* entryObject(const OBJRef* ref) {
    return ref ? g_AIFunctionTable->SCR_ObjRefResolve(const_cast<OBJRef*>(ref)) : nullptr;
}
}  // namespace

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
                    channelSet(weather->state(), true, 0x7F);
                const std::vector<QueuedChannelSet> queued = std::move(queued_);
                queued_.clear();
                for (const QueuedChannelSet& q : queued) channelSet(q.channel, q.on, q.regions);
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
    const i64 set = drawMaskOn_ ? 0x100 : 0, clear = drawMaskOn_ ? 0 : 0x100;
    const i64 n = ai.TBL_NumShapeObjsGet(table);
    if (n > 0) {
        std::vector<OBJ*> objects(size_t(n), nullptr);
        ai.TBL_ShapeObjsGet(table, objects.data(), n);
        for (OBJ* o : objects) {
            const i64 count = ai.OBJ_MdfCountGet(o);
            for (i64 r = 0; r < count; r++)
                if (MDF* m = ai.OBJ_MdfByRankGet(o, r); m && ai.MDF_GetType(m) == kVisual)
                    ai.VIS_DrawMaskSet(m, set, clear);
        }
    }

    for (const OBJRef* ref : {head_, accessory_})
        if (OBJ* o = ref ? entryObject(ref) : nullptr)
            if (MDF* m = ai.OBJ_MDFGet(o, kVisual, 0)) ai.VIS_DrawMaskSet(m, set, clear);
}

void Shape_Manager::channelAdd(OBJ* object, MDF* visual, i64 inst, i64 sub, i64 level, i32 region, i32 group) {
    // 0x10279720: the group's node (made with its state off), the entry appended (its object's
    // reference, 0x1000B810); group 0's state on
    Channel& c = channels_[group];
    c.entries.push_back({g_AIFunctionTable->OBJ_ObjRefGet(object), visual, sub, level, inst, region});
    if (group == 0) c.on = true;
}

void Shape_Manager::channelMapBuild(OBJ* puppet) {
    // 0x1027A4B0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    channels_.clear();

    // One object's first visual: each .mat entry's instance and each of its levels
    auto add = [&](OBJ* o, MDF* table, bool shape) {
        MDF* mdf = o ? ai.OBJ_MDFGet(o, kVisual, 0) : nullptr;
        if (!mdf) return;
        const i64 subs = ai.MAT_SubCountGet(ai.VIS_MaterialGet(mdf));

        // the shape objects' region (0x1027A8C0), the head's and the accessory's 1
        const i32 region = shape ? regionOf(o, table) : 1;
        for (i64 sub = 0; sub < subs; sub++) {
            const i64 inst = ai.MATANIM_CreateInstanceAnim(mdf, sub);
            if (!inst) continue;
            const i64 levels = ai.MATANIM_GetInt(inst, 0, kLevelCount);
            for (i64 level = 0; level < levels; level++)
                channelAdd(o, mdf, inst, sub, level, region, i32(ai.MATANIM_CustomBitsGetInst(mdf, inst, level)));
        }
    };

    if (MDF* table = puppet ? ai.OBJ_MDFGet(puppet, kTable, 0) : nullptr) {
        const i64 n = ai.TBL_NumShapeObjsGet(table);
        if (n > 0) {
            std::vector<OBJ*> objects(size_t(n), nullptr);
            ai.TBL_ShapeObjsGet(table, objects.data(), n);
            for (OBJ* o : objects) add(o, table, true);
        }
    }

    if (head_) add(ai.SCR_ObjRefResolve(head_), nullptr, false);
    if (accessory_) add(ai.SCR_ObjRefResolve(accessory_), nullptr, false);
}

void Shape_Manager::channelSet(i32 channel, bool on, u32 regions) {
    // 0x1027B550
    auto it = channels_.find(channel);
    if (it == channels_.end()) {
        if (channels_.empty() && !noChannels_) queued_.push_back({channel, regions, on});  // 0x1026B9C0
        return;
    }

    Channel& c = it->second;
    if (c.on == on) return;
    c.on = on;
    for (const ChannelEntry& e : c.entries)
        if (entryObject(e.object) && e.visual && e.inst && (u32(e.region) & regions))
            g_AIFunctionTable->MATANIM_SetInt(e.inst, i32(e.level), kLevelEnable, on ? 1 : 0);
}

void Shape_Manager::channelFloatSet(i32 channel, i32 param, f32 value) {
    // 0x1027B490
    auto it = channels_.find(channel);
    if (it == channels_.end()) return;
    for (const ChannelEntry& e : it->second.entries)
        if (entryObject(e.object) && e.visual && e.inst)
            g_AIFunctionTable->MATANIM_SetFloat(e.inst, e.level, param, value);
}

f32 Shape_Manager::channelFloatGet(i32 channel, i32 param) const {
    // 0x1027AB70
    auto it = channels_.find(channel);
    if (it == channels_.end()) return 0.0f;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (const ChannelEntry& e : it->second.entries) {
        OBJ* o = entryObject(e.object);
        if (!o || !ai.OBJ_IsRender(o) || !e.visual || !e.inst) continue;
        if (i32(ai.MATANIM_GetInt(e.inst, e.level, kLevelEnable)) == 0) continue;  // (its low 32 bits)
        return ai.MATANIM_GetFloat(e.inst, e.level, param);
    }

    return 0.0f;
}

i32 Shape_Manager::channelProjectionAdd(i32 region, i32 channel, const TextureProjectorDesc* desc, i32 rank,
                                        bool attach) {
    // 0x10279FF0
    auto it = channels_.find(channel);
    if (it == channels_.end()) return 0;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    i32 n = 0;
    for (const ChannelEntry& e : it->second.entries) {
        if (e.region != region || !e.visual) continue;
        ai.MATANIM_SetInt(e.inst, i32(e.level), kLevelEnable, 1);
        ai.MATANIM_AddProjDesc(e.inst, e.level, desc, rank, attach ? 1 : 0);
        n++;
    }

    return n;
}

i32 Shape_Manager::channelEntries(i32 channel, u32 regions) const {
    auto it = channels_.find(channel);
    i32 n = 0;
    if (it != channels_.end())
        for (const ChannelEntry& e : it->second.entries) n += (u32(e.region) & regions) ? 1 : 0;

    return n;
}

bool Shape_Manager::channelOn(i32 channel) const {
    auto it = channels_.find(channel);
    return it != channels_.end() && it->second.on;
}

}  // namespace Rabbids

namespace Rabbids {}  // namespace Rabbids
