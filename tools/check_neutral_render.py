#!/usr/bin/env python3
"""The boundary check of the renderer's backend-neutral files (docs/after-finishing/vulkan-backend.md, step V2).

The plain C++ files under engine/src/Host/Render (Scene, Lights, Shadows, Resources, Particles, ViewSettings, ...) read
Renderer::Impl (Render/Metal/RendererImpl.h) through Render/MetalForPlainCpp.h, where a Metal object is a GpuRef instead
of an `id`. That is safe for members and structs (same size, same reference counting) and for functions that take an
`id` (their mangled name differs, so a call fails to link). It is NOT safe for a function that RETURNS a bare `id`: the
Objective-C++ file returns it in a register, the plain C++ file expects the address of the result, and nothing says so.
So a plain C++ file must never call one:

    tools/check_neutral_render.py            exit 1 and a list when a plain C++ file calls a member that returns an `id`
                                             (it takes the object as a borrowed `void*` from the Metal half instead:
                                             GpuRef<T>::borrow), or includes <Metal/Metal.h>, or sends a message

The list of such functions is read from RendererImpl.h and the headers it includes (a declaration whose return type
names `id<` or an MTL type that is not a plain enum), so a new one is covered the day it is declared.
"""
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
RENDER = os.path.join(ROOT, 'engine', 'src', 'Host', 'Render')

RX_DECL = re.compile(r'^\s*(?:static\s+)?(?:const\s+)?id<\w+>\s+(\w+)\s*\(', re.M)
RX_INCLUDE_IMPL = re.compile(r'#include\s+"Render/Metal/RendererImpl.h"')
RX_MESSAGE = re.compile(r'\[[A-Za-z_][\w.]*\s+[A-Za-z_]\w*(?::|\])')
RX_METAL_IMPORT = re.compile(r'#\s*(import|include)\s*<(Metal|QuartzCore|Foundation)/')


def returning_ids():
    names = set()
    for root, _, files in os.walk(RENDER):
        for name in files:
            if name.endswith('.h'):
                text = open(os.path.join(root, name), encoding='utf-8', errors='replace').read()
                names |= set(RX_DECL.findall(text))
    return names


def neutral_files():
    for root, _, files in os.walk(RENDER):
        if '/Metal' in root or '/Vulkan' in root:
            continue
        for name in files:
            if name.endswith('.cpp'):
                path = os.path.join(root, name)
                if RX_INCLUDE_IMPL.search(open(path, encoding='utf-8', errors='replace').read()):
                    yield path


def strip_comments(text):
    text = re.sub(r'/\*.*?\*/', lambda m: '\n' * m.group(0).count('\n'), text, flags=re.S)
    return re.sub(r'//[^\n]*', '', text)


def main():
    names = returning_ids()
    bad = []
    for path in sorted(neutral_files()):
        text = strip_comments(open(path, encoding='utf-8', errors='replace').read())
        for number, line in enumerate(text.split('\n'), 1):
            for name in names:
                if re.search(r'(?<![\w:.>])' + re.escape(name) + r'\s*\(', line) and not re.search(
                        r'\b(?:void|bool|u32|u64|int|f32)\s+(?:\w+::)*' + re.escape(name) + r'\s*\(', line):
                    bad.append((path, number, f'calls {name}(), which returns an id', line.strip()))
            if RX_METAL_IMPORT.search(line):
                bad.append((path, number, 'includes a Metal or Cocoa header', line.strip()))
            if RX_MESSAGE.search(line):
                bad.append((path, number, 'sends an Objective-C message', line.strip()))
    for path, number, why, line in bad:
        print(f'{os.path.relpath(path, ROOT)}:{number}: {why}: {line}')

    print(f'neutral render files: {len(list(neutral_files()))}, functions that return an id: {len(names)}, '
          f'violations: {len(bad)}')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
