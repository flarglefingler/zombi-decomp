#!/usr/bin/env python3
"""The docs audit's numbers (docs/after-finishing/docs-cleanup.md): sizes, stale status wording, open roadmap rows,
docs that no index links to, dated mentions.

    tools/doc_audit.py                 the numbers of the working tree
    tools/doc_audit.py --root DIR      the numbers of another copy (for example `git archive HEAD docs | tar -x -C DIR`)

It only reads. The phrases it counts are the ones a status line goes stale with ("not started", "not built",
"planned", "not yet", "will be"); a count is a place to look, not a finding: most of those phrases are true
statements about code that is not mirrored. The wording of the specific facts the cleanup fixed (the module count,
wave 8's status) is counted separately so a later pass sees them come back.
"""
import argparse
import glob
import os
import re

INDEXES = ['README.md', 'docs/README.md', 'docs/architecture.md', 'docs/roadmap.md', 'docs/after-finishing/README.md']
PHRASES = {
    'not started': r'not started',
    'not built': r'not built',
    'planned': r'\bplanned\b',
    'not yet': r'\bnot yet\b',
    'will be': r'\bwill be\b',
}
FACTS = {
    'says 39 LyN modules': r'\b39 (?:modules|module folders)',
    'says wave 8 steps are not started': r'shader cache \(8d\) are not started|so 8d can start; it is not started',
}


def read(path):
    with open(path, encoding='utf8') as f:
        return f.read()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--root', default='.', help='the repository (or a copy of its docs) to read; default: here')
    args = ap.parse_args()
    os.chdir(args.root)
    docs = glob.glob('docs/**/*.md', recursive=True) + [d for d in ('README.md', 'AGENTS.md', 'CLAUDE.md') if os.path.exists(d)]
    text = {d: read(d) for d in docs}
    lines = {d: len(t.split('\n')) for d, t in text.items()}
    print(f'docs {len(docs)}, lines {sum(lines.values())}')
    print('largest:', ', '.join(f'{d} {n}' for d, n in sorted(lines.items(), key=lambda x: -x[1])[:5]))
    print('over 1500 lines: %d, over 1000: %d, over 500: %d' % tuple(sum(1 for n in lines.values() if n > k) for k in (1500, 1000, 500)))
    for name, pat in PHRASES.items():
        print(f'"{name}": {sum(len(re.findall(pat, t, re.I)) for t in text.values())}')
    for name, pat in FACTS.items():
        print(f'{name}: {sum(len(re.findall(pat, t)) for t in text.values())}')
    if 'docs/roadmap.md' in text:
        r = text['docs/roadmap.md']
        print('roadmap rows: open %d, done %d, tagged waiting on retail check %d' % (
            len(re.findall(r'^- \[ \]', r, re.M)), len(re.findall(r'^- \[x\]', r, re.M)), r.count('Waiting on retail check')))
    inbound = {d: set() for d in docs}
    for d, t in text.items():
        for m in re.finditer(r'\]\(([^)#\s]+)', t):
            if m.group(1).startswith('http'):
                continue
            target = os.path.normpath(os.path.join(os.path.dirname(d), m.group(1)))
            if target in inbound and target != d:
                inbound[target].add(d)
    orphans = [d for d in docs if d.startswith('docs/') and d not in INDEXES and not any(i in inbound[d] for i in INDEXES)]
    print(f'docs linked from no index ({len(orphans)}; the sub-indexes\' children count here):')
    for d in sorted(orphans):
        print('   ', d, 'linked from', ', '.join(sorted(inbound[d])[:2]) or 'nothing')
    dates = [m.group(1) for t in text.values() for m in re.finditer(r'\b(2026-\d\d-\d\d)\b', t)]
    print(f'dated mentions {len(dates)}, before 2026-11-20: {sum(1 for x in dates if x < "2026-11-20")}')


if __name__ == '__main__':
    main()
