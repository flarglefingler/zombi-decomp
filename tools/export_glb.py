"""Export the meshes of one or more worlds as a binary glTF (.glb), with diffuse textures.

Every object's visual component (role 3, .vii) is followed to its mesh (.geo, or the
first level of a .lod) and placed with the object's decoded transform. Each mesh element
gets the .mta its material ID picks from the mesh's .mat list, and that material's
diffuse texture (slot 0, samp_DiffuseMap) is embedded, downscaled to MAX_TEXTURE px.
Opens in Blender (File > Import > glTF), or in any glTF viewer.

Materials whose class isn't decoded yet (everything except BasicRabbids/SplashRabbids)
come out untextured gray.

Usage:
  python tools/export_glb.py <depot_dir> <out.glb> <world key hex> [<world key hex> ...]

Output contains game data; keep it under out/ (git ignores it).
"""

import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))

import io  # noqa: E402

from zombi import geo, material, obj, texture  # noqa: E402
from zombi.bfz import BfzLibrary  # noqa: E402
from zombi.resource import Resource  # noqa: E402

ROLE_VISUAL = 3
MAX_TEXTURE = 512
Z_UP_TO_Y_UP = [1, 0, 0, 0, 0, 0, -1, 0, 0, 1, 0, 0, 0, 0, 0, 1]  # column-major, -90 deg about X


class Library:
    def __init__(self, depot):
        self.lib = BfzLibrary(Path(depot) / "Data")

    def entry(self, key):
        hits = self.lib.locate(key)
        return hits[0] if hits else (None, None)

    def read(self, key):
        archive, entry = self.entry(key)
        return (archive.read(entry), entry.name) if entry else (None, None)


def mesh_key_for_object(lib, o):
    """Object -> visual instance (.vii) -> mesh key, following .lod to its first level."""
    visual = next((r for r in o.refs if r.role == ROLE_VISUAL), None)
    if not visual:
        return None
    data, _ = lib.read(visual.key)
    if data is None:
        return None
    for ref in Resource(data).refs:
        _, entry = lib.entry(ref.key)
        if entry is None:
            continue
        if entry.name.lower().endswith(".geo"):
            return ref.key
        if entry.name.lower().endswith(".lod"):
            lod, _ = lib.read(ref.key)
            for lod_ref in Resource(lod).refs:
                _, lod_entry = lib.entry(lod_ref.key)
                if lod_entry and lod_entry.name.lower().endswith(".geo"):
                    return lod_ref.key
    return None


def unweld(mesh):
    """Per-attribute indices -> one vertex per unique (point, uv, normal), per element.
    Returns (material id, positions, normals, uvs, indices) per element."""
    primitives = []
    for element in mesh.elements:
        remap = {}
        positions, normals, uvs, indices = [], [], [], []
        for tri in element.triangles:
            for corner in range(3):
                p = tri[0][corner]
                t = tri[1][corner] if mesh.uv1 else 0
                n = tri[2][corner] if mesh.normals else 0
                key = (p, t, n)
                index = remap.get(key)
                if index is None:
                    index = remap[key] = len(positions)
                    positions.append(mesh.points[p])
                    normals.append(mesh.normals[n] if mesh.normals else (0.0, 0.0, 1.0))
                    uvs.append(mesh.uv1[t] if mesh.uv1 else (0.0, 0.0))
                indices.append(index)
        if indices:
            primitives.append((element.index, positions, normals, uvs, indices))
    return primitives


