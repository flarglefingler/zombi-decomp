// A full-screen pass through Metal, the spike's reference (MetalReference.h).
#include "Tools/VulkanSpike/MetalReference.h"

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

namespace Host::Render::Vulkan::Spike {

namespace {

id<MTLFunction> function(id<MTLDevice> device, const std::filesystem::path& library, const std::string& name,
                         std::string& error) {
    NSError* failure = nil;
    id<MTLLibrary> lib =
        [device newLibraryWithURL:[NSURL fileURLWithPath:[NSString stringWithUTF8String:library.c_str()]]
                            error:&failure];
    if (!lib) {
        error = "cannot load " + library.string();
        return nil;
    }
    id<MTLFunction> fn = [lib newFunctionWithName:[NSString stringWithUTF8String:name.c_str()]];
    if (!fn) error = library.string() + " has no function " + name;
    return fn;
}

}  // namespace

bool renderMetalReference(const ReferencePass& pass, std::vector<u8>& pixels, std::string& error) {
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) {
            error = "no Metal device";
            return false;
        }
        id<MTLFunction> vertex = function(device, pass.vertexLibrary, pass.vertexFunction, error);
        id<MTLFunction> fragment = function(device, pass.fragmentLibrary, pass.fragmentFunction, error);
        if (!vertex || !fragment) return false;

        MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
        descriptor.vertexFunction = vertex;
        descriptor.fragmentFunction = fragment;
        const MTLPixelFormat targetFormat = pass.fetchesTarget ? MTLPixelFormatRGBA16Float : MTLPixelFormatBGRA8Unorm;
        const u32 targetPixelBytes = pass.fetchesTarget ? 8 : 4;
        descriptor.colorAttachments[0].pixelFormat = targetFormat;
        NSError* failure = nil;
        id<MTLRenderPipelineState> pipeline = [device newRenderPipelineStateWithDescriptor:descriptor error:&failure];
        if (!pipeline) {
            error = std::string("Metal pipeline: ") + [[failure localizedDescription] UTF8String];
            return false;
        }

        MTLTextureDescriptor* sourceDescriptor =
            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                               width:pass.sourceWidth
                                                              height:pass.sourceHeight
                                                           mipmapped:NO];
        id<MTLTexture> source = [device newTextureWithDescriptor:sourceDescriptor];
        [source replaceRegion:MTLRegionMake2D(0, 0, pass.sourceWidth, pass.sourceHeight)
                  mipmapLevel:0
                    withBytes:pass.sourceRgba
                  bytesPerRow:pass.sourceWidth * 4];

        MTLTextureDescriptor* targetDescriptor =
            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:targetFormat
                                                               width:pass.targetWidth
                                                              height:pass.targetHeight
                                                           mipmapped:NO];
        targetDescriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        targetDescriptor.storageMode = MTLStorageModeShared;
        id<MTLTexture> target = [device newTextureWithDescriptor:targetDescriptor];
        if (pass.fetchesTarget) {
            [target replaceRegion:MTLRegionMake2D(0, 0, pass.targetWidth, pass.targetHeight)
                      mipmapLevel:0
                        withBytes:pass.targetInitial
                      bytesPerRow:pass.targetWidth * targetPixelBytes];
        }

        MTLRenderPassDescriptor* passDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        passDescriptor.colorAttachments[0].texture = target;
        passDescriptor.colorAttachments[0].loadAction = pass.fetchesTarget ? MTLLoadActionLoad : MTLLoadActionClear;
        passDescriptor.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
        passDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;

        id<MTLCommandQueue> queue = [device newCommandQueue];
        id<MTLCommandBuffer> commands = [queue commandBuffer];
        id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:passDescriptor];
        [encoder setRenderPipelineState:pipeline];
        if (pass.uniformSlot >= 0) {
            [encoder setVertexBytes:pass.uniforms length:pass.uniformBytes atIndex:pass.uniformSlot];
            [encoder setFragmentBytes:pass.uniforms length:pass.uniformBytes atIndex:pass.uniformSlot];
        }
        [encoder setFragmentTexture:source atIndex:0];
        if (pass.fetchesTarget) {
            MTLSamplerDescriptor* samplerDescriptor = [MTLSamplerDescriptor new];
            samplerDescriptor.minFilter = samplerDescriptor.magFilter = MTLSamplerMinMagFilterLinear;
            samplerDescriptor.sAddressMode = samplerDescriptor.tAddressMode = MTLSamplerAddressModeClampToEdge;
            [encoder setFragmentSamplerState:[device newSamplerStateWithDescriptor:samplerDescriptor] atIndex:0];
        }
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
        [commands commit];
        [commands waitUntilCompleted];
        if (commands.status != MTLCommandBufferStatusCompleted) {
            error = "the Metal command buffer failed";
            return false;
        }
        pixels.resize(size_t(pass.targetWidth) * pass.targetHeight * targetPixelBytes);
        [target getBytes:pixels.data()
             bytesPerRow:pass.targetWidth * targetPixelBytes
              fromRegion:MTLRegionMake2D(0, 0, pass.targetWidth, pass.targetHeight)
             mipmapLevel:0];
    }
    return true;
}

}  // namespace Host::Render::Vulkan::Spike
