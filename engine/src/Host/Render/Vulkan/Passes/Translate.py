"""Lower the renderer's restricted Objective-C message syntax to C++ at build time.

Keep the draw loops, constants and state selection in a single source. Only the
GPU calls change. Unknown methods fail C++ compilation. The generated include
tree also supplies the same Impl declaration to the plain C++ scene builders.
"""
import re
import sys
from pathlib import Path


def message(match):
    obj, method, args = match.groups()
    if method == 'copy':
        return obj
    if method in ('new', 'renderPassDescriptor', 'vertexDescriptor'):
        return obj + '{}'
    args = re.sub(r'\s+\w+:(?!:)', ', ', args or '')
    if obj.startswith('MTL'):
        return f'{obj}::{method}({args})'
    op = '.' if obj == 'constants' else '->'
    return f'{obj}{op}{method}({args})'


def translate(s):
    s = re.sub(r'^#import .*', '', s, flags=re.M)
    s = re.sub(r'__strong\b ?', '', s).replace('cube.textureType','cube->textureType')
    s = s.replace('#ifdef __OBJC__', '#if 1')
    s = s.replace('#include "Render/Metal/GpuProfiler.h"', '')
    s = re.sub(r'\[commandBuffer addCompletedHandler:\^\(id<MTLCommandBuffer>\) \{(.*?)\}\];',
               r'commandBuffer->addCompletedHandler([=]() {\1});', s, flags=re.S)
    s = re.sub(r'\(__bridge id<(\w+)>\)([\w.]+(?:\[\w+\][\w.]*)?)', r'id<\1>::borrow(\2)', s)
    s = re.sub(r'\(__bridge MTLRenderPassDescriptor\*\)([\w.]+(?:\[\w+\][\w.]*)?)',
               r'*static_cast<MTLRenderPassDescriptor*>(\1)', s)
    s = s.replace('(__bridge_retained void*)makeShadowMaps(slices)', 'owned(makeShadowMaps(slices))')
    s = re.sub(r'\(__bridge (?:const )?void\*\)(texture(?:Sampler)?\(texKey, assets\)|[\w.]+(?:\[\d+\]\.\w+)?)', r'\1.raw()', s)
    s = re.sub(r'(MTL\w+(?:Descriptor|Values))\*(?![>)])', r'\1', s)
    s = re.sub(r'auto\* (\w+) = (\w+\.colorAttachments)', r'auto& \1 = \2', s)
    s = s.replace('NSError* error = nil;', 'int error = 0;')
    s = s.replace('error.localizedDescription.UTF8String', '"pipeline creation failed"')
    s = s.replace('.name.UTF8String', '->name.c_str()')
    s = s.replace('    checkLayout();', '    device->openShaders(shaderDir);')
    s = s.replace('MTLRenderPassDescriptor const compose', 'MTLRenderPassDescriptor compose')
    s = re.sub(r'(frame|color)\s*\.framebufferOnly', 'false', s)
    s = re.sub(r'    if \(commandBuffer.error\).*', '', s)
    s = s.replace('frameOutput != output', 'frameOutput.colorAttachments[0].texture != output.colorAttachments[0].texture')
    s = s.replace('[device newDepthStencilStateWithDescriptor:depthDescriptor]', 'device->newDepthStencilStateWithDescriptor(depthDescriptor)')
    s = s.replace('stencilRT = makeTarget(kStencilFormat, w, h);', 'stencilRT = depthRT;')
    s = re.sub(r'\b\w+\.label = @.*?;', '', s)
    s = s.replace('@"','"').replace('@(', '(')
    s = re.sub(r'\.(contents|length)\b(?!\()', r'->\1', s)
    s = re.sub(r'\b(\w+RT|viewportTarget|eyeDepth|displayTarget|gammaTarget|padMap|mask|miniShadow|kept|raw|accum|stencil_|frame|color|texture|tvViewCopy|planes\[i\])\.(width|height|pixelFormat)', r'\1->\2', s)
    s = s.replace('image.mipmapLevelCount', 'image->mipmapLevelCount')
    # Receivers are identifiers, field expressions, or a call to shaderLibrary.
    pattern = r'\[([\w.>\-]+(?:\[\w+\])?(?:\([^\n]*?\))?)\s+([a-zA-Z]\w*)(?::((?:[^;\[\]]|\[[^\]]*\])*))?\](?=\s*[,;:?)])'
    s = re.sub(pattern, message, s)
    s = re.sub(r'profiler \? .*?\n\s*: ', '', s)
    s = re.sub(r'    if \(debug.profile[^)]*\) \{.*?\n    }', '', s, flags=re.S)
    s = re.sub(r'    if \(profiler\)\s*profiler->.*?;', '', s, flags=re.S)
    s = re.sub(r'^.*(?:profilerStore|GpuProfiler\*|cpuStart).*$','',s,flags=re.M)
    return '#include "Render/Vulkan/Passes/Commands.h"\n' + s


source, out = map(Path, sys.argv[1:3])
for name in sys.argv[3:]:
    s = (source / name).read_text()
    if name == 'Device.mm':
        start = s.index('    auto found = shaderLibraries')
        end = s.index('id<MTLFunction> Renderer::Impl::fn', start)
        s = s[:start] + '''    return device->library(file);
}

''' + s[end:]
    if name == 'Renderer.mm':
        s = s.replace('Renderer::~Renderer() = default;', 'Renderer::~Renderer() { finishOffscreenFrames(); EncoderState::of(nil); impl_.reset(); Vulkan::runtime().shutdown(); }')
        s = '#include "Render/Vulkan/Passes/Runtime.h"\n' + s
        start = s.index('    CGColorSpaceRef')
        end = s.index('Renderer::Renderer(', start)
        s = s[:start] + '''    return savePixels(path, pixels, width, height, rgba);
}

''' + s[end:]
    target = out / name.replace('.mm', '.cpp')
    result = translate(s)
    if not target.exists() or result != target.read_text():
        target.write_text(result)
