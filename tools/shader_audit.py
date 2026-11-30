"""The shader audit's tables (docs/after-finishing/shader-rewrite.md, "The audit of the libraries"; open trace OT-0156).

    python3 tools/shader_audit.py <depot dir> [--literals]

Reads the PC depot's `Cache/FxDescription_PC.fxd` (the exe's table of its 52 `.fx` files: each file's techniques, their
vertex and pixel functions and the file's own defines), `Cache/fxlist_PC.fxl` (the 1,838 compiled shaders: the file, the
technique and the define mask of each) and `Shaders/` (the `.fx` and `.fxh` sources and the defines of
`VS_defines.txt` / `PS_defines.txt`), and the engine's `engine/shaders/**/*.hlsl` and the `fn("library", "entry")` sites
of `engine/src`, and prints the tables:

  1. every technique of the exe's table: its functions, how many vertex and pixel shaders the cache holds for it and the
     engine entry that has one of its function's names (or none);
  2. the defines the cached variants of a technique set that the technique's source uses (`#if`, `#ifdef`, `defined`,
     the passes' `VS_BOOL` / `PS_BOOL` lists, in the file or what it includes) and that no engine `.hlsl` names: the
     differences to read the source for;
  3. with `--literals`: the numeric literals of a function's body (and of what it calls, in its file and the headers)
     that the engine's function with the same name does not have, and the other way round: a screen for a changed
     constant, noisy where the engine folds a literal (`/ 255` as 0.00392).

The depot is the player's own and is never committed; the output is what the document quotes. Needs numpy (the
cache reader, tools/zombi/shadercache.py).
"""
import collections
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from zombi import shadercache  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def parse_fxd(path):
    """The files of FxDescription_PC.fxd: name, techniques (name, vertex function, pixel function), defines."""
    data = open(path, 'rb').read()
    tokens = []
    i = 8
    while i + 4 <= len(data):
        length = struct.unpack_from('<I', data, i)[0]
        if 1 <= length <= 80 and i + 4 + length <= len(data):
            text = data[i + 4:i + 4 + length]
            if all(32 <= c < 127 for c in text):
                tokens.append((i, text.decode()))
                i += 4 + length
                continue
        i += 1
    files = []
    k = 0
    while k < len(tokens):
        offset, text = tokens[k]
        if text.lower().endswith(('.fx', '.fxh')):
            count = data[offset + 4 + len(text) + 4 + 3]  # the file's technique count
            entry = {'file': text, 'techs': [], 'defines': []}
            k += 1
            for _ in range(count):
                entry['techs'].append(tuple(t for _, t in tokens[k:k + 3]))
                k += 3
            while k < len(tokens) and not tokens[k][1].lower().endswith(('.fx', '.fxh')):
                entry['defines'].append(tokens[k][1])
                k += 1
            files.append(entry)
        else:
            k += 1
    return files


def common_bits(path):
    bits = {}
    for line in open(path):
        match = re.match(r'\s*([A-Z0-9_]+)\s+0x([0-9A-Fa-f]+);', line)
        if match:
            bits[match.group(1)] = int(match.group(2), 16).bit_length() - 1
    return bits


def read_tree(root, extensions):
    tree = {}
    for directory, _, names in os.walk(root):
        for name in names:
            if name.endswith(extensions):
                path = os.path.join(directory, name)
                tree[os.path.relpath(path, root).replace('\\', '/')] = open(path, errors='replace').read()
    return tree


def engine_entries():
    entries = collections.defaultdict(set)
    for directory, _, names in os.walk(os.path.join(ROOT, 'engine/src')):
        for name in names:
            if name.endswith(('.mm', '.cpp', '.h')):
                text = open(os.path.join(directory, name), errors='replace').read()
                for match in re.finditer(r'fn\("([A-Za-z0-9_/]*)",\s*"([A-Za-z0-9_]*)"', text):
                    entries[match.group(1)].add(match.group(2))
    return entries