class GlbWriter:
    def __init__(self):
        self.bin = bytearray()
        self.gltf = {"asset": {"version": "2.0", "generator": "zombi-decomp export_glb.py"},
                     "scene": 0, "scenes": [{"nodes": [0]}],
                     "nodes": [{"name": "world (Z-up to Y-up)", "matrix": Z_UP_TO_Y_UP, "children": []}],
                     "meshes": [], "accessors": [], "bufferViews": [], "buffers": [],
                     "materials": [{"name": "untextured", "doubleSided": True,
                                    "pbrMetallicRoughness": {"baseColorFactor": [0.72, 0.7, 0.66, 1],
                                                             "metallicFactor": 0, "roughnessFactor": 1}}],
                     "samplers": [{"wrapS": 10497, "wrapT": 10497}],
                     "images": [], "textures": []}

    def _view(self, payload, target=None):
        while len(self.bin) % 4:
            self.bin.append(0)
        view = {"buffer": 0, "byteOffset": len(self.bin), "byteLength": len(payload)}
        if target:
            view["target"] = target
        self.gltf["bufferViews"].append(view)
        self.bin += payload
        return len(self.gltf["bufferViews"]) - 1

    def _accessor(self, values, fmt, gltf_type, component, target, minmax=False):
        flat = [c for v in values for c in (v if isinstance(v, tuple) else (v,))]
        view = self._view(struct.pack(f"<{len(flat)}{fmt}", *flat), target)
        acc = {"bufferView": view, "componentType": component, "count": len(values), "type": gltf_type}
        if minmax:
            acc["min"] = [min(v[i] for v in values) for i in range(3)]
            acc["max"] = [max(v[i] for v in values) for i in range(3)]
        self.gltf["accessors"].append(acc)
        return len(self.gltf["accessors"]) - 1

    def add_material(self, name, image_bytes, mime, alpha_mode):
        view = self._view(image_bytes)
        self.gltf["images"].append({"bufferView": view, "mimeType": mime, "name": name})
        self.gltf["textures"].append({"source": len(self.gltf["images"]) - 1, "sampler": 0})
        mat = {"name": name, "doubleSided": True, "alphaMode": alpha_mode,
               "pbrMetallicRoughness": {"baseColorTexture": {"index": len(self.gltf["textures"]) - 1},
                                        "metallicFactor": 0, "roughnessFactor": 1}}
        if alpha_mode == "MASK":
            mat["alphaCutoff"] = 0.5  # the real threshold (f4_AlphaThreshold) isn't decoded yet
        self.gltf["materials"].append(mat)
        return len(self.gltf["materials"]) - 1

    def add_mesh(self, name, primitives, material_for):
        prims = []
        for material_id, positions, normals, uvs, indices in primitives:
            prims.append({
                "material": material_for(material_id),
                "attributes": {
                    "POSITION": self._accessor(positions, "f", "VEC3", 5126, 34962, minmax=True),
                    "NORMAL": self._accessor(normals, "f", "VEC3", 5126, 34962),
                    "TEXCOORD_0": self._accessor(uvs, "f", "VEC2", 5126, 34962),
                },
                "indices": self._accessor(indices, "I", "SCALAR", 5125, 34963),
            })
        self.gltf["meshes"].append({"name": name, "primitives": prims})
        return len(self.gltf["meshes"]) - 1

    def add_instance(self, name, mesh_index, matrix):
        self.gltf["nodes"].append({"name": name, "mesh": mesh_index, "matrix": matrix})
        self.gltf["nodes"][0]["children"].append(len(self.gltf["nodes"]) - 1)

    def save(self, path):
        self.gltf["buffers"] = [{"byteLength": len(self.bin)}]
        js = json.dumps(self.gltf, separators=(",", ":")).encode()
        js += b" " * (-len(js) % 4)
        binary = bytes(self.bin) + b"\0" * (-len(self.bin) % 4)
        total = 12 + 8 + len(js) + 8 + len(binary)
        with open(path, "wb") as f:
            f.write(struct.pack("<III", 0x46546C67, 2, total))
            f.write(struct.pack("<II", len(js), 0x4E4F534A) + js)
            f.write(struct.pack("<II", len(binary), 0x004E4942) + binary)


