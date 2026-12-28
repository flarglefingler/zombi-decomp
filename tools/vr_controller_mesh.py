#!/usr/bin/env python3
"""Converts Meta's Quest 2 controller art (quest2_controllers_div0.fbx, a text FBX) into the mesh file the headset view
draws (engine/src/Host/VR/EyeOverlay.mm).

    tools/vr_controller_mesh.py quest2_controllers_div0.fbx engine/assets/vr/quest2_controllers.mesh

The file: "ZDHM", then for the left and the right controller a u32 vertex count, a u32 index count, the vertices (position in
metres, normal, uv: 8 f32) and the triangles (u32). The axes are the art's: x to the left, y up, z ahead.
"""
import re
import struct
import sys


def block(text, at):
    """The text between the braces that open at or after `at`."""
    start = text.index("{", at)
    depth = 0
    for match in re.compile(r"[{}]").finditer(text, start):
        depth += 1 if match.group() == "{" else -1
        if depth == 0:
            return text[start + 1 : match.start()]
    raise ValueError("unbalanced braces")


def array(text, name, kind):
    at = re.search(r"\b" + name + r": \*\d+ \{", text)
    if not at:
        return None
    body = block(text, at.start())
    return [kind(value) for value in body[body.index("a:") + 2 :].split(",")]


def mesh(geometry):
    points = array(geometry, "Vertices", float)
    corners = array(geometry, "PolygonVertexIndex", int)
    normal_layer = block(geometry, geometry.index("LayerElementNormal:"))
    uv_layer = block(geometry, geometry.index("LayerElementUV:"))
    normals = array(normal_layer, "Normals", float)
    normal_index = array(normal_layer, "NormalsIndex", int)
    uvs = array(uv_layer, "UV", float)
    uv_index = array(uv_layer, "UVIndex", int)
    by_vertex = "ByVert" in re.search(r'MappingInformationType: "(\w+)"', normal_layer).group(1)

    vertices, found, triangles, polygon = [], {}, [], []
    for corner, index in enumerate(corners):
        last = index < 0
        point = ~index if last else index
        n = point if by_vertex else corner
        n = normal_index[n] if normal_index else n
        t = uv_index[corner] if uv_index else corner
        vertex = (
            *(points[point * 3 + axis] * 0.01 for axis in range(3)),
            *normals[n * 3 : n * 3 + 3],
            uvs[t * 2],
            1.0 - uvs[t * 2 + 1],
        )
        polygon.append(found.setdefault(vertex, len(vertices)))
        if polygon[-1] == len(vertices):
            vertices.append(vertex)
        if last:
            for i in range(1, len(polygon) - 1):
                triangles += (polygon[0], polygon[i], polygon[i + 1])
            polygon = []
    return vertices, triangles


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    text = open(sys.argv[1], encoding="utf-8").read()
    meshes = {}
    for match in re.finditer(r'\tGeometry: (\d+), "Geometry::", "Mesh"', text):
        # The connection names the geometry's model: left_quest2_mesh or right_quest2_mesh
        model = re.search(r";Geometry::, Model::(\w+)\s+C: \"OO\"," + match.group(1) + ",", text).group(1)
        meshes[model.split("_")[0]] = mesh(block(text, match.end()))
    with open(sys.argv[2], "wb") as out:
        out.write(b"ZDHM")
        for hand in ("left", "right"):
            vertices, triangles = meshes[hand]
            out.write(struct.pack("<II", len(vertices), len(triangles)))
            for vertex in vertices:
                out.write(struct.pack("<8f", *vertex))
            out.write(struct.pack("<%dI" % len(triangles), *triangles))
            extent = ["%.3f..%.3f" % (min(v[a] for v in vertices), max(v[a] for v in vertices)) for a in range(3)]
            print(hand, len(vertices), "vertices,", len(triangles) // 3, "triangles, x y z", *extent)


if __name__ == "__main__":
    main()
