#include "K3D/GpuSprite/shape_sprite_gen_modifier.h"

#include <bit>

#include "Camera/View.h"
#include "Objects/GameObject.h"
#include "Objects/modifier_header.h"
#include "World/Objects.h"

namespace LyN::K3D {

namespace {
// The generator item's viewport mask (+0x1C): 0xFFFF from its constructor (0x4D06D0), which no
// command of the class changes (its vt+0x5C, the viewport visibility, is 0xBC68D0's nothing)
constexpr u32 kViewportMask = 0xFFFF;
}  // namespace

std::vector<ShapeSpriteGen::View> generatorViews() {
    std::vector<ShapeSpriteGen::View> views;
    for (size_t i = 0; i < LyN::Camera::kViewCount && views.size() < 4; i++) {
        const LyN::Camera::View* v = LyN::Camera::view(i);
        if (!v || (v->flags & 0x80) || (v->flags & 0x1800)) continue;

        // The camera object's matrix (our columns X, Y, Z, T): the render view's third row is its
        // Y, the sight, the fourth its translation
        const Gear::Mat4& m = v->matrix;
        views.push_back({{m.m[12], m.m[13], m.m[14]}, {m.m[4], m.m[5], m.m[6]}});
    }

    return views;
}

ShapeSpriteGenModifier::ShapeSpriteGenModifier(u32 fileKey, u32 objectKey, u32 headerFlags,
                                               std::shared_ptr<const ShapeSpriteGenFile> file)
    : LyN::Objects::Modifier(kComponent, fileKey, objectKey), headerFlags_(headerFlags), file_(std::move(file)) {}

ShapeSpriteGenModifier::~ShapeSpriteGenModifier() {
    if (commands_ && generator_) commands_->forget(generator_.get());
}

std::unique_ptr<ShapeSpriteGenModifier> ShapeSpriteGenModifier::load(const LyN::BigFile::Library& library, u32 key,
                                                                     u32 objectKey) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
    const LyN::Resource::Resource r(std::move(*bytes));
    const LyN::Objects::ModifierHeader header = LyN::Objects::readModifierHeader(r);

    return std::make_unique<ShapeSpriteGenModifier>(key, objectKey, header.flags,
                                                    std::make_shared<const ShapeSpriteGenFile>(parseShapeSpriteGen(r)));
}

std::unique_ptr<LyN::Objects::Modifier> ShapeSpriteGenModifier::copy() const {
    auto m = std::make_unique<ShapeSpriteGenModifier>(fileKey(), objectKey(), headerFlags_, file_);
    m->setId(id());
    return m;
}

ShapeSpriteGen* ShapeSpriteGenModifier::generatorMake() const {
    // 0x76FFB0: the item (0x4D0790) and its K3D_ShapeSpriteGen (0xC15020) with the file's data
    if (!generator_ && owner()) generator_ = std::make_unique<ShapeSpriteGen>(file_, owner()->world().assets());
    return generator_.get();
}

void ShapeSpriteGenModifier::init() {
    // 0x76FE90
    appliedSet((headerFlags_ & 1) != 0);   // 0x63EBC0: +0xC bit 2 from the header's bit 0
    renderedSet((headerFlags_ & 4) != 0);  // and bit 8 from its bit 2
    const LyN::Objects::GameObject* o = owner();
    ShapeSpriteGen* g = generatorMake();
    if (!o || !g) return;
    registered_ = (o->control & LyN::Objects::GameObject::kControlApplied) && applied();
    g->reset();  // the item's visual's vt+0xC (0xC152E0)
}

void ShapeSpriteGenModifier::renderUpdate(f32 dt) {
    if (!registered_ || !generator_) return;
    LyN::Objects::GameObject* o = owner();
    generator_->update(o->matrix, kViewportMask, generatorViews(), dt, o->world().spritePacks());
}

void ShapeSpriteGenModifier::post(u32 parameter, u32 index, u32 bits) {
    // The render command list's message 0x100C01 to the visual (0xB60BA0), run at the render's
    // next start (0xB60CF0 -> vt+4, 0xC16270)
    ShapeSpriteGen* g = generatorMake();
    if (!g) return;
    commands_ = &owner()->world().matAnimCommands();
    commands_->postWords(
        g, [](void* generator, u32 p, u32 i, u32 b) { static_cast<ShapeSpriteGen*>(generator)->command(p, i, b); }, g,
        parameter, index, bits);
}

void ShapeSpriteGenModifier::seti(u64 key, i64 value) {
    // 0x835000
    if ((key & 0xFFFF) == 2) post(0x1A, u32(key >> 16), value != 0 ? 1u : 0u);  // 0xC16680
}

void ShapeSpriteGenModifier::setf(u64 key, f32 value) {
    // 0x834F70
    const u32 param = u32(key & 0xFFFF);
    if (param == 1)
        post(3, u32(key >> 16), std::bit_cast<u32>(value));       // 0xC166D0
    else if (param == 6)
        post(5, u32(key >> 16), std::bit_cast<u32>(value));  // 0xC16730
}

i64 ShapeSpriteGenModifier::geti(u64 key) const {
    // 0x834ED0 (the item made first, 0x770060)
    const ShapeSpriteGen* g = generatorMake();
    if (!g) return 0;
    const u32 index = u32(key >> 16);
    switch (key & 0xFFFF) {
        case 2:
            return g->on(index) ? 1 : 0;  // 0xC15700
        case 3:
            return g->subsystemCount();   // +0x34
        case 4:
            return g->id(index);          // 0xC15810
        default:
            return 0;
    }
}

f32 ShapeSpriteGenModifier::getf(u64 key) const {
    // 0x834E60 (the item made first)
    const ShapeSpriteGen* g = generatorMake();
    if (!g) return 0.0f;
    const u32 index = u32(key >> 16);
    switch (key & 0xFFFF) {
        case 1:
            return g->rate(index);      // 0xC157D0
        case 5:
            return g->baseRate(index);  // 0xC157F0
        default:
            return 0.0f;
    }
}

}  // namespace LyN::K3D
