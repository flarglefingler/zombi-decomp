#!/usr/bin/env python3
"""Compare two Wii U builds of the same binary (the release and the demo) without symbols.

The ZombiU demo's RPX / RPL have a stripped symbol table (40 symbols, against the release's 52,000), so
neither the function starts nor the Ghidra seeding of tools/ghidra/WiiuCreateFunctions.java is available
from the file.  This tool derives them and aligns the two builds' code:

  wiiu_diff.py starts  IN.rpx OUT.txt [TRUE.txt]
        Function starts found without symbols: `bl` targets, function pointers in .data / .rodata, a
        `lis` + `addi` pair forming a .text address, and `stwu r1` + `mflr r0` prologues.  OUT is the
        `ADDR SIZE TYPE` list of `wiiu_rpx_to_elf.py --funclist` (size = distance to the next start), so it
        feeds WiiuCreateFunctions.java.  With TRUE (a real `--funclist` of a build that has its symbols)
        the recall and precision are printed: on the release gamecode 0.665 and 0.998 (the rest are
        functions nothing in the file points at); WiiuServer.java's /mkfunc makes the missing ones on demand.

  wiiu_diff.py align  A.rpx B.rpx OUT.pkl
        The two .text sections with every address immediate masked (a `bl` / `b` target, the 16-bit part of
        a `lis` + D-form pair that forms an address), matched by unique 8-instruction anchors and a longest
        increasing subsequence, then grown into equal runs.  Prints how much matches and the biggest gaps
        (the regions that really differ); OUT.pkl keeps the runs.

  wiiu_diff.py map    OUT.pkl ADDR_IN_A [ADDR_IN_A ...]
        Translates addresses of A into B through the equal runs (`(differs)` when the address lies in a gap).

The results of the demo against the release are in docs/demo_debug.md.  Read-only on the inputs.
"""

import bisect
import os
import pickle
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import wiiu_rpx_to_elf as w  # noqa: E402

OPS = {14, 24, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55}
WRITES_RT = {14, 15, 32, 33, 34, 35, 40, 41, 42, 43, 46}
K = 8  # anchor length, in instructions


def load_text(path):
    _h, sections = w.read_rpx(path)
    text = next(s for s in sections if s.name == ".text")
    n = len(text.data) // 4
    return text.addr, struct.unpack(">%dI" % n, text.data[:n * 4]), sections


def derive_starts(path):
    base, words, sections = load_text(path)
    end = base + len(words) * 4
    starts, dptr, prol, lisp = set(), set(), set(), set()
    for i, ins in enumerate(words):
        if (ins >> 26) == 18 and (ins & 3) == 1:  # bl
            li = ins & 0x03FFFFFC
            if li & 0x02000000:
                li -= 0x04000000
            t = (base + i * 4 + li) & 0xFFFFFFFF
            if base <= t < end:
                starts.add(t)
        elif ins == 0x7C0802A6 and i:  # mflr r0 right after the stack frame is opened
            for k in range(1, 4):
                if i - k >= 0 and (words[i - k] >> 16) == 0x9421:
                    prol.add(base + (i - k) * 4)
                    break
        elif (ins >> 26) == 15 and ((ins >> 16) & 31) == 0:  # lis rD,hi ... addi rD,rD,lo
            rd, hi = (ins >> 21) & 31, ins & 0xFFFF
            for j in range(1, 8):
                if i + j >= len(words):
                    break
                n2 = words[i + j]
                if (n2 >> 26) == 14 and ((n2 >> 16) & 31) == rd:
                    lo = n2 & 0xFFFF
                    lo -= 0x10000 if lo & 0x8000 else 0
                    t = ((hi << 16) + lo) & 0xFFFFFFFF
                    if base <= t < end and t % 4 == 0:
                        lisp.add(t)
                    break
    for s in sections:
        if s.name in (".data", ".rodata") and s.data:
            n = len(s.data) // 4
            for x in struct.unpack(">%dI" % n, s.data[:n * 4]):
                if base <= x < end and x % 4 == 0:
                    dptr.add(x)
    return base, end, starts | prol | dptr | lisp, {"bl": starts, "prologue": prol, "data pointer": dptr, "lis+addi": lisp}


