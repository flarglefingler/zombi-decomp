// zd_pack_tests: the data optimiser's unit tests, on small synthetic inputs only (Tools/Pack/SyntheticData.h): the
// hashes against published vectors, the codecs' round trips and ranged reads, the block decoder, the .tdt and wave
// layouts, the scan and the texture classes, and whole packs (desktop, held-back levels left out, the lossy flag,
// the mobile target when astcenc is built in) proved by the verifier, the reader and determinism checks.
// Prints one line per failed check and a summary; exits 1 on a failure. Ours.

#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>

#include "BigFile/Archive.h"
#include "BigFile/Lzo.h"
#include "DataPack/AstcEncode.h"
#include "DataPack/BfzPacker.h"
#include "DataPack/BfzReader.h"
#include "DataPack/BfzSoundChunk.h"
#include "DataPack/BfzVerifier.h"
#include "DataPack/BfzWriter.h"
#include "DataPack/BlockDecode.h"
#include "DataPack/Hashing.h"
#include "DataPack/LzmaChunk.h"
#include "DataPack/LzoEncode.h"
#include "DataPack/Packer.h"
#include "DataPack/PackReader.h"
#include "DataPack/SoundCodecs.h"
#include "DataPack/SourceScan.h"
#include "DataPack/TexturePolicy.h"
#include "DataPack/Verifier.h"
#include "DataPack/WaveLayout.h"
#include "Tools/Pack/SyntheticData.h"