def includes(text, tree, seen):
    for match in re.finditer(r'#include\s+"([^"]+)"', text):
        base = os.path.basename(match.group(1)).lower()
        for key in tree:
            if os.path.basename(key).lower() == base and key not in seen:
                seen.add(key)
                includes(tree[key], tree, seen)


def strip_comments(text):
    text = re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)
    return re.sub(r'//[^\n]*', ' ', text)


def function_bodies(text):
    found = {}
    pattern = re.compile(r'(?:^|\n)\s*(?:inline\s+|static\s+)?[A-Za-z_][A-Za-z0-9_<>]*\s+([A-Za-z_][A-Za-z0-9_]*)\s*'
                         r'\(([^;{)]*)\)\s*(?::\s*[A-Za-z0-9_]+\s*)?\{')
    for match in pattern.finditer(text):
        depth = 1
        i = match.end()
        while i < len(text) and depth:
            depth += {'{': 1, '}': -1}.get(text[i], 0)
            i += 1
        found.setdefault(match.group(1), []).append(text[match.end():i])
    return found


NUMBER = re.compile(r'(?<![A-Za-z0-9_.])(0x[0-9A-Fa-f]+|\d+\.\d*(?:[eE][-+]?\d+)?f?|\.\d+(?:[eE][-+]?\d+)?f?|\d+[eE][-+]?\d+f?|\d+)(?![A-Za-z0-9_])')
CALL = re.compile(r'\b([A-Za-z_][A-Za-z0-9_]*)\s*\(')


