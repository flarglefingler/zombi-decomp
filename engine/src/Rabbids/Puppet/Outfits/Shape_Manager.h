#pragma once

#include <map>
#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::Shape_Manager (an outfit template's AI, Casual_First_H_M_Reg_Test.reflx for the
// survivor, Casual_Third_Z_M_Reg_TEST.reflx and the others for the zombies; hash 0xA06AA55F,
// registration 0x1027D410, size 0xF8, vtable 0x103475A0): an outfit's look. It picks the shape its
// object's table (the TBL modifier, component 7) wears (TBL_SetShape) by weight, a variant of it and
// its skin and textile sets, a head and an accessory (the characters manager's lists, rabbids/
// Puppet/Outfits/EnumManagers.h), and shows or hides the outfit's parts by body part (m_Objects).
// docs/player.md, The first-person body; docs/gameplay/zombies.md 7.7.
namespace Rabbids {

class CharactersCyclingManager;
class EnumObjectManager;

class Shape_Manager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::Shape_Manager";

    explicit Shape_Manager(const reflx::View& values);

    // vt+0x10 (0x1027C7F0): the puppet (+0xAC) and its kind (+0xB0) cleared, the head's link and
    // object (+0xBC -1, +0xC0 none), the spawn data's picks (0x1026E790: the shape -1, the head, skin
    // set, materials and accessory 0, no hat), the accessory's link and object (+0xE8 -1, +0xE4
    // none), +0xA0..+0xA2 and +0xF1 cleared
    void reset() override;

    // The characters manager's (0x102BCAB0): the outfit's family manager id (+0xB4) and outfit id
    // (+0xB8)
    void familySet(i32 managerId, i32 outfit) {
        family_ = managerId;
        outfit_ = outfit;
    }

    // The family manager id (+0xB4) and outfit id (+0xB8) a body was made of (co-op: replicated to the guests)
    i32 familyManager() const { return family_; }
    i32 outfitId() const { return outfit_; }

    // A special zombie's (0x102BCC80): the family manager id (+0xB4) only
    void familyManagerSet(i32 managerId) { family_ = managerId; }

    // rabbids::Entity_ChoosenSpawnData (+0x58): enums' values
    struct SpawnData {
        i32 shape = -1;       // +0x58 m_ShapeIdx
        i32 head = 0;         // +0x5C m_HeadId
        i32 skinSet = 0;      // +0x64 m_SkinSet
        i32 skinColor = 0;    // +0x6C m_SkinColor
        i32 upBodyMat = 0;    // +0x74 m_UpBodyMat
        i32 upBodyColor = 0;  // +0x7C m_UpBodyColor
        i32 lowBodyMat = 0;   // +0x84 m_LowBodyMat
        i32 lowBodyColor = 0; // +0x8C m_LowBodyColor
        i32 accessory = 0;    // +0x94 m_AccessoryIdx
        bool hasHat = false;  // +0x98 m_bHasHat (the part of body part 0x40 shown)
    };

    // 0x1027B0D0(data, 0) -> 0x1026DE50: a spawn data's values (a DNA's chosen ones, 0x1026E7C0)
    // into +0x58..+0x98, without the picks (the player's survivor's puppets, SetupPuppets; the
    // previous survivor's zombie, 0x102BD4A0)
    void spawnDataSet(const SpawnData& data) { spawn_ = data; }

    // Ours (co-op): a look that is another machine's, kept as it is: the set-up's own rolls (the hat's, the head's accessory) do not
    // run, so the body wears the parts the host's spawner picked (docs/after-finishing/coop.md 12.12)
    void spawnDataForce(const SpawnData& data) {
        spawn_ = data;
        lookForced_ = true;
    }

    // 0x1027B930 -> 0x1026DF60 copies the preview's resolved fields into the DNA.
    const SpawnData& spawnDataGet() const { return spawn_; }

    // A DNA's m_SpawnData (rabbids::Entity_ChoosenSpawnData_Extended) as 0x1026E7C0 copies it
    static SpawnData spawnDataOf(const reflx::View& spawn);

