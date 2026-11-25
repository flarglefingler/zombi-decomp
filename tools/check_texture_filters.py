#!/usr/bin/env python3
"""The textures' sampler filters (docs/formats/material.md, The filter bits; deviations.md T310).

The exe builds each texture's sampler state at load: `0x54D430` hands the `.tex`'s filter byte (the first byte after
the flags, `+0xC` of the texture) and its address bytes to `0x54D970`, which makes a filter code of them, and
`0x5BDA90` / `0x5A2320` give Direct3D 9 the code as the mag, min and mip filters. This reads every shipped `.tex`
(versions 16 and up) and counts the codes, so the table the engine's `textureSampler` follows
(`Host/Render/Metal/Resources.mm`: `samplerFilterCode`) is pinned to the data: code 4 (bilinear, the nearest mip, no
anisotropy) is the engine's default sampler and every other code, and every texture whose address modes aren't wrap,
has its own state. The census is of the Data folder (ZD_DATA); nothing of it is kept.
"""

import collections

from check_saves import DATA
from zombi.bfz import BfzLibrary
from zombi.resource import Resource

# 0x54D970: the filter code of the .tex's byte (+0xC); a file texture's +0x4A is not 1, so bit 0 alone is code 4
CODE_OF_BITS = {0: 1, 1: 4, 2: 1, 3: 6, 4: 1, 5: 5, 6: 1, 7: 7}

# 0x5BDA90 (mag, min, mip: D3DTEXF 0 none, 1 point, 2 linear, 3 anisotropic)
D3D_OF_CODE = {1: (1, 1, 1), 3: (2, 2, 0), 4: (2, 2, 1), 5: (2, 3, 1), 6: (2, 2, 2), 7: (2, 3, 2)}
NAMES = {1: "point", 4: "bilinear, nearest mip", 5: "anisotropic, nearest mip", 6: "trilinear",
         7: "anisotropic, trilinear"}


def main():
    library = BfzLibrary(str(DATA))
    seen = set()
    bits = collections.Counter()
    cube = 0
    for archive in library.archives:
        for entry in archive.entries:
            if entry.key in seen or not entry.name.lower().endswith(".tex"):
                continue
            seen.add(entry.key)
            resource = Resource(archive.read(entry))
            if resource.tag != "TEX_" or resource.version < 16:
                continue
            data = resource.data
            bits[data[4]] += 1
            cube += data[5] == 3

    total = sum(bits.values())
    codes = collections.Counter()
    for byte, count in bits.items():
        codes[CODE_OF_BITS[byte & 7]] += count

    print(f"{total} textures of version 16 and up, {cube} cube maps")
    for byte, count in sorted(bits.items()):
        print(f"  filter byte {byte}: {count} textures, code {CODE_OF_BITS[byte & 7]}")

    for code, count in sorted(codes.items()):
        mag, minimum, mip = D3D_OF_CODE[code]
        print(f"  code {code} ({NAMES[code]}): {count} textures, D3D mag {mag} min {minimum} mip {mip}")

    default = codes[4]
    print(f"the default sampler (code 4) serves {default} of {total} textures; {total - default} have their own filter")
    assert default > total * 0.98, "code 4 should be the filter of nearly every texture"


if __name__ == "__main__":
    main()