def literals(name, bodies, seen=None, depth=0):
    seen = seen if seen is not None else set()
    if name in seen or name not in bodies or depth > 8:
        return set()
    seen.add(name)
    body = bodies[name]
    found = set()
    for match in NUMBER.finditer(body):
        token = match.group(1).rstrip('f')
        try:
            found.add(round(float(int(token, 16)) if token.startswith('0x') else float(token), 6))
        except ValueError:
            pass
    for call in CALL.finditer(body):
        found |= literals(call.group(1), bodies, seen, depth + 1)
    return found


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 1

    depot = sys.argv[1]
    with_literals = '--literals' in sys.argv
    files = parse_fxd(os.path.join(depot, 'Cache/FxDescription_PC.fxd'))
    cache = shadercache.load(os.path.join(depot, 'Cache/fxlist_PC.fxl'))
    vs_bits = common_bits(os.path.join(depot, 'Shaders/VS_defines.txt'))
    ps_bits = common_bits(os.path.join(depot, 'Shaders/PS_defines.txt'))
    sources = read_tree(os.path.join(depot, 'Shaders'), ('.fx', '.fxh'))
    shaders = read_tree(os.path.join(ROOT, 'engine/shaders'), ('.hlsl', '.hlsli'))
    engine_text = '\n'.join(shaders.values())
    entries = engine_entries()

    per_technique = collections.defaultdict(lambda: {'vs': [], 'ps': []})
    for entry in cache:
        per_technique[(entry.file, entry.technique)]['ps' if entry.is_pixel else 'vs'].append(entry)

    print('# 1. The exe\'s techniques and the engine\'s entries\n')
    print('| exe file | technique | vertex function | pixel function | cached VS | cached PS | engine entry |')
    print('|---|---|---|---|---|---|---|')
    rows = []
    matched = collections.Counter()
    for index, entry in enumerate(files):
        library = entry['file'].replace('\\', '/')[:-3].lower()
        libraries = [name for name in entries if name.lower() == library]
        for tech_index, (tech, vs, ps) in enumerate(entry['techs']):
            held = per_technique.get((index, tech_index), {'vs': [], 'ps': []})
            have = sorted(f'{lib}:{name}' for lib in libraries for name in entries[lib]
                          if name.lower() in (vs.lower(), ps.lower()))
            rows.append((index, entry, tech_index, tech, vs, ps, held, have))
            cached = len(held['vs']) + len(held['ps'])
            matched['techniques'] += 1
            matched['cached'] += cached
            if have:
                matched['matched techniques'] += 1
                matched['matched cached'] += cached
            print('| %s | %s | %s | %s | %d | %d | %s |' % (entry['file'], tech, vs, ps, len(held['vs']),
                                                            len(held['ps']), ', '.join(have) or '-'))
    print('\n%s\n' % dict(matched))

    print('# 1b. By file\n')
    print('| exe file | techniques with an engine entry | cached shaders of those | cached shaders in all |')
    print('|---|---|---|---|')
    by_file = collections.OrderedDict()
    for index, entry, tech_index, tech, vs, ps, held, have in rows:
        total = by_file.setdefault(entry['file'], [0, 0, 0, 0])
        cached = len(held['vs']) + len(held['ps'])
        total[1] += 1
        total[3] += cached
        if have:
            total[0] += 1
            total[2] += cached
    for name, (techs, count, cached_matched, cached_all) in by_file.items():
        print('| %s | %d of %d | %d | %d |' % (name, techs, count, cached_matched, cached_all))
    print()

    print('# 2. Defines the cache sets, the source uses and no engine shader names\n')
    print('| exe file | technique | engine entry | define | cached shaders with it |')
    print('|---|---|---|---|---|')
    for index, entry, tech_index, tech, vs, ps, held, have in rows:
        if not have:
            continue
        names = sorted(entry['defines'])
        used = collections.Counter()
        for kind, table in (('vs', vs_bits), ('ps', ps_bits)):
            for shader in held[kind]:
                for bit in range(64):
                    if shader.mask >> bit & 1:
                        if bit < len(names) and not (bit in table.values() and bit > 20):
                            used[names[bit]] += 1
                        else:
                            used[next((k for k, v in table.items() if v == bit), 'bit%d' % bit)] += 1

        key = entry['file'].replace('\\', '/').lower()
        seen = {key}
        includes(sources.get(key, ''), sources, seen)
        text = '\n'.join(sources[k] for k in seen if k in sources)
        for define, count in sorted(used.items()):
            if re.search(r'\b' + re.escape(define) + r'\b', text) and define not in engine_text:
                print('| %s | %s | %s | %s | %d |' % (entry['file'], tech, have[0], define, count))

    if with_literals:
        print('\n# 3. Literals only one side has\n')
        print('| engine entry | exe function | only in the .fx | only in the .hlsl |')
        print('|---|---|---|---|')
        fx_bodies = {}
        for path, text in sources.items():
            for name, bodies in function_bodies(strip_comments(text)).items():
                fx_bodies.setdefault(path.lower(), {})[name] = bodies[0]
        hl_bodies = {}
        for path, text in shaders.items():
            for name, bodies in function_bodies(strip_comments(text)).items():
                hl_bodies.setdefault(path, {})[name] = bodies[0]
        trivial = {0.0, 1.0, 2.0, 3.0, 4.0, 0.5}
        for index, entry, tech_index, tech, vs, ps, held, have in rows:
            for pair in have:
                library, name = pair.split(':')
                function = vs if name.lower() == vs.lower() else ps
                fx_file = entry['file'].replace('\\', '/').lower()
                scope_fx = {}
                for path, bodies in fx_bodies.items():
                    if path == fx_file or path.endswith('.fxh'):
                        scope_fx.update(bodies)
                for path, bodies in fx_bodies.items():
                    if path == fx_file:
                        scope_fx.update(bodies)
                scope_hl = {}
                for path, bodies in hl_bodies.items():
                    if path.lower().startswith(library.lower()) or path.endswith('.hlsli'):
                        scope_hl.update(bodies)
                for path, bodies in hl_bodies.items():
                    if path.lower().startswith(library.lower()):
                        scope_hl.update(bodies)
                if function not in scope_fx or name not in scope_hl:
                    continue
                a = literals(function, scope_fx) - trivial
                b = literals(name, scope_hl) - trivial
                if a - b or b - a:
                    print('| %s | %s | %s | %s |' % (pair, function, sorted(a - b)[:12], sorted(b - a)[:12]))
    return 0


if __name__ == '__main__':
    sys.exit(main())