    // 0x1027B110(shape, variant, head, skinSet, skinColor, colours): the picks, with the gamecode's
    // random numbers (Rabbids/Library/MsvcRuntime.h): with no head (+0x5C) and a heads' list (m_HeadsListId,
    // +0x30), a head from it when `head` is 0 (0x102BD180(1, list); nonzero, the list's entry of
    // that index instead: 0x102BD040, not mirrored); the skin set (+0x64) and skin colour (+0x6C)
    // as given (the arguments at [ebp+0x10], +0x14, +0x18: the zombies' spawn gives -1, -1, 0, 0,
    // 0, 0, so a zombie picks a head and the set-up its skin set and colour); with no
    // shape (+0x58 −1), one by weight (m_ShapesTab: the only one, or a draw of the random table);
    // then, with no material picks yet (+0x74, +0x7C, +0x84, +0x8C) and a shape with variants, a
    // variant (`variant`, or 0x10046D90(0, n) when −1 or past the end, kept at the shape's +0x14),
    // and for each of its textile variations: a skin set's (enum 0x38D01994) material set
    // (0x102BD180(2, id) into the variation's +0x18), a textile's (0x38D01995) colour
    // (0x102BD180(3, id) into +0x1C, kept as the lower body's colour +0x8C when its body parts have
    // 2, the upper's +0x7C with 4). (The `shape` argument isn't read; `colours`, a colour list for
    // the textiles, is only ever 0 here.)
    void picksMake(i32 shape, i32 variant, i32 head, i32 skinSet, i32 skinColor, i32 colours);

    // 0x10278FD0(other, puppet, kind, accessories): the puppet (+0xAC), its kind (+0xB0: 1 first
    // person, 0 the zombies' third person), the picks when there's no shape yet (0x1027B110(-1, -1,
    // 0, 0, 0, 0)); then with a puppet and a shape: its table wears the shape (TBL_NumShapesGet,
    // TBL_SetShape), and the rest only when m_ShapesTab has as many shapes as the table: the
    // shape's colours and materials (0x10278F60 per variation, 0x10279D90 /
    // 0x102794E0 with the materials' picks; MATANIM_CreateInstanceAnimSpec); then,
    // without a head object yet (+0xC0) and with a head id (+0x5C) whose object MNG_Heads has
    // (0x102C7850): in third person the shape's default head (the table's object on Neck with id 1)
    // stops rendering, the head is copied (+0xC0 its reference), its skin set (+0x64, else
    // 0x102BD180(2, the head's m_DependancyId)) and, with that skin set (the skin sets' manager),
    // the head material's colour list's colour (+0x6C, else 0x102BD180(3, …)) picked and applied
    // (0x10279880, 0x1027A0C0); unless the family is 0x44 (the armored),
    // with `accessories` and no accessory (+0x94) a pick from the head's accessory list
    // (0x102BD180(6, m_HeadAccessoryList)), its object (MNG_HeadAccessories) copied and linked to
    // the table on Head (TBL_LinkCreate, +0xE8; +0xE4 its reference) and rendered; the part of body
    // part 0x40 (0x1027AE30), when there's one and isn't that accessory, shown half the time without
    // an accessory (0x10046D90(0, 100) < 50, +0x98) with `accessories`; then the head linked to the
    // table on Neck (TBL_LinkCreate, +0xBC) and rendered unless in first person. Last, in first
    // person the lower body's parts hidden (0x1027B7F0(2, 0)).
    void puppetSetup(OBJ* other, OBJ* puppet, i32 kind, bool accessories);

    // +0xAC is assigned by 0x10278FD0. +0xF0 is only a two-update channel-map latch
    // (0x10278D90 clears it), so it cannot answer whether this outfit has been set up.
    bool puppetAssigned() const { return puppet_ != nullptr; }

    // 0x1027B7F0: the first of m_Objects whose body part has a bit of `bodyParts` and whose puppet
    // kind is the puppet's (+0xB0): its object on the puppet's table (TBL_ObjGetById with its
    // channel's bone, 0x1027AB00, and its id) renders and applies, or neither
    // (OBJ_ControlRenderSet, OBJ_ControlApplySet).
    void partsShow(u32 bodyParts, bool show);

    // 0x1027B660: choose the material-animation level of the first matching part.
    void partMaterialLevelSet(u32 bodyParts, i32 sub, i32 level);

    // 0x1027AAC0: the channel (+0xC) and id (+8) of the first of m_Objects of that body part and the
    // puppet's kind (0x1027A9A0), −1 and −1 without one
    void partSlot(i32 bodyPart, i32* channel, i32* id) const;

