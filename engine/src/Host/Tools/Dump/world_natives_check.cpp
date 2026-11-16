#include "world_natives_check.h"

#include <cstdio>

#include "CollisionObject/COB.h"
#include "K3D/Visual/visual.h"
#include "Texts/DialogSDK.h"

namespace Host::Tools {

namespace {

int failures = 0;

void expect(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) failures++;
}

// 0x6A1A60 through the DialogSDK's setters (0x6A1C60 / 0x6A1C90): the voices' language keeps 0, 2, 3,
// 4, 5 and 0x1A, the texts' also 6, 7 and 0xB; any other value, a negative one too, is 0
void languages(const LyN::BigFile::Library& lib) {
    LyN::Texts::DialogSdk sdk(lib);
    bool table = true;
    for (int language = -2; language < 0x24; ++language) {
        sdk.languagesSet(language, language);
        const bool voices = language == 0 || (language >= 2 && language <= 5) || language == 0x1A;
        const bool texts = voices || language == 6 || language == 7 || language == 0xB;
        if (sdk.audioLanguageGet() != (voices ? language : 0) || sdk.textLanguageGet() != (texts ? language : 0))
            table = false;
    }

    expect(table, "language table: 0, 2-5, 0x1A kept; 6, 7, 0xB kept for the texts only; the rest 0 (0x6A1A60)");
}

// 0x7BA650 snaps a triangle's face normal in place (components under 1e-5 become 0) at its first test:
// until then the mesh reaper's neighbour read (0x6B87A0) sees the file's value, afterwards the snapped one
// (OT-0002); the shipped collision meshes hold 22,597 such components in 662 of 832 meshes (zd_physics
// --cob-census)
void normalSnapping() {
    LyN::K3D::GeometricMesh mesh;
    mesh.points = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    LyN::K3D::Element element;
    LyN::K3D::Triangle triangle{};
    triangle.point[1] = 1;
    triangle.point[2] = 2;
    element.triangles = {triangle, triangle};
    element.faceNormals = {{3e-6f, 0.5f, -2e-7f}, {2e-5f, 0.0f, 1.0f}};
    mesh.elements = {element};
    const LyN::CollisionObject::Geometry g = LyN::CollisionObject::buildGeometry(mesh);
    const auto& stored = g.elements[0].normals;
    expect(stored[0].x == 3e-6f && stored[0].z == -2e-7f, "face normals: the file's value until the first test");
    const Gear::Vec3 snapped = g.normalSnapped(0, 0);
    expect(snapped.x == 0.0f && snapped.y == 0.5f && snapped.z == 0.0f,
           "face normals: the first test snaps below 1e-5 to 0");
    expect(stored[0].x == 0.0f && stored[1].x == 2e-5f,
           "face normals: snapped in place, the other triangle's untouched");
    expect(g.normalSnapped(0, 1).x == 2e-5f, "face normals: a component of 1e-5 or more stays");
}

}  // namespace

int worldNativesCheck(const LyN::BigFile::Library& lib) {
    languages(lib);
    normalSnapping();
    return failures ? 1 : 0;
}

}  // namespace Host::Tools
