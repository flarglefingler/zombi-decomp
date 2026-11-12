"""The FIRe global manager (.fir, tag FIR, version 8): the movies FIRe loads and its players, the
movie instances the gamecode addresses by index (docs/formats/fire.md, The manager). One in the
game, FireGlobalMng.fir (44D02AB8), a component of FireGlobalMng.obj in the kit world _kit_fixe.

  modifier header (18 bytes: C0DEC0DE, u16 4, u16 flags, u16 0, u32 class 0x38, u32 0)
  u8 1                         [I]
  u32 movie count              "numMovies"
  u32 0                        "num3DPlayerModels"
  u32 player count             "num2DPlayers"
  movies: u32 .feu key ("m_ref.m_key"), u32 flags ("m_initFlags": 0x20 a vertex cache size follows, 0x40
          the quad batch, 0x80 the anti-aliasing fringe), then a u32 when flags & 0x20 ("m_vertexCacheMinSize":
          8 for HUD_MENU, 256 for HUD_VIDEO)
  players: u32 name size, name (null-terminated), u32 0x137 ("m_flags": 1 screen space, 0x10 active, 0x100
           drawn, ...), u16 1 ("m_playerCount") and u16 0 ("m_modelID"), u32 .feu key ("m_ref.m_key"),
           u16 screen ("m_viewportIndex": 0 the TV, 2 the GamePad (the DRC movies), 1 one menu movie)
  u32 0

The layout and the field names are the exe's own: its serializer 0x62BCB0 reads numMovies,
num3DPlayerModels and num2DPlayers, each movie through 0x70CE90 and each player through 0x70CB20 (with
0x70CDC0 for the flags, count and model), which name them through zd_Stream_Serialize*; every byte of the
one file is accounted for, and its reference table lists the 19 keys at the offsets read here.

  python -m zombi.fir <file.fir | key --data DIR>
"""

import struct
import sys
from dataclasses import dataclass

from .resource import Resource


@dataclass
class Movie:
    key: int
    flags: int
    value: int = None


@dataclass
class Player:
    index: int
    name: str
    movie: int
    screen: int
    a: int
    b: int


def parse(data):
    res = Resource(data)
    if res.tag != "FIR":
        raise ValueError(f"not a FIRe manager: {res.tag!r}")
    d = res.data
    if d[:4] != b"\xde\xc0\xde\xc0":
        raise ValueError("no modifier header")
    p = 18
    one = d[p]
    nmovies, zero, nplayers = struct.unpack_from("<III", d, p + 1)
    p += 13
    movies = []
    for _ in range(nmovies):
        key, flags = struct.unpack_from("<II", d, p)
        p += 8
        m = Movie(key, flags)
        if flags & 0x20:
            m.value = struct.unpack_from("<I", d, p)[0]
            p += 4
        movies.append(m)
    players = []
    for i in range(nplayers):
        n = struct.unpack_from("<I", d, p)[0]
        name = d[p + 4:p + 4 + n].split(b"\0")[0].decode("latin1")
        p += 4 + n
        a, b, key, screen = struct.unpack_from("<IIIH", d, p)
        p += 14
        players.append(Player(i, name, key, screen, a, b))
    tail = d[p:]
    if tail != b"\0\0\0\0":
        raise ValueError(f"unexpected tail {tail.hex()}")
    return movies, players, res.refs


def main(argv):
    import argparse
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("file", help="a .fir, or with --data its key (hex; FireGlobalMng.fir is 44D02AB8)")
    ap.add_argument("--data", help="the game's Data directory: read the key, name the movies")
    a = ap.parse_args(argv)
    names = {}
    if a.data:
        from .bfz import BfzLibrary
        lib = BfzLibrary(a.data)
        movies, players, refs = parse(lib.read(int(a.file, 16)))
        for m in movies:
            hits = lib.locate(m.key)
            if hits:
                names[m.key] = hits[0][1].name
    else:
        movies, players, refs = parse(open(a.file, "rb").read())
    print(f"{len(movies)} movies, {len(players)} players, {len(refs)} references")
    for i, m in enumerate(movies):
        extra = f" value {m.value}" if m.value is not None else ""
        print(f"  movie {i}: {m.key:08X} {names.get(m.key, '')} flags {m.flags:#x}{extra}")
    for pl in players:
        print(f"  player {pl.index} {pl.name!r}: movie {pl.movie:08X} {names.get(pl.movie, '')} "
              f"screen {pl.screen} ({pl.a:#x}, {pl.b})")


if __name__ == "__main__":
    main(sys.argv[1:])
