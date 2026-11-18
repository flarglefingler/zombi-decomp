#include "DataPack/AstcEncode.h"

#if ZD_HAVE_ASTCENC
#include <astcenc.h>
#endif

namespace Host::DataPack {

namespace {

constexpr size_t kAstcBlockBytes = 16;

size_t astcBytes(u32 width, u32 height, u32 blockSize) {
    return size_t((width + blockSize - 1) / blockSize) * ((height + blockSize - 1) / blockSize) * kAstcBlockBytes;
}

}  // namespace

#if ZD_HAVE_ASTCENC

struct AstcEncoder::Context {
    astcenc_context* handle = nullptr;
    astcenc_swizzle swizzle{};
    ~Context() {
        if (handle) astcenc_context_free(handle);
    }
};

bool astcAvailable() { return true; }

AstcEncoder::AstcEncoder(float quality) : quality_(quality) {}

AstcEncoder::~AstcEncoder() = default;

AstcEncoder::Context& AstcEncoder::context(u32 blockSize, bool normalLayout) {
    const u32 key = blockSize * 2 + (normalLayout ? 1 : 0);
    auto found = contexts_.find(key);
    if (found != contexts_.end()) return *found->second;

    astcenc_config config;
    const unsigned flags = normalLayout ? ASTCENC_FLG_MAP_NORMAL : 0;
    astcenc_error error = astcenc_config_init(ASTCENC_PRF_LDR, blockSize, blockSize, 1, quality_, flags, &config);
    if (error != ASTCENC_SUCCESS) throw Gear::LoadError(std::string("astcenc: ") + astcenc_get_error_string(error));

    auto made = std::make_unique<Context>();
    error = astcenc_context_alloc(&config, 1, &made->handle, nullptr);
    if (error != ASTCENC_SUCCESS) throw Gear::LoadError(std::string("astcenc: ") + astcenc_get_error_string(error));

    // The normal layout: X (red) into R, G and B, Y (green) into alpha; on decode astcenc rebuilds Z into blue
    made->swizzle = normalLayout ? astcenc_swizzle{ASTCENC_SWZ_R, ASTCENC_SWZ_R, ASTCENC_SWZ_R, ASTCENC_SWZ_G}
                                 : astcenc_swizzle{ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
    return *contexts_.emplace(key, std::move(made)).first->second;
}

std::vector<u8> AstcEncoder::encode(std::span<const u8> rgba, u32 width, u32 height, u32 blockSize, bool normalLayout) {
    Context& made = context(blockSize, normalLayout);
    void* planes[1] = {const_cast<u8*>(rgba.data())};
    astcenc_image image{width, height, 1, ASTCENC_TYPE_U8, planes};
    std::vector<u8> blocks(astcBytes(width, height, blockSize));

    const astcenc_error error =
        astcenc_compress_image(made.handle, &image, &made.swizzle, blocks.data(), blocks.size(), 0);
    astcenc_compress_reset(made.handle);
    if (error != ASTCENC_SUCCESS) throw Gear::LoadError(std::string("astcenc: ") + astcenc_get_error_string(error));
    return blocks;
}

std::vector<u8> AstcEncoder::decode(std::span<const u8> blocks, u32 width, u32 height, u32 blockSize,
                                    bool normalLayout) {
    Context& made = context(blockSize, normalLayout);
    std::vector<u8> rgba(size_t(width) * height * 4);
    void* planes[1] = {rgba.data()};
    astcenc_image image{width, height, 1, ASTCENC_TYPE_U8, planes};

    // Decoded back to the stored layout (R, G, B, A as the GPU samples them)
    const astcenc_swizzle identity{ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
    const astcenc_error error =
        astcenc_decompress_image(made.handle, blocks.data(), blocks.size(), &image, &identity, 0);
    astcenc_decompress_reset(made.handle);
    if (error != ASTCENC_SUCCESS) throw Gear::LoadError(std::string("astcenc: ") + astcenc_get_error_string(error));
    return rgba;
}

#else

struct AstcEncoder::Context {};

bool astcAvailable() { return false; }

AstcEncoder::AstcEncoder(float quality) : quality_(quality) {}

AstcEncoder::~AstcEncoder() = default;

AstcEncoder::Context& AstcEncoder::context(u32, bool) { throw Gear::LoadError("built without astcenc"); }

std::vector<u8> AstcEncoder::encode(std::span<const u8>, u32, u32, u32, bool) {
    throw Gear::LoadError("built without astcenc: the mobile target needs it (ZD_ASTCENC_ROOT)");
}

std::vector<u8> AstcEncoder::decode(std::span<const u8>, u32, u32, u32, bool) {
    throw Gear::LoadError("built without astcenc: the mobile target needs it (ZD_ASTCENC_ROOT)");
}

#endif

}  // namespace Host::DataPack