    // 0x1027AB00: a channel's bone (Hips, Head, Spine1, Spine, the eyes, Spine2), 0 for another
    static u32 channelBoneGet(i32 channel);

    // 0x1027AE30: the object of body part `bodyPart` on the puppet's table (partObject, below)
    OBJ* partObjectGet(i32 bodyPart) const { return partObject(bodyPart); }

    // tools: partSub (0x1027AA10 on 0x1027A9A0's definition)
    i32 partSubGet(i32 bodyPart, i32 subEnum) const { return partSub(bodyPart, subEnum); }

    // The human third-person .shp's flashlight is a separate Spine2/id-1 table object,
    // outside m_Objects. The zombie groups have no such entry (shipped .grp/.shp data).
    OBJ* torchObjectGet() const;

    // 0x1027A8C0(object, table): the region of one of the table's shape objects, the body part of the
    // first of m_Objects (whatever its puppet kind) that the table links to that object
    // (TBL_ObjGetById with its channel's bone, 0x1027AB00, and its id); 0 for none. The channel map
    // (0x1027A4B0) keeps it with each entry (+0x18), which the channel calls test against their
    // region mask (0x1027B550: 4 the arms, 2 the legs; docs/gameplay/gore.md 7.1).
    i32 regionOf(OBJ* object, MDF* table) const;

    // vt+0x1C's vt+0x48 (0x10278D90, the update): once set up (+0xF0) with a puppet, counting its
    // updates (+0xEC), at the second the material animation channels' map made of the puppet
    // (0x1027A4B0), then, unless +0xF1, the weather's rain channel on (the AI manager's +0x84's +0xDC,
    // 1 or 2: 0x1027B550(rain, 1, 0x7F)) and the channel calls queued until then; then, with +0xA2,
    // the parts' draw masks (0x1027B950, drawMasksApply)
    void update(f32 dt) override;

    // 0x1007F720(on, shapes, puppet's reference), from HumanPuppetThird::depthRangeSet (0x1007F7D0):
    // the depth range's flags (+0xA0 on, +0xA1 shapes) set and the draw masks' apply asked for (+0xA2);
    // the puppet (+0xAC) taken from the given object only while it holds no live one
    void drawMasksSet(bool on, bool shapes, OBJ* puppet);

    // The material animation channels (Shape_Manager.cpp; docs/gameplay/gore.md 7.1): the
    // map (+0xA4, a std::map by group: the node's +0x14 its state, +0x1C its entries of 0x20 bytes)
    // of every level of every entry of the first visual of the puppet's table's shape objects (their
    // region, 0x1027A8C0), of its head (+0xC0) and of its accessory (+0xE4) (region 1), keyed by the
    // level's group (MATANIM_CustomBitsGetInst).
    // 0x1027A4B0(puppet): the map emptied and made again
    void channelMapBuild(OBJ* puppet);

    // 0x1027B550(channel, on, regions): when the channel's state isn't `on` already, the state set and
    // each of its entries of a region in `regions` switched (MATANIM_SetInt 0x10000001); a channel the
    // map doesn't have, while the map is empty and +0xF1 is clear, queued (+0xD4) for the update
    void channelSet(i32 channel, bool on, u32 regions);

    // 0x1027B490(channel, param, value): MATANIM_SetFloat on every entry of the channel
    void channelFloatSet(i32 channel, i32 param, f32 value);

    // 0x1027AB70(channel, param): MATANIM_GetFloat of the channel's first entry whose object renders
    // and whose level is on; 0 for none
    f32 channelFloatGet(i32 channel, i32 param) const;

    // 0x10279FF0(region, channel, desc, rank, attach), the hit effect's wound (docs/gameplay/gore.md
    // 7.2): for each of the channel's entries of exactly that region with a visual (+4; its object isn't
    // asked), the level switched on (MATANIM_SetInt 0x10000001, 1) and the projection added to it
    // (MATANIM_AddProjDesc with the bone's rank and attach). The channel's state (+0x14) stays; nothing
    // is queued before the map. Returns how many entries it reached (tools)
    i32 channelProjectionAdd(i32 region, i32 channel, const TextureProjectorDesc* desc, i32 rank, bool attach);

