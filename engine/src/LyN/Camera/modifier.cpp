#include "Camera/modifier.h"

#include "Objects/modifier_header.h"
#include "Resource/ResourceContainer.h"

namespace LyN::Camera {

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 fileKey, u32 objectKey) {
    auto bytes = library.read(fileKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: camera not in the archives", fileKey));
    const LyN::Resource::Resource file(std::move(*bytes));
    file.expectTag("CAM");
    const LyN::Objects::ModifierHeader header = LyN::Objects::readModifierHeader(file);
    if (file.version() != 0 || header.type != 0x34 || file.data().size() != 34)
        throw Gear::LoadError("unsupported camera component");
    LyN::Resource::Reader r(file.data());
    r.skip(14);               // 0x6ECC80: modifier header
    r.readU32();              // +0xA8: 0 in all 36 shipped .cam resources
    const u32 flags = r.readU32();
    const f32 focal = r.readF32();
    const f32 ratio = r.readF32();

    r.skip(4);                // tail padding
    return std::make_unique<Modifier>(fileKey, objectKey, flags, focal, ratio);
}

}  // namespace LyN::Camera