namespace Host::Tools {

namespace {

using namespace Host::DataPack;
namespace fs = std::filesystem;

int g_checks = 0;
int g_failures = 0;

void check(bool condition, const char* what, int line) {
    g_checks++;
    if (condition) return;
    g_failures++;
    std::printf("FAIL line %d: %s\n", line, what);
}

#define CHECK(condition) check((condition), #condition, __LINE__)

std::vector<u8> bytesOf(const char* text) { return std::vector<u8>(text, text + std::strlen(text)); }

std::vector<u8> fileBytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::vector<u8>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// The synthetic Data folder: keys and what they hold
constexpr u32 kKeyWorldTdt = 0x1000;     // 256x256 DXT1, named by a .tex a lightmap list names: tiered
constexpr u32 kKeyWorldTex = 0x1001;
constexpr u32 kKeyLightmapList = 0x1002;
constexpr u32 kKeyUiTdt = 0x2000;        // 256x256 DXT5, named by a .tex a .feu names: never held back
constexpr u32 kKeyUiTex = 0x2001;
constexpr u32 kKeyUi = 0x2002;
constexpr u32 kKeySmallTdt = 0x3000;     // 64x64 DXT1 lightmap: below the floor
constexpr u32 kKeySmallTex = 0x3001;
constexpr u32 kKeyNormalTdt = 0x4000;    // 512x512 BC5 lightmap: two levels pass the floor
constexpr u32 kKeyNormalTex = 0x4001;
constexpr u32 kKeyLonelyTdt = 0x5000;    // a .tdt no .tex names: unreferenced
constexpr u32 kKeyStereo = 0x6000;
constexpr u32 kKeySurround = 0x6001;     // 6 channels
constexpr u32 kKeyGeometry = 0x7000;     // 1.2 MiB: three parts
constexpr u32 kKeyVideo = 0x7001;
constexpr u32 kKeyBlob = 0x7002;         // not a resource
constexpr u32 kKeyTwin = 0x7003;         // the same bytes as kKeyBlob under another key
constexpr u32 kKeyEmpty = 0x7004;

void makeData(const fs::path& data) {
    fs::create_directories(data);
    const std::vector<u8> worldTdt = syntheticTexture(kFormatDxt1, 256, 256, 1);
    const std::vector<u8> uiTdt = syntheticTexture(kFormatDxt5, 256, 256, 2);
    const std::vector<u8> smallTdt = syntheticTexture(kFormatDxt1, 64, 64, 3);
    const std::vector<u8> normalTdt = syntheticTexture(kFormatBc5, 512, 512, 4);
    const std::vector<u8> lonelyTdt = syntheticTexture(kFormatBc4, 128, 128, 5);
    const std::vector<u8> blob = syntheticBytes(70000, 9, false);

    std::vector<SyntheticFile> common = {
        {kKeyUiTdt, "Ui_D.PC.tdt", uiTdt},
        {kKeyUiTex, "Ui_D.tex", syntheticResource("TEX_", std::vector<u8>(0x60, 0), {kKeyUiTdt})},
        {kKeyUi, "Menu.feu", syntheticResource("FEU", std::vector<u8>(40, 1), {kKeyUiTex})},
        {kKeyStereo, "Voice.PC.son", syntheticWave(2, 32000, 40000)},
        {kKeyLonelyTdt, "Lonely.PC.tdt", lonelyTdt},
        {kKeyBlob, "Blob.bin", blob},
        {kKeyEmpty, "Empty.bin", {}},
    };

    std::vector<SyntheticFile> level = {
        {kKeyWorldTdt, "Wall_D.PC.tdt", worldTdt},
        {kKeyWorldTex, "Wall_D.tex", syntheticResource("TEX_", std::vector<u8>(0x60, 0), {kKeyWorldTdt})},
        {kKeySmallTdt, "Small_LM.PC.tdt", smallTdt},
        {kKeySmallTex, "Small_LM.tex", syntheticResource("TEX_", std::vector<u8>(0x60, 0), {kKeySmallTdt})},
        {kKeyNormalTdt, "Big_LM.PC.tdt", normalTdt},
        {kKeyNormalTex, "Big_LM.tex", syntheticResource("TEX_", std::vector<u8>(0x60, 0), {kKeyNormalTdt})},
        {kKeyLightmapList, "Level.lml",
         syntheticResource("LML", std::vector<u8>(24, 2), {kKeyWorldTex, kKeySmallTex, kKeyNormalTex})},
        {kKeySurround, "Stem.PC.son", syntheticWave(6, 48000, 9000)},
        {kKeyGeometry, "Mesh.geo", syntheticResource("GEO", syntheticBytes(1200000, 7, true), {})},
        {kKeyVideo, "Clip.bik", syntheticBytes(90000, 8, false)},
        {kKeyTwin, "Twin.bin", blob},
        {kKeyUiTdt, "Ui_D.PC.tdt", uiTdt},  // a copy, as level archives carry them
        {kKeyStereo, "Voice.PC.son", syntheticWave(2, 32000, 40000)},
    };

    writeSyntheticArchive(data / "Gen_Common_0.lin.bfz", common);
    writeSyntheticArchive(data / "Wor_00000001_0.lin.bfz", level);
}

std::map<u32, std::vector<u8>> originals(const fs::path& data) {
    std::map<u32, std::vector<u8>> out;
    for (const auto& item : fs::directory_iterator(data)) {
        if (item.path().extension() != ".bfz") continue;
        LyN::BigFile::Archive archive(item.path());
        for (const auto& entry : archive.entries()) out.try_emplace(entry.key, archive.read(entry));
    }

    return out;
}

void testHashes() {
    CHECK(hexDigest(sha256Portable(bytesOf("abc"))) ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(hexDigest(sha256Portable(bytesOf(""))) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(hexDigest(sha256Portable(bytesOf("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"))) ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    const std::vector<u8> large = syntheticBytes(1000003, 1, false);
    CHECK(sha256(large) == sha256Portable(large));

    Sha256 incremental;
    incremental.update(std::span<const u8>(large).subspan(0, 12345));
    incremental.update(std::span<const u8>(large).subspan(12345));
    CHECK(incremental.finish() == sha256(large));

    CHECK(xxh64(bytesOf("")) == 0xEF46DB3751D8E999ull);
    CHECK(xxh64(bytesOf("abc")) == 0x44BC2CF5AD770999ull);
}

void testLayouts() {
    const std::vector<u8> texture = syntheticTexture(kFormatDxt1, 256, 128, 1);
    const auto layout = parseTextureLayout(texture);
    CHECK(layout.has_value());
    if (layout) {
        CHECK(layout->mips == 9);
        CHECK(layout->levels[0].width == 256 && layout->levels[0].height == 128);
        CHECK(layout->levels[0].pixelSize == 256 * 128 / 2);
        CHECK(layout->levels[1].offset == layout->levels[0].offset + layout->levels[0].size);
        CHECK(layout->levels[1].pixelOffset == layout->levels[1].offset + 4);
        CHECK(layout->tailSize == 0);
    }

    std::vector<u8> broken = texture;
    broken.pop_back();
    CHECK(!parseTextureLayout(broken).has_value());

    const std::vector<u8> wave = syntheticWave(2, 32000, 1000);
    const auto waveLayout = parseWaveLayout(wave);
    CHECK(waveLayout.has_value());
    if (waveLayout) {
        CHECK(waveLayout->format.channels == 2 && waveLayout->format.sampleRate == 32000);
        CHECK(waveLayout->pcmSize == 4000);
        CHECK(waveLayout->pcmOffset + waveLayout->pcmSize == wave.size());
    }
}

void testCodecs() {
    const std::vector<u8> wave = syntheticWave(2, 32000, 70000);
    const WaveLayout layout = *parseWaveLayout(wave);
    const auto pcm = std::span<const u8>(wave).subspan(layout.pcmOffset, layout.pcmSize);
    const std::vector<u8> flac = flacEncode(pcm, layout.format);
    CHECK(flac.size() < pcm.size());
    CHECK(flacDecode(flac, pcm.size()) == std::vector<u8>(pcm.begin(), pcm.end()));

    for (size_t offset : {size_t(0), size_t(1), size_t(4), size_t(64001), size_t(200000), size_t(279990)}) {
        const size_t size = std::min<size_t>(7777, pcm.size() - offset);
        const std::vector<u8> range = flacDecodeRange(flac, pcm.size(), offset, size);
        CHECK(range == std::vector<u8>(pcm.begin() + offset, pcm.begin() + offset + size));
    }

    const std::vector<u8> surround = syntheticWave(6, 48000, 5000);
    const WaveLayout surroundLayout = *parseWaveLayout(surround);
    const auto surroundPcm = std::span<const u8>(surround).subspan(surroundLayout.pcmOffset, surroundLayout.pcmSize);
    CHECK(flacDecode(flacEncode(surroundPcm, surroundLayout.format), surroundPcm.size()) ==
          std::vector<u8>(surroundPcm.begin(), surroundPcm.end()));

    const std::vector<u8> vorbis = vorbisEncode(pcm, layout.format, 0.3f);
    CHECK(vorbis.size() < flac.size());
    CHECK(vorbisDecode(vorbis, pcm.size()).size() == pcm.size());
}

void testBlockDecode() {
    // BC1: colour 0 pure red, colour 1 pure blue, every index 0 (red), then every index 1 (blue)
    const u8 red[8] = {0x00, 0xF8, 0x1F, 0x00, 0, 0, 0, 0};
    std::vector<u8> image = decodeTextureLevel(kFormatDxt1, 4, 4, red);
    CHECK(image[0] == 255 && image[1] == 0 && image[2] == 0 && image[3] == 255);
    const u8 blue[8] = {0x00, 0xF8, 0x1F, 0x00, 0x55, 0x55, 0x55, 0x55};
    image = decodeTextureLevel(kFormatDxt1, 4, 4, blue);
    CHECK(image[0] == 0 && image[2] == 255);

    // BC1's transparent mode: colour 0 <= colour 1, index 3 is transparent black
    const u8 cutout[8] = {0x1F, 0x00, 0x00, 0xF8, 0xFF, 0xFF, 0xFF, 0xFF};
    image = decodeTextureLevel(kFormatDxt1, 4, 4, cutout);
    CHECK(image[3] == 0 && image[0] == 0);

    // BC4: endpoints 200 and 100, index 0 everywhere, then index 1 everywhere
    const u8 single[8] = {200, 100, 0, 0, 0, 0, 0, 0};
    image = decodeTextureLevel(kFormatBc4, 4, 4, single);
    CHECK(image[0] == 200 && image[1] == 200 && image[3] == 255);
    const u8 bc5[16] = {200, 100, 0x49, 0x92, 0x24, 0x49, 0x92, 0x24, 10, 20, 0, 0, 0, 0, 0, 0};
    image = decodeTextureLevel(kFormatBc5, 4, 4, bc5);
    CHECK(image[0] == 100 && image[1] == 10 && image[2] == 0);

    // A level smaller than a block
    image = decodeTextureLevel(kFormatDxt1, 2, 1, red);
    CHECK(image.size() == 8 && image[4] == 255);
}

void testScanAndClasses(const fs::path& data) {
    CancelToken cancel;
    const SourceScan scan = scanSource(data, {}, {}, cancel);
    CHECK(scan.archives.size() == 2);
    CHECK(scan.keysWithDifferingCopies == 0);
    CHECK(scan.keyContent.size() == 18);
    CHECK(scan.keyContent.at(kKeyBlob) == scan.keyContent.at(kKeyTwin));  // one content under two keys
    CHECK(scan.contents[scan.keyContent.at(kKeyUiTdt)].copies == 2);

    const auto decisions = classifyTextures(scan, 1);
    auto decisionOf = [&](u32 key) { return decisions[scan.keyContent.at(key)]; };
    CHECK(decisionOf(kKeyWorldTdt).textureClass == TextureClass::Lightmap);
    CHECK(decisionOf(kKeyWorldTdt).heldBack == 1);
    CHECK(decisionOf(kKeyUiTdt).textureClass == TextureClass::UserInterface);
    CHECK(decisionOf(kKeyUiTdt).heldBack == 0);
    CHECK(decisionOf(kKeySmallTdt).heldBack == 0);
    CHECK(decisionOf(kKeyNormalTdt).heldBack == 1);
    CHECK(decisionOf(kKeyLonelyTdt).textureClass == TextureClass::Unreferenced);
    CHECK(decisionOf(kKeyGeometry).textureClass == TextureClass::None);

    const auto two = classifyTextures(scan, 2);
    CHECK(two[scan.keyContent.at(kKeyNormalTdt)].heldBack == 2);
    CHECK(two[scan.keyContent.at(kKeyWorldTdt)].heldBack == 2);  // its level 1 is 128 wide
    CHECK(classifyTextures(scan, 0)[scan.keyContent.at(kKeyWorldTdt)].heldBack == 0);
}

// Every key of the source read back from the pack, whole and in ranges
void checkReads(const PackReader& reader, const std::map<u32, std::vector<u8>>& source, bool exactTextures) {
    for (const auto& [key, bytes] : source) {
        const auto content = reader.contentOf(key);
        CHECK(content.has_value());
        if (!content) continue;
        const bool texture = reader.index().contents[*content].kind == ContentKind::Texture;
        if (!reader.contentPresent(*content)) continue;
        if (texture && !exactTextures) continue;
        CHECK(reader.readContent(*content) == bytes);
        if (bytes.size() > 10) {
            const u64 offset = bytes.size() / 3;
            const u64 size = std::min<u64>(bytes.size() - offset, 70001);
            CHECK(reader.readContentRange(*content, offset, size) ==
                  std::vector<u8>(bytes.begin() + offset, bytes.begin() + offset + size));
        }
    }
}

void testPacks(const fs::path& work, const fs::path& data) {
    CancelToken cancel;
    const SourceScan scan = scanSource(data, {}, {}, cancel);
    const auto source = originals(data);

    // Desktop: every content exact, against itself and against the source
    PackOptions options;
    options.output = work / "desktop";
    options.zstdLevel = 3;
    const auto decisions = classifyTextures(scan, options.heldBackLevels);
    const PackPlan plan = planPack(scan, decisions, options);
    CHECK(plan.bytesEstimate > 0 && plan.bytesEstimate < plan.bytesUpperBound);
    CHECK(plan.inputBytes > 0 && plan.freeBytes > 0);

    const PackResult result = pack(scan, decisions, options, {}, cancel);
    CHECK(result.contents == scan.contents.size());
    CHECK(result.omittedBytes == 0);
    VerifyOptions verifyOptions;
    verifyOptions.dataDir = data;
    VerifyResult verified = verifyPack(options.output, verifyOptions, {}, cancel);
    CHECK(verified.ok());
    CHECK(verified.exact == scan.contents.size());
    CHECK(verified.sourceEntries == 20);
    for (const auto& failure : verified.failures) std::printf("  %s\n", failure.c_str());
    {
        const PackReader reader(options.output);
        checkReads(reader, source, true);
        CHECK(reader.nameOf(kKeyGeometry) == "Mesh.geo");
        u32 mip0 = 0;
        for (const ChunkRow& chunk : reader.index().chunks) mip0 += chunk.tier == Tier::Mip0;
        CHECK(mip0 == 2);  // the 256 lightmap and the 512 one
        CHECK(fs::exists(options.output / "mip0_000.seg"));
    }

    // The same pack again with one thread: the same bytes (determinism)
    PackOptions single = options;
    single.output = work / "desktop-single";
    single.threads = 1;
    pack(scan, decisions, single, {}, cancel);
    CHECK(fileBytes(options.output / kIndexFileName) == fileBytes(single.output / kIndexFileName));
    CHECK(fileBytes(options.output / "base_000.seg") == fileBytes(single.output / "base_000.seg"));

    // A finished pack is refused without replace; leftovers of a run are removed, other files kept
    bool refused = false;
    try {
        pack(scan, decisions, options, {}, cancel);
    } catch (const Gear::LoadError&) {
        refused = true;
    }

    CHECK(refused);
    std::ofstream(options.output / "notes.txt") << "mine";
    std::ofstream(options.output / "base_099.seg") << "leftover";
    options.replace = true;
    pack(scan, decisions, options, {}, cancel);
    CHECK(fs::exists(options.output / "notes.txt"));
    CHECK(!fs::exists(options.output / "base_099.seg"));

    // A corrupted segment byte is caught
    {
        const fs::path segment = options.output / "base_000.seg";
        std::vector<u8> bytes = fileBytes(segment);
        bytes[bytes.size() / 2] ^= 0x40;
        std::ofstream(segment, std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        CHECK(!verifyPack(options.output, {}, {}, cancel).ok());
    }

    // Two held-back levels, left out of the package: the tiered textures are absent, everything else exact
    PackOptions reduced;
    reduced.output = work / "reduced";
    reduced.heldBackLevels = 2;
    reduced.omitHeldBack = true;
    const auto twoLevels = classifyTextures(scan, 2);
    const PackResult reducedResult = pack(scan, twoLevels, reduced, {}, cancel);
    CHECK(reducedResult.omittedBytes > 0);
    CHECK(!fs::exists(reduced.output / "mip0_000.seg"));
    verified = verifyPack(reduced.output, {}, {}, cancel);
    CHECK(verified.ok());
    CHECK(verified.absent == 2);
    {
        const PackReader reader(reduced.output);
        CHECK(reader.index().header.heldBackLevels == 2);
        checkReads(reader, source, true);
        bool threw = false;
        try {
            reader.readContent(*reader.contentOf(kKeyWorldTdt));
        } catch (const Gear::LoadError&) {
            threw = true;
        }

        CHECK(threw);
    }

    // The lossy evaluation flag: the waves are derived, everything else exact
    PackOptions lossy;
    lossy.output = work / "lossy";
    lossy.lossyVorbisQuality = 0.4f;
    pack(scan, decisions, lossy, {}, cancel);
    verified = verifyPack(lossy.output, {}, {}, cancel);
    CHECK(verified.ok());
    CHECK(verified.derived == 2);
    CHECK(PackReader(lossy.output).index().header.lossySound);

    // Cancelled before it starts: no index
    CancelToken stop;
    stop.cancel();
    PackOptions cancelled;
    cancelled.output = work / "cancelled";
    bool stopped = false;
    try {
        pack(scan, decisions, cancelled, {}, stop);
    } catch (const Cancelled&) {
        stopped = true;
    }

    CHECK(stopped);
    CHECK(!fs::exists(cancelled.output / kIndexFileName));

    // The mobile target, when astcenc is built in
    if (!astcAvailable()) {
        std::printf("note: built without astcenc, the mobile checks were skipped\n");
        return;
    }

    PackOptions mobile;
    mobile.output = work / "mobile";
    mobile.target = Target::Mobile;
    mobile.astcQuality = 10.0f;
    pack(scan, decisions, mobile, {}, cancel);
    verified = verifyPack(mobile.output, {}, {}, cancel);
    CHECK(verified.ok());
    CHECK(verified.derived == 5);  // the five BC textures
    const PackReader reader(mobile.output);
    checkReads(reader, source, false);
    const std::vector<u8> world = reader.readContent(*reader.contentOf(kKeyWorldTdt));
    const auto layout = parseTextureLayout(world);
    CHECK(layout && layout->format == astcFormatCode(6, false));  // a lightmap: 6x6
    if (layout) CHECK(layout->levels[0].pixelSize == size_t(43) * 43 * 16);
    const auto normal = parseTextureLayout(reader.readContent(*reader.contentOf(kKeyNormalTdt)));
    CHECK(normal && normal->format == astcFormatCode(6, false));  // BC5, but a lightmap's role is colour
}

// The mobile target's block sizes (data-optimiser.md 7.1): every class's colour block, and the role rows
void testAstcTable() {
    auto block = [](TextureClass textureClass, TextureRole role, u8 format, bool* normal) {
        TextureDecision decision;
        decision.textureClass = textureClass;
        decision.role = role;
        return astcBlockFor(decision, format, normal);
    };

    bool normal = true;
    CHECK(block(TextureClass::UserInterface, TextureRole::Colour, kFormatDxt5, &normal) == 4 && !normal);
    CHECK(block(TextureClass::Screen, TextureRole::Colour, kFormatDxt1, &normal) == 4);
    CHECK(block(TextureClass::Gamecode, TextureRole::Colour, kFormatDxt1, &normal) == 4);
    CHECK(block(TextureClass::Particle, TextureRole::Colour, kFormatDxt5, &normal) == 5);
    CHECK(block(TextureClass::World, TextureRole::Colour, kFormatDxt1, &normal) == 6 && !normal);
    CHECK(block(TextureClass::Lightmap, TextureRole::Colour, kFormatBc5, &normal) == 6 && !normal);

    // A BC5 normal map: 5x5 in the normal layout; an RGB (DXT1) one: 6x6, three channels
    CHECK(block(TextureClass::World, TextureRole::NormalMap, kFormatBc5, &normal) == 5 && normal);
    CHECK(block(TextureClass::World, TextureRole::NormalMap, kFormatDxt1, &normal) == 6 && !normal);

    // _ENC maps: 6x6 whatever the source
    CHECK(block(TextureClass::World, TextureRole::Encoded, kFormatDxt1, &normal) == 6 && !normal);
    CHECK(block(TextureClass::World, TextureRole::Encoded, kFormatDxt5, &normal) == 6 && !normal);
    CHECK(block(TextureClass::Gamecode, TextureRole::Encoded, kFormatDxt5, &normal) == 6);

    // Every row names a block ASTC has, and the policy text the index records lists every row
    for (const TexturePolicyRow& row : kTexturePolicy) CHECK(isAstcFormat(astcFormatCode(row.astcBlock, false)));
    for (const TextureRoleRow& row : kTextureRoles) {
        CHECK(row.astcBlock == 0 || isAstcFormat(astcFormatCode(row.astcBlock, row.normalLayout)));
    }

    const std::string text = policyText();
    CHECK(std::count(text.begin(), text.end(), '\n') == long(kTexturePolicy.size() + kTextureRoles.size() + 1));
}

void testAstcRoundTrip() {
    if (!astcAvailable()) return;
    std::vector<u8> rgba(64 * 64 * 4);
    for (size_t i = 0; i < rgba.size(); i++) rgba[i] = u8((i % 4 == 3) ? 255 : (i / 4 % 64) * 4);
    AstcEncoder encoder(60.0f);
    const std::vector<u8> blocks = encoder.encode(rgba, 64, 64, 4, false);
    CHECK(blocks.size() == 16 * 16 * 16);
    const std::vector<u8> back = encoder.decode(blocks, 64, 64, 4, false);
    int worst = 0;
    for (size_t i = 0; i < rgba.size(); i++) worst = std::max(worst, std::abs(int(rgba[i]) - int(back[i])));
    CHECK(worst <= 8);
    CHECK(encoder.encode(rgba, 3, 5, 6, true).size() == 16);  // smaller than a block
}


// The .bfz target's codecs: the clean-room LZO encoder judged by the engine's decoder, LZMA, the sound chunks, and the
// .tdt top-level split
void testBfzCodecs() {
    u32 seed = 11;
    auto lzoRoundTrip = [](const std::vector<u8>& input) {
        const std::vector<u8> packed = lzo1xCompress(input);
        std::vector<u8> back(input.size() + 1);
        const long size = LyN::BigFile::lzo1xDecompress(packed.data(), packed.size(), back.data(), input.size());
        back.resize(input.size());
        return size == long(input.size()) && back == input;
    };

    int lzoGood = 0, lzoCases = 0;
    for (size_t size : {0, 1, 2, 3, 4, 5, 17, 18, 19, 238, 239, 240, 255, 256, 270, 271, 1000, 65536, 524288}) {
        for (int kind = 0; kind < 4; kind++) {
            std::vector<u8> input;
            if (kind == 0) input.assign(size, 0);
            if (kind == 1) input = syntheticBytes(size, seed++, false);
            if (kind == 2) input = syntheticBytes(size, seed++, true);
            if (kind == 3) {  // long-distance repeats (the M4 matches)
                input = syntheticBytes(size, seed++, false);
                for (size_t i = 20000; i < size; i++) input[i] = input[i - 20000 + (i % 7)];
            }

            lzoCases++;
            lzoGood += lzoRoundTrip(input) ? 1 : 0;
        }
    }

    CHECK(lzoGood == lzoCases);
    const std::vector<u8> pattern = syntheticBytes(200000, 3, true);
    CHECK(lzo1xCompress(pattern).size() < pattern.size() / 2);

    const std::vector<u8> geometry = syntheticBytes(300000, 4, true);
    const std::vector<u8> lzma = lzmaChunkCompress(geometry);
    CHECK(lzma.size() < geometry.size() / 2);
    CHECK(lzmaChunkDecompress(lzma, geometry.size()) == geometry);
    bool threw = false;
    try {
        lzmaChunkDecompress(std::span<const u8>(lzma).subspan(0, 3), geometry.size());
    } catch (const Gear::LoadError&) {
        threw = true;
    }

    CHECK(threw);

    // A sound chunk: a header, a wave's PCM starting mid-frame of the chunk's address space, and the bytes after it
    const std::vector<u8> wave = syntheticWave(2, 32000, 30000);
    const std::optional<WaveLayout> layout = parseWaveLayout(wave);
    CHECK(layout.has_value());
    if (layout) {
        const u64 base = 0x1000;  // the chunk's unpacked offset
        std::vector<u8> chunk = syntheticBytes(37, 5, false);
        const u64 waveAt = base + chunk.size();
        chunk.insert(chunk.end(), wave.begin(), wave.end());
        const std::vector<PcmRange> ranges = {{waveAt + layout->pcmOffset, layout->pcmSize, layout->format}};
        const std::vector<u8> packed = soundChunkCompress(chunk, base, ranges);
        CHECK(packed.size() < chunk.size());
        CHECK(soundChunkDecompress(packed, chunk.size()) == chunk);

        // The same chunk cut in two, each half on its own
        const size_t half = chunk.size() / 2 + 1;
        const std::span<const u8> first(chunk.data(), half), second(chunk.data() + half, chunk.size() - half);
        CHECK(soundChunkDecompress(soundChunkCompress(first, base, ranges), first.size()) ==
              std::vector<u8>(first.begin(), first.end()));
        CHECK(soundChunkDecompress(soundChunkCompress(second, base + half, ranges), second.size()) ==
              std::vector<u8>(second.begin(), second.end()));
    }

    // The top-level split: a valid smaller .tdt and a .mip0 that join back byte for byte
    const std::vector<u8> texture = syntheticTexture(kFormatDxt1, 256, 128, 6);
    const std::optional<SplitTexture> split = splitTopLevel(texture);
    CHECK(split.has_value());
    if (split) {
        const std::optional<TextureLayout> original = parseTextureLayout(texture);
        const std::optional<TextureLayout> reduced = parseTextureLayout(split->reduced);
        CHECK(reduced.has_value());
        if (reduced && original) {
            CHECK(reduced->mips + 1 == original->mips);
            CHECK(reduced->levels[0].width == 128 && reduced->levels[0].height == 64);
        }

        CHECK(split->mip0.size() == 4 + textureLevelSize(kFormatDxt1, 256, 128));
        CHECK(joinTopLevel(split->reduced, split->mip0) == texture);
    }

    CHECK(!splitTopLevel(syntheticTexture(kFormatDxt1, 1, 1, 7)).has_value());  // one level: nothing to split
}

// A written archive read back by the engine's reader (LZO) and the tool's (every type), the tables as retail has them
void testBfzWriter(const fs::path& work) {
    const std::vector<u8> a = syntheticBytes(700000, 21, true), b = syntheticBytes(5000, 22, false);
    const std::vector<u64> sizes = {a.size(), b.size(), 0};
    std::vector<u8> data(a);
    data.insert(data.end(), b.begin(), b.end());
    const std::vector<BfzEntryRow> entries = {
        {0x30, "B.bin", 1}, {0x10, "A.geo", 0}, {0x20, "A copy.geo", 0}, {0x40, "Empty.bin", 2}};

    for (BfzType type : {BfzType::Lzo, BfzType::Lzma, BfzType::Stored}) {
        const fs::path path = work / Gear::format("Test_%s_0.lin.bfz", bfzTypeName(type));
        const BfzWriteResult result = writeBfz(path, type, sizes, entries, data, bfzEncoderFor(type), 2);
        CHECK(result.chunks == 2);
        CHECK(fs::file_size(path) == result.fileBytes);

        const BfzReader reader(path);
        CHECK(reader.type() == type);
        CHECK(reader.entries().size() == 4);
        std::map<u32, std::vector<u8>> read;
        for (const BfzReadEntry& entry : reader.entries()) read[entry.key] = reader.read(entry);
        CHECK(read[0x10] == a && read[0x20] == a && read[0x30] == b && read[0x40].empty());
        CHECK(reader.entries()[0].key == 0x10 && reader.entries()[1].key == 0x20);  // ascending offsets, then key

        const std::vector<u8> file = fileBytes(path);
        CHECK(Gear::readU32(&file[0x08]) == u32(type));
        CHECK(Gear::readU32(&file[0x48]) == bfzChunkCapacity(2) && bfzChunkCapacity(2) == 2);
        CHECK(Gear::readU32(&file[0x68]) == kBfzHeaderConstant);
        if (type == BfzType::Lzo) {
            LyN::BigFile::Archive archive(path);  // the engine's reader
            bool same = archive.entries().size() == 4;
            for (const auto& entry : archive.entries()) same = same && archive.read(entry) == read[entry.key];
            CHECK(same);
        }
    }

    CHECK(bfzChunkCapacity(1) == 1 && bfzChunkCapacity(74) == 110 && bfzChunkCapacity(418) == 626);
}

// Whole folders from the synthetic Data folder, proved by the verifier
void testBfzFolders(const fs::path& work, const fs::path& data) {
    CancelToken cancel;
    const SourceScan scan = scanSource(data, {}, nullptr, cancel);
    const std::vector<TextureDecision> decisions = classifyTextures(scan, 1);
    const std::map<u32, std::vector<u8>> source = originals(data);

    BfzOptions options;
    options.output = work / "bfz-desktop";
    options.threads = 2;
    const BfzPlan plan = planBfz(scan, decisions, options);
    CHECK(plan.splitTextures == 0);  // the desktop target holds nothing back
    std::vector<std::string> names;
    for (const BfzArchivePlan& archive : plan.archives) names.push_back(archive.fileName);
    CHECK((names == std::vector<std::string>{"Gen_Common_0.lin.bfz", "Wor_00000001_0.lin.bfz"}));

    writeBfzFolder(scan, decisions, options, nullptr, cancel);
    BfzVerifyResult verify = verifyBfzFolder(options.output, scan, {2}, nullptr, cancel);
    for (const std::string& failure : verify.failures) std::printf("  %s\n", failure.c_str());
    CHECK(verify.ok());
    CHECK(verify.engineReader);
    CHECK(verify.exact == source.size() && verify.derived == 0);

    // The dedup: the shared texture and the twin keys in Gen_Common only, the twins on one offset
    const BfzReader common(options.output / "Gen_Common_0.lin.bfz");
    const BfzReader level(options.output / "Wor_00000001_0.lin.bfz");
    std::map<u32, BfzReadEntry> commonKeys;
    for (const auto& entry : common.entries()) commonKeys[entry.key] = entry;
    CHECK(commonKeys.count(kKeyUiTdt) && commonKeys.count(kKeyTwin) && commonKeys.count(kKeyStereo));
    CHECK(commonKeys[kKeyTwin].offset == commonKeys[kKeyBlob].offset);
    bool levelClean = true;
    for (const auto& entry : level.entries()) levelClean = levelClean && !commonKeys.count(entry.key);
    CHECK(levelClean);
    CHECK(fileBytes(options.output / "Gen_Common_0.lin.bfz") == fileBytes(options.output / "Gen_Common_0.lin.bfz"));

    // The same run again gives the same bytes
    const std::vector<u8> first = fileBytes(options.output / "Wor_00000001_0.lin.bfz");
    bool refused = false;
    try {
        writeBfzFolder(scan, decisions, options, nullptr, cancel);
    } catch (const Gear::LoadError&) {
        refused = true;
    }

    CHECK(refused);
    options.replace = true;
    writeBfzFolder(scan, decisions, options, nullptr, cancel);
    CHECK(fileBytes(options.output / "Wor_00000001_0.lin.bfz") == first);

    // The compact profile: the codecs grouped into parts of their own
    BfzOptions compact = options;
    compact.output = work / "bfz-compact";
    compact.profile = BfzProfile::Compact;
    const BfzPlan compactPlan = planBfz(scan, decisions, compact);
    std::map<std::string, BfzType> types;
    for (const BfzArchivePlan& archive : compactPlan.archives) types[archive.fileName] = archive.type;
    CHECK(types.size() == 7);  // Gen_Common: LZO, LZMA, FLAC; Wor: LZO, LZMA, FLAC, stored (the video)
    writeBfzFolder(scan, decisions, compact, nullptr, cancel);
    verify = verifyBfzFolder(compact.output, scan, {2}, nullptr, cancel);
    for (const std::string& failure : verify.failures) std::printf("  %s\n", failure.c_str());
    CHECK(verify.ok());
    CHECK(!verify.engineReader);
    CHECK(verify.exact == source.size());

    if (!astcAvailable()) return;

    // The mobile target: ASTC, the tiered textures' top levels in Mip0_Common
    BfzOptions mobile = options;
    mobile.output = work / "bfz-mobile";
    mobile.target = Target::Mobile;
    mobile.astcQuality = 10;
    const BfzPlan mobilePlan = planBfz(scan, decisions, mobile);
    CHECK(mobilePlan.splitTextures >= 1);
    CHECK(mobilePlan.archives.back().family == "Mip0_Common");
    writeBfzFolder(scan, decisions, mobile, nullptr, cancel);
    verify = verifyBfzFolder(mobile.output, scan, {2}, nullptr, cancel);
    for (const std::string& failure : verify.failures) std::printf("  %s\n", failure.c_str());
    CHECK(verify.ok());
    CHECK(verify.joined == mobilePlan.splitTextures);
    CHECK(verify.mip0Entries == mobilePlan.mip0Entries);
    CHECK(verify.derived >= 1);

    const BfzReader mip0(mobile.output / "Mip0_Common_0.lin.bfz");
    CHECK(!mip0.entries().empty() && mip0.entries()[0].key >= kMip0FirstKey);
    CHECK(mip0.entries()[0].name.size() > 5 &&
          mip0.entries()[0].name.compare(mip0.entries()[0].name.size() - 5, 5, ".mip0") == 0);

    // Without the top levels: the reduced textures alone, counted as held back
    BfzOptions small = mobile;
    small.output = work / "bfz-mobile-small";
    small.omitHeldBack = true;
    const BfzResult smallResult = writeBfzFolder(scan, decisions, small, nullptr, cancel);
    CHECK(smallResult.omittedBytes > 0);
    CHECK(!fs::exists(small.output / "Mip0_Common_0.lin.bfz"));
    verify = verifyBfzFolder(small.output, scan, {2}, nullptr, cancel);
    for (const std::string& failure : verify.failures) std::printf("  %s\n", failure.c_str());
    CHECK(verify.ok());
    CHECK(verify.heldBackAbsent == mobilePlan.splitTextures);
}

}  // namespace

int runTests() {
    const fs::path work = fs::temp_directory_path() / ("zd_pack_tests_" + std::to_string(getpid()));
    fs::remove_all(work);
    fs::create_directories(work);
    const fs::path data = work / "Data";
    makeData(data);

    try {
        testHashes();
        testLayouts();
        testCodecs();
        testBlockDecode();
        testAstcTable();
        testAstcRoundTrip();
        testScanAndClasses(data);
        testPacks(work, data);
        testBfzCodecs();
        testBfzWriter(work);
        testBfzFolders(work, data);
    } catch (const std::exception& error) {
        std::printf("FAIL: exception: %s\n", error.what());
        g_failures++;
    }

    fs::remove_all(work);
    std::printf("zd_pack_tests: %d checks, %d failed\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}

}  // namespace Host::Tools

int main() { return Host::Tools::runTests(); }