    // Tools only: how many of the channel's entries are of a region in `regions`, and its state (+0x14)
    i32 channelEntries(i32 channel, u32 regions) const;
    bool channelOn(i32 channel) const;

    // The picks, for the tools
    i32 shapeIndex() const { return spawn_.shape; }   // +0x58
    i32 headId() const { return spawn_.head; }        // +0x5C
    i32 variantIndex() const;                         // the shape's +0x14
    i32 accessoryId() const { return spawn_.accessory; }  // +0x94

    // Tools only: the rest of m_SpawnData (+0x64, +0x6C, +0x74, +0x7C, +0x84, +0x8C, +0x98)
    void lookGet(i32* skinSet, i32* skinColor, i32* upBodyMat, i32* upBodyColor, i32* lowBodyMat, i32* lowBodyColor,
                 bool* hat) const {
        *skinSet = spawn_.skinSet;
        *skinColor = spawn_.skinColor;
        *upBodyMat = spawn_.upBodyMat;
        *upBodyColor = spawn_.upBodyColor;
        *lowBodyMat = spawn_.lowBodyMat;
        *lowBodyColor = spawn_.lowBodyColor;
        *hat = spawn_.hasHat;
    }

    i32 family() const { return family_; }            // +0xB4
    i32 outfit() const { return outfit_; }            // +0xB8
    OBJ* headObject() const;                       // +0xC0 resolved

    // 0x1027AF40 (the actor's puppet release, 0x1025C270): with a third-person head (+0xC0), the
    // head's and the accessory's links undone on the puppet's table (TBL_LinkExists /
    // TBL_LinkDestroy, +0xBC and +0xE8 to −1), both objects destroyed (OBJ_DestroyRequest), the head
    // forgotten. [I] Its first step, the declared materials' release (0x1027AA50: +0xC8,
    // MATANIM_DeclareNeededMaterial), isn't mirrored: the list isn't kept
    void release();
    OBJ* accessoryObject() const;                  // +0xE4 resolved

    // 0x10278EB0 (the survivors' puppets' vt+0x84, 0x10071BF0): the head's and the accessory's
    // objects (+0xC0, +0xE4) applied and rendered with the puppet, or not
    void partsControlSet(bool apply, bool render);

    // 0x102D9470 sets +0xF1 on the cinematic survivor's manager: no channel call queued, no rain
    void noChannelsSet() { noChannels_ = true; }

    // RenderControlChange_CB (0x102788D0 -> 0x1027B090, registered by 0x1027D410): its object's
    // applied (vt+0x68) and render (vt+0x70) bits given to the head and accessory (0x10278EB0)
    static void renderControlChanged(ai::Model* model);

private:
    // rabbids::ObjectDefinition, 0x24 bytes in m_Objects (+0x38: data +0x3C, count +0x40)
    struct ObjectDefinition {
        i32 bodyPartType = 0;  // +0x00 m_BodyPartType: 2 the lower body, 4 the arms, 0x40 ... (bits)
        i32 puppet = 0;        // +0x04 m_ObjectId.m_Puppet: 1 first person, 0 / 2 third
        i32 id = 0;            // +0x08 m_ObjectId.m_Id: the table link's id
        i32 channel = 0;       // +0x0C m_ObjectId.m_Channel: the bone, 0x1027AB00's index
        bool display = false;  // +0x10 m_ObjectId.m_DisplayObject

        // +0x14 m_SubTab (rabbids::ObjectSubId, 8 bytes: m_SubEnum +0, m_SubIndex +4): which
        // sub-material of the part's visual takes the skin (0) and the garment (1)
        std::vector<std::pair<i32, i32>> subs;
    };

    // rabbids::TextileVariation (0x20 bytes): m_VariationId (+0 its value, +4 its enum key),
    // m_BodyParts (+8), m_MaterialSetId (+0x18) and m_ColorId (+0x1C), which the picks overwrite
    struct Variation {
        i32 id = 0;
        u32 key = 0;
        std::vector<i32> bodyParts;
        i32 materialSet = 0;
        i32 color = 0;
    };

    // rabbids::ShapeData (0x18 bytes in m_ShapesTab, +0x48: data +0x4C, count +0x50): m_Weight +0,
    // m_VariantsList +4 (rabbids::ShapeVariant, 0x10 bytes: m_VariationTab), m_VariantIndex +0x14
    struct ShapeData {
        f32 weight = 0;
        std::vector<std::vector<Variation>> variants;
        i32 variantIndex = -1;
    };

