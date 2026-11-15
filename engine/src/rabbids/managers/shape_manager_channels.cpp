// rabbids::Shape_Manager's material animation channels (docs/gameplay/gore.md 7.1; docs/formats/
// material.md, Material animation instances): the map of its puppet's parts' material animation levels
// by group, made at the second update after the set-up (0x10278D90 -> 0x1027A4B0), and the calls that
// switch a group on or off by region, set or read one of its parameters (0x1027B550, 0x1027B490,
// 0x1027AB70), which the puppets forward (0x102742D0, 0x102742F0, 0x10274290).
#include "rabbids/interfaces.h"
#include "rabbids/managers/shape_manager.h"
#include "rabbids/managers/weather_manager.h"

namespace rabbids {

namespace {
constexpr i64 kTable = 7, kVisual = 3;
constexpr i64 kLevelCount = 0x10000002, kLevelEnable = 0x10000001;

// An entry's object (the reference's, +4) while it's alive (+8 > 0)
zd_OBJ* entryObject(const zd_OBJRef* ref) {
    return ref ? g_AIFunctionTable->SCR_ObjRefResolve(const_cast<zd_OBJRef*>(ref)) : nullptr;
}
}  // namespace

void Shape_Manager::zd_Update(f32) {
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

void Shape_Manager::drawMasksSet(bool on, bool shapes, zd_OBJ* puppet) {
    // 0x1007F720
    drawMaskOn_ = on;
    drawMaskShapes_ = shapes;
    drawMaskPending_ = true;
    if (!puppet_) puppet_ = puppet;
}

void Shape_Manager::drawMasksApply() {
    // 0x1027B950
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_MDF* table = puppet_ ? ai.OBJ_MDFGet(puppet_, kTable, 0) : nullptr;
    if (!table || !drawMaskShapes_) return;
    const i64 set = drawMaskOn_ ? 0x100 : 0, clear = drawMaskOn_ ? 0 : 0x100;
    const i64 n = ai.TBL_NumShapeObjsGet(table);
    if (n > 0) {
        std::vector<zd_OBJ*> objects(size_t(n), nullptr);
        ai.TBL_ShapeObjsGet(table, objects.data(), n);
        for (zd_OBJ* o : objects) {
            const i64 count = ai.OBJ_MdfCountGet(o);
            for (i64 r = 0; r < count; r++)
                if (zd_MDF* m = ai.OBJ_MdfByRankGet(o, r); m && ai.MDF_GetType(m) == kVisual)
                    ai.VIS_DrawMaskSet(m, set, clear);
        }
    }

    for (const zd_OBJRef* ref : {head_, accessory_})
        if (zd_OBJ* o = ref ? entryObject(ref) : nullptr)
            if (zd_MDF* m = ai.OBJ_MDFGet(o, kVisual, 0)) ai.VIS_DrawMaskSet(m, set, clear);
}

void Shape_Manager::channelAdd(zd_OBJ* object, zd_MDF* visual, i64 inst, i64 sub, i64 level, i32 region, i32 group) {
    // 0x10279720: the group's node (made with its state off), the entry appended (its object's
    // reference, 0x1000B810); group 0's state on
    Channel& c = channels_[group];
    c.entries.push_back({g_AIFunctionTable->OBJ_ObjRefGet(object), visual, sub, level, inst, region});
    if (group == 0) c.on = true;
}

void Shape_Manager::channelMapBuild(zd_OBJ* puppet) {
    // 0x1027A4B0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    channels_.clear();

    // One object's first visual: each .mat entry's instance and each of its levels
    auto add = [&](zd_OBJ* o, zd_MDF* table, bool shape) {
        zd_MDF* mdf = o ? ai.OBJ_MDFGet(o, kVisual, 0) : nullptr;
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

    if (zd_MDF* table = puppet ? ai.OBJ_MDFGet(puppet, kTable, 0) : nullptr) {
        const i64 n = ai.TBL_NumShapeObjsGet(table);
        if (n > 0) {
            std::vector<zd_OBJ*> objects(size_t(n), nullptr);
            ai.TBL_ShapeObjsGet(table, objects.data(), n);
            for (zd_OBJ* o : objects) add(o, table, true);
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
        zd_OBJ* o = entryObject(e.object);
        if (!o || !ai.OBJ_IsRender(o) || !e.visual || !e.inst) continue;
        if (i32(ai.MATANIM_GetInt(e.inst, e.level, kLevelEnable)) == 0) continue;  // (its low 32 bits)
        return ai.MATANIM_GetFloat(e.inst, e.level, param);
    }

    return 0.0f;
}

i32 Shape_Manager::channelProjectionAdd(i32 region, i32 channel, const zd_TextureProjectorDesc* desc, i32 rank,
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

i32 Shape_Manager::zd_ChannelEntries(i32 channel, u32 regions) const {
    auto it = channels_.find(channel);
    i32 n = 0;
    if (it != channels_.end())
        for (const ChannelEntry& e : it->second.entries) n += (u32(e.region) & regions) ? 1 : 0;

    return n;
}

bool Shape_Manager::zd_ChannelOn(i32 channel) const {
    auto it = channels_.find(channel);
    return it != channels_.end() && it->second.on;
}

}  // namespace rabbids
