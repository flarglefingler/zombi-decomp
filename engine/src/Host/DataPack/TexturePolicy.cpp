#include "DataPack/TexturePolicy.h"

#include <algorithm>
#include <set>
#include <unordered_map>

namespace Host::DataPack {

// The policy (data-optimiser.md 6 and 7.1). A row's place in the table is its strictness: a texture with several
// classes takes the one nearest the top.
const std::vector<TexturePolicyRow> kTexturePolicy = {
    {TextureClass::UserInterface, HoldBack::Never, 0, 4}, {TextureClass::Screen, HoldBack::Never, 0, 4},
    {TextureClass::Unreferenced, HoldBack::Never, 0, 4},  {TextureClass::Gamecode, HoldBack::Never, 0, 4},
    {TextureClass::MaterialOther, HoldBack::Never, 0, 4}, {TextureClass::Particle, HoldBack::AboveSize, 512, 5},
    {TextureClass::LightCookie, HoldBack::Always, 0, 5},  {TextureClass::World, HoldBack::Always, 0, 6},
    {TextureClass::Lightmap, HoldBack::Always, 0, 6},
};

// Measured (data-optimiser.md 7.1): a BC5 normal map at 5x5 in the normal layout is 0.64x its BC size; a 4-bit
// source (an RGB normal map or an _ENC map in DXT1) at 5x5 was 1.29x, so those are 6x6 (decided 2026-11-18)
const std::vector<TextureRoleRow> kTextureRoles = {
    {TextureRole::Colour, kAnySourceFormat, 0, false},
    {TextureRole::NormalMap, kFormatBc5, 5, true},
    {TextureRole::NormalMap, kAnySourceFormat, 6, false},
    {TextureRole::Encoded, kAnySourceFormat, 6, false},
};

namespace {

// The material layer classes that draw in screen space (docs/formats/material.md: they never draw scene colour)
const std::set<std::string> kScreenLayerClasses = {"PostProcessMask", "LDRBloom", "Refraction", "SimpleSprite"};

// The classes whose slot 1 is the normal map and slot 2 the _ENC map (rabbids/basic.fx, rabbids/SfxMat.fx samplers)
const std::set<std::string> kSlottedClasses = {"BasicRabbids", "SplashRabbids"};
constexpr size_t kNormalSlot = 1;
constexpr size_t kEncodedSlot = 2;

size_t strictness(TextureClass textureClass) {
    for (size_t i = 0; i < kTexturePolicy.size(); i++) {
        if (kTexturePolicy[i].textureClass == textureClass) return i;
    }

    return kTexturePolicy.size();
}

TextureClass stricter(TextureClass first, TextureClass second) {
    if (first == TextureClass::None) return second;
    if (second == TextureClass::None) return first;
    return strictness(first) <= strictness(second) ? first : second;
}

}  // namespace

const TexturePolicyRow& policyRow(TextureClass textureClass) {
    for (const TexturePolicyRow& row : kTexturePolicy) {
        if (row.textureClass == textureClass) return row;
    }

    return kTexturePolicy.front();
}

std::string policyText() {
    std::string text;
    for (const TexturePolicyRow& row : kTexturePolicy) {
        const char* rule = row.holdBack == HoldBack::Never    ? "never"
                           : row.holdBack == HoldBack::Always ? "always"
                                                              : "above";
        text += std::string(textureClassName(row.textureClass)) + " " + rule + " " + std::to_string(row.sizeThreshold) +
                " astc" + std::to_string(row.astcBlock) + "\n";
    }

    for (const TextureRoleRow& row : kTextureRoles) {
        const char* name = row.role == TextureRole::NormalMap ? "normal"
                           : row.role == TextureRole::Encoded ? "encoded"
                                                              : "colour";
        const std::string source = row.sourceFormat == kAnySourceFormat ? "any" : std::to_string(row.sourceFormat);
        text += std::string("role ") + name + " from " + source + " astc" + std::to_string(row.astcBlock) +
                (row.normalLayout ? " normal-layout" : "") + "\n";
    }

    text += "floor " + std::to_string(kHoldBackFloor) + "\n";
    return text;
}

u32 astcBlockFor(const TextureDecision& decision, u8 format, bool* normalLayout) {
    *normalLayout = false;
    u32 block = policyRow(decision.textureClass).astcBlock;
    for (const TextureRoleRow& row : kTextureRoles) {
        if (row.role != decision.role) continue;
        if (row.sourceFormat != kAnySourceFormat && row.sourceFormat != format) continue;
        if (row.astcBlock) block = row.astcBlock;
        *normalLayout = row.normalLayout;
        break;
    }

    return block;
}

std::vector<TextureDecision> classifyTextures(const SourceScan& scan, u8 heldBackLevels) {
    // Who references each key: for every key whose content has a reference table, each key it names
    std::unordered_map<u32, std::vector<u32>> referrers;
    for (const auto& [key, content] : scan.keyContent) {
        for (const LyN::Resource::Ref& ref : scan.contents[content].refs) referrers[ref.key].push_back(key);
    }

    auto referrersOf = [&](u32 key) -> const std::vector<u32>& {
        static const std::vector<u32> none;
        auto found = referrers.find(key);
        return found == referrers.end() ? none : found->second;
    };

    // What a .mat is used by
    auto materialListUse = [&](u32 matKey, bool& world, bool& particle, bool& gamecode, bool& other) {
        for (u32 user : referrersOf(matKey)) {
            const std::string extension = scan.extensionOf(user);
            if (extension == "geo" || extension == "vii" || extension == "mtn" || extension == "lod" ||
                extension == "ssg" || extension == "trg" || extension == "gfx") {
                world = true;
            } else if (extension == "pam") {
                particle = true;
            } else if (extension == "reflx") {
                gamecode = true;
            } else if (extension != "mta") {
                other = true;
            }
        }
    };

    // The class and role a .tex gets from one material (.mta) that names it
    auto materialClass = [&](u32 mtaKey, u32 texKey, TextureRole& role) {
        auto found = scan.keyContent.find(mtaKey);
        bool screen = false;
        if (found != scan.keyContent.end()) {
            for (const MaterialLayerInfo& layer : scan.contents[found->second].materialLayers) {
                if (kScreenLayerClasses.count(layer.className)) screen = true;
                if (!kSlottedClasses.count(layer.className)) continue;
                for (size_t slot = 0; slot < layer.textureSlots.size(); slot++) {
                    if (layer.textureSlots[slot] != texKey) continue;
                    if (slot == kNormalSlot) role = TextureRole::NormalMap;
                    if (slot == kEncodedSlot && role != TextureRole::NormalMap) role = TextureRole::Encoded;
                }
            }
        }

        if (screen) return TextureClass::Screen;

        bool world = false, particle = false, gamecode = false, other = false;
        for (u32 user : referrersOf(mtaKey)) {
            const std::string extension = scan.extensionOf(user);
            if (extension == "mat") {
                materialListUse(user, world, particle, gamecode, other);
            } else if (extension == "reflx") {
                gamecode = true;
            } else {
                other = true;
            }
        }

        if (particle && !world) return TextureClass::Particle;
        if (world) return TextureClass::World;
        if (gamecode) return TextureClass::Gamecode;
        return TextureClass::MaterialOther;
    };

    // The class of one .tex
    auto texClass = [&](u32 texKey, TextureRole& role) {
        TextureClass result = TextureClass::None;
        for (u32 user : referrersOf(texKey)) {
            const std::string extension = scan.extensionOf(user);
            TextureClass found = TextureClass::MaterialOther;
            if (extension == "lml") {
                found = TextureClass::Lightmap;
            } else if (extension == "feu") {
                found = TextureClass::UserInterface;
            } else if (extension == "rdp" || extension == "lns" || extension == "tre") {
                found = TextureClass::Screen;
            } else if (extension == "lig") {
                found = TextureClass::LightCookie;
            } else if (extension == "reflx") {
                found = TextureClass::Gamecode;
            } else if (extension == "mta") {
                found = materialClass(user, texKey, role);
            }

            result = stricter(result, found);
        }

        return result == TextureClass::None ? TextureClass::Unreferenced : result;
    };

    // Every key of a texture content, so a .tdt held under several keys gathers all its users
    std::unordered_map<u32, std::vector<u32>> keysOfContent;
    for (const auto& [key, content] : scan.keyContent) keysOfContent[content].push_back(key);

    std::vector<TextureDecision> decisions(scan.contents.size());
    for (u32 index = 0; index < scan.contents.size(); index++) {
        const SourceContent& content = scan.contents[index];
        if (content.kind != ContentKind::Texture) continue;

        TextureDecision& decision = decisions[index];
        TextureClass textureClass = TextureClass::None;
        bool named = false;
        for (u32 tdtKey : keysOfContent[index]) {
            for (u32 texKey : referrersOf(tdtKey)) {
                if (scan.extensionOf(texKey) != "tex") continue;
                named = true;
                textureClass = stricter(textureClass, texClass(texKey, decision.role));
            }
        }

        decision.textureClass = named ? textureClass : TextureClass::Unreferenced;

        // The held-back levels: the class allows it, the texture is flat, and each held-back level passes the exe's
        // floor with smaller levels after it
        const TexturePolicyRow& row = policyRow(decision.textureClass);
        const TextureLayout& layout = *content.texture;
        const TextureLevelPiece& top = layout.levels.front();
        bool allowed = row.holdBack == HoldBack::Always ||
                       (row.holdBack == HoldBack::AboveSize && std::max(top.width, top.height) > row.sizeThreshold);
        if (!allowed || layout.faces != 1) continue;

        for (u32 level = 0; level < heldBackLevels && level + 1 < layout.mips; level++) {
            const TextureLevelPiece& piece = layout.levels[level];
            if (piece.width < kHoldBackFloor && piece.height < kHoldBackFloor) break;
            decision.heldBack = u8(level + 1);
        }
    }

    return decisions;
}

}  // namespace Host::DataPack
