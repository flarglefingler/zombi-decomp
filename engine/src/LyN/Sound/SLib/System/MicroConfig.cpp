#include "Sound/SLib/System/MicroConfig.h"

#include "Gear/Logging/Log.h"

namespace LyN::Sound {

MicroConfig parseMicroConfig(const LyN::Resource::Resource& resource) {
    // 0x5EAC20: the version and the micro count (u32: the version in the high half), then tagged blocks until the tag
    // 0x10005. Only the micro definitions (0x10000) are kept; 0x10002 / 0x10003 (lists of objects the PC file does not
    // have), 0x10004, 0x10006 / 0x10007 (the names and the 16 slots' words, skipped) and 0x10008 (the mic's flags) are
    // read to stay in step.
    resource.expectTag("MIC_");
    LyN::Resource::Reader r(resource.data());
    const u32 head = r.readU32();
    const u32 version = head & 0xFFFF0000u;

    if (version != 0x10080000u) throw Gear::LoadError(Gear::format(".mic version %#x", head >> 16));
    MicroConfig config;
    config.micros.resize(head & 0xFFFF);
    for (;;) {
        const u32 tag = r.readU32();
        if (tag == 0x10005) break;
        switch (tag) {
            case 0x10000: {
                const u32 index = r.readU32();
                if (index >= config.micros.size()) throw Gear::LoadError(".mic: micro past the count");
                MicroDef& def = config.micros[index];
                def.id = r.readU32();
                def.level = i32(r.readU32());                   // m_microLevel
                def.panCosInside[0] = r.readF32();              // m_panCosInside[0]
                def.panCosOutside[0] = r.readF32();             // m_panCosOutside[0]
                def.panCosInside[1] = r.readF32();              // m_panCosInside[1]
                def.panCosOutside[1] = r.readF32();             // m_panCosOutside[1]
                def.flags = r.readU32();                        // m_microFlags
                def.physicalOutput = i32(r.readU32());          // i32_PhysicalOutput
                const u32 inserts = r.readU32();                // u_InsertNb
                for (u32 i = 0; i < inserts; i++) {
                    const u32 type = r.readU32();
                    if (type != 1) throw Gear::LoadError(Gear::format(".mic: micro insert type %u", type));
                    r.readU32();                                // 0x5F7440: a version
                    auto key = [&] {
                        const size_t at = r.pos();
                        return resource.keyAt(at, r.readU32());
                    };

                    def.hasAngleInsert = true;
                    def.angleInsert.volumeAngle = key();
                    def.angleInsert.filterAngle = key();
                    def.angleInsert.volumeDistance = key();
                    def.angleInsert.filterDistance = key();
                }

                break;
            }
            case 0x10004:
                r.skip(4);
                break;
            case 0x10006: {
                const u32 count = r.readU32();
                const u32 size = r.readU32();
                r.skip(size_t(count) * size);
                break;
            }
            case 0x10007:
                r.skip(size_t(r.readU32()) * 4);
                break;
            case 0x10008:
                r.skip(2);
                break;
            default:
                throw Gear::LoadError(Gear::format(".mic: tag %#x", tag));
        }
    }

    return config;
}

}  // namespace LyN::Sound
