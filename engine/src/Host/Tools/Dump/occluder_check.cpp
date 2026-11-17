#include "occluder_check.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "K3D/Occluder/OccluderFile.h"
#include "K3D/Occluder/Occluder.h"
#include "K3D/Occluder/OccluderSelect.h"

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
    u32 hex() {
        std::string t;
        ss >> t;
        return u32(std::strtoul(t.c_str(), nullptr, 16));
    }

    f32 flt() { return floatOf(hex()); }
    i64 num() {
        i64 v = 0;
        ss >> v;
        return v;
    }

    void floats(f32* out, size_t n) {
        for (size_t i = 0; i < n; i++) out[i] = flt();
    }

    std::string word() {
        std::string t;
        ss >> t;
        return t;
    }
};

struct Tally {
    int cases = 0, bad = 0;
    void note(bool ok, const char* kind, int line) {
        cases++;
        if (!ok && bad++ < 8) std::printf("occluders: %s case on line %d differs from the exe's\n", kind, line);
    }
};

bool sameBits(const f32* a, const f32* b, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (bitsOf(a[i]) != bitsOf(b[i])) return false;
    return true;
}

void checkHull(Reader& r, Tally& t, int line) {
    const f32 weld = r.flt();
    const size_t n = size_t(r.num());
    std::vector<Gear::Vec3> pts(n);

    for (auto& p : pts) {
        p.x = r.flt();
        p.y = r.flt();
        p.z = r.flt();
    }

    r.word();  // |
    const size_t count = size_t(r.num());
    std::vector<Gear::Vec3> want(count);
    for (auto& p : want) {
        p.x = r.flt();
        p.y = r.flt();
        p.z = r.flt();
    }

    const std::vector<Gear::Vec3> got = LyN::K3D::convexHull(pts, weld);
    bool ok = got.size() == want.size();
    for (size_t i = 0; ok && i < got.size(); i++) ok = sameBits(&got[i].x, &want[i].x, 3);
    t.note(ok, "hull", line);
}

void checkView(Reader& r, Tally& t, int line) {
    LyN::K3D::DeviceCamera dev;
    r.floats(dev.projection, 16);
    r.floats(dev.cameraToWorld, 16);
    r.word();
    f32 toClip[16], fromClip[16];
    r.floats(toClip, 16);
    r.floats(fromClip, 16);
    const f32 near[4] = {0, 0, 0, 0};
    const LyN::K3D::OcclusionView v = LyN::K3D::makeOcclusionView(dev, near, 0);
    t.note(sameBits(v.toClip, toClip, 16) && sameBits(v.fromClip, fromClip, 16), "view matrices", line);
}

void checkSector(Reader& r, Tally& t, int line) {
    LyN::K3D::OcclusionView view;
    r.floats(view.toClip, 16);
    r.floats(view.fromClip, 16);
    r.floats(view.viewProj, 16);
    r.floats(view.nearPlane, 4);
    view.farDistance = r.flt();
    r.floats(view.direction, 3);
    r.floats(view.eye, 3);
    view.merge = r.num() != 0;
    const bool gathers = r.num() != 0;
    const u32 stamp = u32(r.num());
    LyN::K3D::VolumePlanes vol;
    std::vector<std::array<f32, 4>> planes;

    vol.skip = u8(r.num());
    const size_t np = size_t(r.num());
    planes.resize(np);
    for (auto& p : planes) r.floats(p.data(), 4);
    vol.planes = &planes;
    std::vector<size_t> carried(size_t(r.num()));
    for (size_t& c : carried) c = size_t(r.num());
    std::vector<LyN::K3D::Occluder> occ;
    const size_t npoly = size_t(r.num());
    for (size_t i = 0; i < npoly; i++) {
        std::vector<Gear::Vec3> poly(size_t(r.num()));
        for (auto& p : poly) {
            p.x = r.flt();
            p.y = r.flt();
            p.z = r.flt();
        }

        occ.push_back(LyN::K3D::Occluder::make(poly));
    }

    r.word();  // |
    std::vector<size_t> want(size_t(r.num()));
    for (size_t& w : want) w = size_t(r.num());
    std::vector<std::vector<f32>> wantGroups(size_t(r.num()));
    for (auto& g : wantGroups) {
        g.resize(4 * size_t(r.num()));
        r.floats(g.data(), g.size());
    }

    struct EntryState {
        f32 area, key;
        int planes;
    };

    std::vector<EntryState> wantState(want.size());
    for (auto& e : wantState) {
        e.area = r.flt();
        e.planes = int(r.num());
        e.key = r.flt();
    }

    // the carried ones were gathered by an earlier entry: projected, and not stamped for this one
    std::vector<LyN::K3D::Occluder*> list;
    for (size_t c : carried) {
        occ[c].project(view);
        occ[c].stamp = stamp - 1;
        list.push_back(&occ[c]);
    }

    std::vector<LyN::K3D::Occluder*> inSector;
    for (auto& o : occ) inSector.push_back(&o);
    const std::vector<LyN::K3D::PlaneGroup> groups = LyN::K3D::enterSector(view, inSector, gathers, vol, stamp, list);
    bool ok = list.size() == want.size();
    for (size_t i = 0; ok && i < list.size(); i++) {
        ok = size_t(list[i] - occ.data()) == want[i] && bitsOf(list[i]->area) == bitsOf(wantState[i].area) &&
             list[i]->planeCount == wantState[i].planes && bitsOf(list[i]->key) == bitsOf(wantState[i].key);
    }

    ok = ok && groups.size() == wantGroups.size();
    for (size_t g = 0; ok && g < groups.size(); g++) {
        ok = groups[g].planes.size() * 4 == wantGroups[g].size();
        for (size_t p = 0; ok && p < groups[g].planes.size(); p++)
            ok = sameBits(groups[g].planes[p].data(), &wantGroups[g][4 * p], 4);
    }

    t.note(ok, "sector entry", line);
}

