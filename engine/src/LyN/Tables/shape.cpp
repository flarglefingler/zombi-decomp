#include "Tables/shape.h"

#include "Gear/Logging/Log.h"

namespace LyN::Tables {

ShapeTable parseShapeTable(const LyN::Resource::Resource& resource) {
    resource.expectTag("SHP_");
    ShapeTable t;
    t.version = resource.version();

    // 0x73BB40: u16 m_numShapes (below version 8 a 0xC0DE there is followed by a u16 version and
    // the count), u16 m_flags (bit 0 cleared), then the shapes (0x7A6A80). Only version 9 is
    // shipped (all 126 files); the older entry forms (a u32 type, a u16 id, a rotation and
    // translation instead of the matrix) aren't read.
    if (t.version < 9) throw Gear::LoadError(Gear::format(".shp version %u isn't read", t.version));
    LyN::Resource::Reader r(resource.data());
    t.shapes.resize(r.readU16());
    t.flags = r.readU16() & 0xFFFE;
    for (Shape& s : t.shapes) {
        // 0x7A6A80: a 0x40-byte name the loader skips, u32 m_numEntry, the entries (0x847030):
        // u32 m_channel, u32 m_id, the group object's id (4 bytes), 16 x f32 m_offset
        s.name = r.readFixedString(0x40);
        s.entries.resize(r.readU32());
        for (Shape::Entry& e : s.entries) {
            e.channel = r.readU32();
            e.id = r.readU32();
            e.object = r.readU32();
            f32 m[16];
            for (f32& v : m) v = r.readF32();
            for (int i = 0; i < 16; i++) e.offset.m[i] = m[i];
        }
    }

    if (r.remaining()) throw Gear::LoadError(Gear::format(".shp: %zu bytes left over", r.remaining()));
    return t;
}

}  // namespace LyN::Tables
