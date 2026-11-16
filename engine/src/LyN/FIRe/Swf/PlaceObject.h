#pragma once

#include <optional>
#include <span>
#include <string>
#include <vector>

#include "FIRe/Swf/Records.h"

// A sprite's control tags that change its display list: PlaceObject2 (26) and PlaceObject3 (70),
// both read by 0xAEABB0 (0xAE5710: tag 0x1A with 1, 0x46 with 0), and RemoveObject2 (28, with
// RemoveObject 5, 0xAEBF60). Layouts are the SWF specification's.
namespace LyN::FIRe {

struct PlaceObject {
    u16 depth = 0;
    bool move = false;  // PlaceFlagMove: modify (or replace) what's at the depth
    std::optional<u16> character;
    std::optional<Matrix> matrix;
    std::optional<ColorTransform> colorTransform;
    std::optional<u16> ratio;
    std::optional<std::string> name;
    std::optional<u16> clipDepth;

    // PlaceObject3
    std::string className;
    std::optional<u8> blendMode;  // 0/1 normal, 2 layer, 3 multiply, ...
    bool cacheAsBitmap = false;
    struct Filter {
        // 0 drop shadow, 1 blur, 2 glow, 3 bevel, 4 gradient glow, 5 convolution, 6 colour matrix, 7 gradient bevel
        u8 id = 0;
        std::span<const u8> data;
    };

    std::vector<Filter> filters;
    std::span<const u8> clipActions;  // CLIPACTIONS, raw (stage 3)
};

// tagCode 26 or 70. Throws core::LoadError.
PlaceObject parsePlaceObject(u16 tagCode, std::span<const u8> payload);

}  // namespace LyN::FIRe