void checkGroups(Reader& r, Tally& t, int line) {
    Gear::Vec3 centre;
    centre.x = r.flt();
    centre.y = r.flt();
    centre.z = r.flt();
    const f32 radius = r.flt();
    f32 M[16];
    r.floats(M, 16);
    f32 near[4];
    r.floats(near, 4);
    r.flt();  // the far distance
    r.num();  // no volume planes
    std::vector<LyN::K3D::PlaneGroup> groups(size_t(r.num()));
    for (auto& g : groups) {
        g.planes.resize(size_t(r.num()));
        for (auto& p : g.planes) r.floats(p.data(), 4);
    }

    r.word();  // |
    const bool accepted = r.num() != 0;

    // the centre under the matrix (0xB65A20: ((m8 z + m4 y) + m0 x) + m12)
    const Gear::Vec3 c{M[8] * centre.z + M[4] * centre.y + M[0] * centre.x + M[12],
                       M[9] * centre.z + M[5] * centre.y + M[1] * centre.x + M[13],
                       M[10] * centre.z + M[6] * centre.y + M[2] * centre.x + M[14]};

    t.note(!LyN::K3D::groupsHideSphere(groups, c, radius) == accepted, "sphere groups", line);
}

void checkBoxGroups(Reader& r, Tally& t, int line) {
    Gear::Vec3 centre, half;
    centre.x = r.flt();
    centre.y = r.flt();
    centre.z = r.flt();
    half.x = r.flt();
    half.y = r.flt();
    half.z = r.flt();
    Gear::Mat4 world;
    r.floats(world.m, 16);
    std::vector<LyN::K3D::PlaneGroup> groups(size_t(r.num()));
    for (auto& g : groups) {
        g.planes.resize(size_t(r.num()));
        for (auto& p : g.planes) r.floats(p.data(), 4);
    }

    r.word();  // |
    const bool accepted = r.num() != 0;
    t.note(!LyN::K3D::groupsHideOrientedBox(groups, world, centre, half) == accepted, "box groups", line);
}

}  // namespace

int occluderCheck(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("occluders: cannot read %s\n", path);
        return 1;
    }

    Tally t;
    std::string text;
    int line = 0, hulls = 0, views = 0, sectors = 0, groupsN = 0;
    while (std::getline(in, text)) {
        line++;
        if (text.empty()) continue;
        Reader r(text);
        const std::string kind = r.word();
        if (kind == "H") {
            checkHull(r, t, line);
            hulls++;
        } else if (kind == "V") {
            checkView(r, t, line);
            views++;
        } else if (kind == "S") {
            checkSector(r, t, line);
            sectors++;
        } else if (kind == "G") {
            checkGroups(r, t, line);
            groupsN++;
        } else if (kind == "B") {
            checkBoxGroups(r, t, line);
            groupsN++;
        }
    }

    std::printf(
        "occluders: %d cases (%d hulls, %d view matrices, %d sector entries, %d group tests), %d differ from the exe's\n",
        t.cases, hulls, views, sectors, groupsN, t.bad);
    return t.bad == 0 && t.cases > 0 ? 0 : 1;
}

}  // namespace Host::Tools