    // 0x1027A9A0: the first of m_Objects whose body part is `bodyPart` and whose puppet kind is the
    // puppet's (+0xB0); 0x1027AE30: its object on the table (0x1027ADC0) unless it's the accessory
    OBJ* partObject(i32 bodyPart) const;

    // 0x1027A9A0 then 0x1027AA10(definition, subEnum): the m_SubIndex of the first m_SubTab entry
    // with that m_SubEnum, -1 without one (or without the definition)
    i32 partSub(i32 bodyPart, i32 subEnum) const;

    // The steps of puppetSetup (0x10278FD0), in its order: the garments' colours and materials; the head
    // object (the first-person skin colours, or the third-person head with its skin set, skin colour,
    // accessory and hat); the head's link to the table
    void garmentsApply(const CharactersCyclingManager* characters);
    void headObjectMake(MDF* table, i32 kind, bool accessories, const CharactersCyclingManager* characters);
    void firstPersonSkinApply(const CharactersCyclingManager* characters);
    void thirdPersonHeadMake(MDF* table, i32 kind, bool accessories, const CharactersCyclingManager* characters,
                             EnumObjectManager* heads, OBJ* headTemplate);
    void headSkinApply(i32 kind, const CharactersCyclingManager* characters, EnumObjectManager* heads);
    void headAccessoryMake(MDF* table, bool accessories, const CharactersCyclingManager* characters,
                           EnumObjectManager* heads);
    void headLinkMake(OBJ* other, MDF* table, i32 kind);

    i32 m_HeadsListId = 0;  // +0x30 m_HeadsListId
    std::vector<ObjectDefinition> objects_;
    std::vector<ShapeData> shapes_;
    bool lookForced_ = false;  // ours (co-op): spawnDataForce
    SpawnData spawn_;
    OBJ* puppet_ = nullptr;     // +0xAC
    i32 puppetType_ = 0;           // +0xB0
    i32 family_ = 0;               // +0xB4
    i32 outfit_ = 0;               // +0xB8
    i64 headLink_ = -1;            // +0xBC
    OBJRef* head_ = nullptr;    // +0xC0
    OBJRef* accessory_ = nullptr;  // +0xE4
    i64 accessoryLink_ = -1;       // +0xE8
    i32 setupState_ = 0;           // +0xEC: 2 without a puppet or a shape, else 0; the update counts on
    bool setUp_ = false;           // +0xF0
    bool drawMaskOn_ = false;      // +0xA0
    bool drawMaskShapes_ = false;  // +0xA1
    bool drawMaskPending_ = false;  // +0xA2

    // 0x1027B950: with the puppet's table (type 7) and +0xA1, the draw mask 0x100 set (+0xA0) or
    // cleared on the first visual (type 3) of every shape object of the table, on each of their
    // visuals, and on the head's (+0xC0) and the accessory's (+0xE4) first visual
    void drawMasksApply();

    // The channels' map (0x10279720 adds an entry): an entry's object (its reference, +0), visual
    // modifier (+4), .mat entry (+8), level (+0xC), instance (+0x10) and region (+0x18)
    struct ChannelEntry {
        OBJRef* object = nullptr;
        MDF* visual = nullptr;
        i64 sub = 0, level = 0;
        i64 inst = 0;
        i32 region = 0;
    };

    struct Channel {
        bool on = false;  // +0x14: set when it's made for group 0 (the materials' own layers)
        std::vector<ChannelEntry> entries;
    };

    std::map<i32, Channel> channels_;  // +0xA4 (its size +0xA8)

    // +0xD4 (data +0xD8, count +0xDC): the channel calls made before the map, 12 bytes each
    struct QueuedChannelSet {
        i32 channel = 0;
        u32 regions = 0;
        bool on = false;
    };

    std::vector<QueuedChannelSet> queued_;
    bool noChannels_ = false;  // +0xF1: cleared by the reset (0x1027C7F0), set by 0x102D9470
    void channelAdd(OBJ* object, MDF* visual, i64 inst, i64 sub, i64 level, i32 region, i32 group);  // 0x10279720
};

}  // namespace Rabbids
