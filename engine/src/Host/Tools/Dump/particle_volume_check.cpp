#include "particle_volume_check.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "Particles/ParticleVolume.h"

namespace Host::Tools {

namespace {

f32 floatOf(u32 bits) {
    f32 f;
    std::memcpy(&f, &bits, 4);
    return f;
}

u32 bitsOf(f32 f) {
    u32 b;
    std::memcpy(&b, &f, 4);
    return b;
}

struct Reader {
    std::istringstream ss;
    explicit Reader(const std::string& line) : ss(line) {}
    std::string word() {
        std::string t;
        ss >> t;
        return t;
    }

    f32 flt() { return floatOf(u32(std::strtoul(word().c_str(), nullptr, 16))); }
};

}  // namespace

int particleVolumeCheck(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("particle volume: cannot read %s\n", path);
        return 1;
    }

    int cases = 0, bad = 0, lists = 0, empty = 0, nulls = 0, emitters = 0;
    std::string text;
    int line = 0;
    while (std::getline(in, text)) {
        line++;
        if (text.empty()) continue;
        Reader r(text);
        if (r.word() != "B") continue;
        const size_t slots = size_t(std::strtoul(r.word().c_str(), nullptr, 10));
        std::vector<LyN::Particles::VolumeEmitter> list;
        for (size_t i = 0; i < slots; i++) {
            const std::string kind = r.word();
            if (kind == "-") {
                empty++;
            } else if (kind == "N") {  // an emitter without a .pam: not in the engine's list (0x538730 skips it)
                nulls++;
            } else {
                LyN::Particles::VolumeEmitter e;
                for (auto& row : e.rows)
                    for (f32& v : row) v = r.flt();
                e.translation = {r.flt(), r.flt(), r.flt()};
                e.lo = {r.flt(), r.flt(), r.flt()};
                e.hi = {r.flt(), r.flt(), r.flt()};
                list.push_back(e);
                emitters++;
            }
        }

        r.word();  // |
        f32 want[6], wantVolume[6];
        for (f32& v : want) v = r.flt();
        r.word();  // |
        for (f32& v : wantVolume) v = r.flt();
        const LyN::Particles::ParticleBox box = LyN::Particles::itemBox(slots, list);
        const LyN::K3D::ObjectVolume volume = LyN::Particles::boxVolume(box);
        const f32 got[6] = {box.lo.x, box.lo.y, box.lo.z, box.hi.x, box.hi.y, box.hi.z};
        const f32 gotVolume[6] = {volume.center.x, volume.center.y, volume.center.z,
                                  volume.half.x,   volume.half.y,   volume.half.z};
        bool same = true;

        for (int i = 0; i < 6; i++)
            same = same && bitsOf(got[i]) == bitsOf(want[i]) && bitsOf(gotVolume[i]) == bitsOf(wantVolume[i]);
        cases++;
        lists += slots != 0;
        if (!same && bad++ < 8) std::printf("particle volume: case on line %d differs from the exe's\n", line);
    }

    std::printf(
        "particle volume: %d cases (%d lists with %d emitters, %d empty slots, %d emitters without a .pam), %d differ from the exe's\n",
        cases, lists, emitters, empty, nulls, bad);
    return bad == 0 && cases > 0 ? 0 : 1;
}

}  // namespace Host::Tools
