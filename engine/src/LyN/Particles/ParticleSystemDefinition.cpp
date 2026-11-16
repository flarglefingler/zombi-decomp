#include "Particles/ParticleSystemDefinition.h"

namespace LyN::Particles {

// 0x7EA4D0 for resource versions >= 51 (all 763 shipped files are 53): the modifier header
// (0x6ECC80), the sub-systems, then the list, draw mask, colour and size.
ParticleSystemDef parseParticleSystem(const LyN::Resource::Resource& resource) {
    resource.expectTag("PAR");
    const u32 resVersion = resource.version();
    if (resVersion < 51) throw Gear::LoadError(Gear::format("particle system version %u not supported", resVersion));
    LyN::Resource::Reader r(resource.data());
    if (r.readU32() != 0xC0DEC0DE) throw Gear::LoadError("particle system without 0xC0DEC0DE header");
    r.readU16();  // mu16_MDF_Version
    const u32 modifierFlags = r.readU32();  // mu32_Flags
    r.readU16();  // u16Type (10)
    r.readU16();  // mu16_ID
    r.readU32();  // reference slot
    ParticleSystemDef def;
    def.modifierFlags = modifierFlags;
    const u32 count = r.readU32();
    if (count > 128) throw Gear::LoadError(Gear::format("%u sub-systems", count));

    def.slotCount = count;
    for (u32 i = 0; i < count; i++) {
        if (r.readU32() == 0) continue;  // subExist
        ParticleElement e;              // 0x7EA170
        e.slot = i;
        e.version = r.readU32();
        e.flags = r.readU32();
        if (e.version > 1) e.id = r.readU8();
        if (e.version != 0) {  // the 0x90-byte transform block
            f32 rows[16], rotation[16];
            for (f32& v : rows) v = r.readF32();
            for (f32& v : rotation) v = r.readF32();
            Gear::Vec3 t{r.readF32(), r.readF32(), r.readF32()};
            r.readU32();
            e.local = Gear::Mat4::fromRowAxes(rows, t);
        }

        if (e.version > 3) e.freqFactor = r.readF32();
        if (e.version > 5) {
            e.freqFactorInit = r.readF32();
            e.lifeTimeFactor = r.readF32();
            e.delayFactor = r.readF32();
            e.intervalFactor = r.readF32();
            e.randomSeedFactor = r.readF32();
            e.autoStopLoopFactor = r.readF32();
        }

        r.readU32();  // m_ref (unused)
        e.pamKey = r.readU32();
        def.elements.push_back(e);
    }

    if (resVersion >= 52) {
        def.zList = r.readU8();
        def.drawMask = r.readU32();
    }

    if (resVersion >= 53) {
        def.globalColor = r.readU32();
        def.globalSize = r.readF32();
    }

    def.trailingBytes = r.remaining();
    return def;
}

}  // namespace LyN::Particles