class Materials:
    """.mta key -> glTF material index, decoding each diffuse texture once."""

    def __init__(self, lib, writer):
        self.lib, self.writer = lib, writer
        self.by_mta = {}
        self.stats = {"textured": 0, "untextured": 0}

    def for_mesh(self, mesh_data):
        """Returns material_for(material id) for one mesh."""
        mta_keys = []
        for ref in Resource(mesh_data).refs:
            data, name = self.lib.read(ref.key)
            if name and name.lower().endswith(".mat"):
                mta_keys = material.parse_mat(data)
                break
        return lambda mid: self.material(mta_keys[mid]) if mid < len(mta_keys) else 0

    def material(self, mta_key):
        if mta_key not in self.by_mta:
            self.by_mta[mta_key] = self._build(mta_key)
            self.stats["textured" if self.by_mta[mta_key] else "untextured"] += 1
        return self.by_mta[mta_key]

    def _build(self, mta_key):
        mta_data, mta_name = self.lib.read(mta_key)
        if mta_data is None:
            return 0
        tex_key, alpha_mode = material.diffuse_texture_key(mta_data)
        tex_data, _ = self.lib.read(tex_key) if tex_key else (None, None)
        tdt_key = texture.tex_tdt_key(tex_data, self.lib.lib) if tex_data else None
        tdt_data, tdt_name = self.lib.read(tdt_key) if tdt_key else (None, None)
        if tdt_data is None:
            return 0
        try:
            tdt = texture.parse_tdt(tdt_data)
            img = texture.to_image(tdt, MAX_TEXTURE)
        except Exception:
            return 0
        buf = io.BytesIO()
        if alpha_mode != "OPAQUE":
            img.save(buf, "PNG", optimize=True)
            mime = "image/png"
        else:
            img.convert("RGB").save(buf, "JPEG", quality=85)
            mime = "image/jpeg"
        self.stats[alpha_mode] = self.stats.get(alpha_mode, 0) + 1
        return self.writer.add_material(mta_name, buf.getvalue(), mime, alpha_mode)


def object_matrix(o):
    """Transform rows are the local axes (row-vector convention), so they become glTF columns."""
    t = o.transform.transform
    x, y, z = o.transform.translation
    return [t[0], t[1], t[2], 0.0, t[4], t[5], t[6], 0.0, t[8], t[9], t[10], 0.0, x, y, z, 1.0]


def main():
    depot, out, world_keys = sys.argv[1], Path(sys.argv[2]), [int(k, 16) for k in sys.argv[3:]]
    lib = Library(depot)
    writer = GlbWriter()
    materials = Materials(lib, writer)
    mesh_index = {}
    stats = {"objects": 0, "instances": 0, "no_visual": 0, "triangles": 0}

    for world_key in world_keys:
        data, name = lib.read(world_key)
        for ref in Resource(data).refs:
            obj_data, obj_name = lib.read(ref.key)
            if not obj_name or not obj_name.lower().endswith(".obj"):
                continue
            stats["objects"] += 1
            o = obj.parse(obj_data)
            key = mesh_key_for_object(lib, o)
            if key is None:
                stats["no_visual"] += 1
                continue
            if key not in mesh_index:
                mesh_data, mesh_name = lib.read(key)
                mesh = geo.parse(mesh_data)
                prims = unweld(mesh)
                stats["triangles"] += sum(len(p[4]) // 3 for p in prims)
                mesh_index[key] = writer.add_mesh(mesh_name, prims, materials.for_mesh(mesh_data))
            writer.add_instance(obj_name, mesh_index[key], object_matrix(o))
            stats["instances"] += 1
        print(f"{name}: done")

    out.parent.mkdir(parents=True, exist_ok=True)
    writer.save(out)
    print(f"{stats['objects']} objects, {stats['instances']} mesh instances, {len(mesh_index)} unique meshes, "
          f"{stats['triangles']} unique triangles, {stats['no_visual']} without a mesh, "
          f"materials {materials.stats} -> {out} "
          f"({out.stat().st_size / 1e6:.1f} MB)")


if __name__ == "__main__":
    main()