def cmd_starts(args):
    base, end, allst, parts = derive_starts(args[0])
    if len(args) > 2:
        true = {int(l.split()[0], 16) for l in open(args[2]) if l.split()[2] == "2"}
        for name, s in list(parts.items()) + [("all", allst)]:
            print("%-13s %6d  recall %.3f  precision %.3f" % (name, len(s), len(s & true) / len(true), len(s & true) / max(1, len(s))))
    lst = sorted(allst)
    with open(args[1], "w") as out:
        for i, a in enumerate(lst):
            out.write("%08X %d 2\n" % (a, (lst[i + 1] if i + 1 < len(lst) else end) - a))
    print(len(lst), "starts written")


def masked(path):
    base, words, _sections = load_text(path)
    out = [0] * len(words)
    pend = set()
    for i, ins in enumerate(words):
        op = ins >> 26
        m = ins
        if op == 18:
            m = ins & 0xFC000003
        elif op == 15 and ((ins >> 16) & 31) == 0:
            pend.add((ins >> 21) & 31)
            m = ins & 0xFFFF0000
        elif op in OPS and ((ins >> 16) & 31) in pend:
            ra = (ins >> 16) & 31
            m = ins & 0xFFFF0000
            if op in WRITES_RT and ((ins >> 21) & 31) == ra:
                pend.discard(ra)
        elif op in WRITES_RT:
            pend.discard((ins >> 21) & 31)
        out[i] = m
    return base, out


def cmd_align(args):
    fa, fm = masked(args[0])
    da, dm = masked(args[1])

    def grams(m):
        d = {}
        for i in range(len(m) - K):
            g = hash(tuple(m[i:i + K]))
            d[g] = -1 if g in d else i
        return d

    gf, gd = grams(fm), grams(dm)
    anchors = sorted((i, gd[g]) for g, i in gf.items() if i >= 0 and gd.get(g, -1) >= 0)
    tails, idxs, prev = [], [], [-1] * len(anchors)
    for k, (_i, j) in enumerate(anchors):
        p = bisect.bisect_left(tails, j)
        if p == len(tails):
            tails.append(j)
            idxs.append(k)
        else:
            tails[p] = j
            idxs[p] = k
        prev[k] = idxs[p - 1] if p else -1
    chain, k = [], idxs[-1]
    while k >= 0:
        chain.append(anchors[k])
        k = prev[k]
    chain.reverse()
    runs = []
    for i, j in chain:
        L = K
        while i > 0 and j > 0 and fm[i - 1] == dm[j - 1]:
            i, j, L = i - 1, j - 1, L + 1
        while i + L < len(fm) and j + L < len(dm) and fm[i + L] == dm[j + L]:
            L += 1
        if runs and i - j == runs[-1][0] - runs[-1][1] and i <= runs[-1][0] + runs[-1][2]:
            pi, pj, pL = runs[-1]
            runs[-1] = (pi, pj, max(pL, i + L - pi))
        else:
            runs.append((i, j, L))
    gaps, pi, pj = [], 0, 0
    for i, j, L in runs:
        if i > pi or j > pj:
            gaps.append((pi, pj, i - pi, j - pj))
        pi, pj = i + L, j + L
    print("equal runs %d, instructions matched %d of %d (A) / %d (B)" % (len(runs), sum(r[2] for r in runs), len(fm), len(dm)))
    print("gaps %d: A %d instructions, B %d instructions" % (len(gaps), sum(g[2] for g in gaps), sum(g[3] for g in gaps)))
    for i, j, a, b in sorted(gaps, key=lambda g: -(g[2] + g[3]))[:25]:
        print("  A %08X +%-6d  B %08X +%-6d" % (fa + i * 4, a, da + j * 4, b))
    pickle.dump({"fa": fa, "da": da, "runs": runs, "gaps": gaps}, open(args[2], "wb"))


def cmd_map(args):
    d = pickle.load(open(args[0], "rb"))
    runs = d["runs"]
    starts = [r[0] for r in runs]
    for x in args[1:]:
        a = int(x, 16)
        i = (a - d["fa"]) // 4
        k = bisect.bisect_right(starts, i) - 1
        if k >= 0 and i < runs[k][0] + runs[k][2]:
            print("%08X -> %08X" % (a, d["da"] + (runs[k][1] + i - runs[k][0]) * 4))
        else:
            print("%08X -> (differs)" % a)


def main():
    cmds = {"starts": cmd_starts, "align": cmd_align, "map": cmd_map}
    if len(sys.argv) < 3 or sys.argv[1] not in cmds:
        sys.exit(__doc__)
    cmds[sys.argv[1]](sys.argv[2:])


if __name__ == "__main__":
    main()
