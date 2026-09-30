#include "platform/app.h"

#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#import <MetalKit/MetalKit.h>
#import <QuartzCore/QuartzCore.h>

#include "render/renderer.h"

namespace {
id<MTLDevice> gDevice;
}

@interface ZDView : MTKView
@property(nonatomic) platform::Input* input;
@end

@implementation ZDView
- (BOOL)acceptsFirstResponder { return YES; }

- (void)setKey:(NSEvent*)e down:(BOOL)down {
    NSString* chars = e.charactersIgnoringModifiers.lowercaseString;
    if (chars.length == 0) return;
    unichar c = [chars characterAtIndex:0];
    if (c < 128) self.input->keys[c] = down;
}
- (void)keyDown:(NSEvent*)e {
    if (e.keyCode == 53) {  // Escape
        [self.window close];
        return;
    }
    [self setKey:e down:YES];
}
- (void)keyUp:(NSEvent*)e { [self setKey:e down:NO]; }
- (void)flagsChanged:(NSEvent*)e { self.input->shift = (e.modifierFlags & NSEventModifierFlagShift) != 0; }
- (void)mouseDown:(NSEvent*)e { self.input->mouseDown = true; }
- (void)mouseUp:(NSEvent*)e { self.input->mouseDown = false; }
- (void)mouseDragged:(NSEvent*)e {
    self.input->mouseDX += e.deltaX;
    self.input->mouseDY += e.deltaY;
}
- (void)rightMouseDown:(NSEvent*)e { self.input->mouseDown = true; }
- (void)rightMouseUp:(NSEvent*)e { self.input->mouseDown = false; }
- (void)rightMouseDragged:(NSEvent*)e { [self mouseDragged:e]; }
- (void)scrollWheel:(NSEvent*)e { self.input->scroll += e.scrollingDeltaY; }
@end

@interface ZDRenderer : NSObject <MTKViewDelegate>
@property(nonatomic) platform::AppHandler* handler;
@property(nonatomic) platform::Input* input;
@property(nonatomic, strong) id<MTLCommandQueue> queue;
@property(nonatomic) CFTimeInterval lastTime;
@property(nonatomic) CFTimeInterval lastTitle;
@end

@implementation ZDRenderer
- (void)mtkView:(MTKView*)view drawableSizeWillChange:(CGSize)size {}

- (void)drawInMTKView:(MTKView*)view {
    CFTimeInterval now = CACurrentMediaTime();
    f32 dt = self.lastTime > 0 ? f32(now - self.lastTime) : 0;
    self.lastTime = now;
    self.handler->update(dt, *self.input);
    self.input->mouseDX = self.input->mouseDY = self.input->scroll = 0;

    MTLRenderPassDescriptor* pass = view.currentRenderPassDescriptor;
    if (!pass) return;
    id<MTLCommandBuffer> cb = [self.queue commandBuffer];
    CGSize size = view.drawableSize;
    self.handler->render((__bridge void*)cb, (__bridge void*)pass, u32(size.width), u32(size.height));
    [cb presentDrawable:view.currentDrawable];
    [cb commit];

    if (now - self.lastTitle > 0.5) {
        self.lastTitle = now;
        const char* s = self.handler->status();
        if (s && *s) view.window.subtitle = @(s);
    }
}
@end

@interface ZDAppDelegate : NSObject <NSApplicationDelegate>
@end
@implementation ZDAppDelegate
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)app { return YES; }
@end

namespace platform {

void* createMetalDevice() {
    gDevice = MTLCreateSystemDefaultDevice();
    return (__bridge void*)gDevice;
}

int run(const char* title, u32 width, u32 height, void* device, AppHandler& handler) {
    @autoreleasepool {
        NSApplication* app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        ZDAppDelegate* appDelegate = [ZDAppDelegate new];
        app.delegate = appDelegate;

        NSRect frame = NSMakeRect(0, 0, width, height);
        NSWindow* window = [[NSWindow alloc]
            initWithContentRect:frame
                      styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable |
                                NSWindowStyleMaskMiniaturizable
                        backing:NSBackingStoreBuffered
                          defer:NO];
        window.title = @(title);
        [window center];

        static Input input;
        ZDView* view = [[ZDView alloc] initWithFrame:frame device:(__bridge id<MTLDevice>)device];
        view.input = &input;
        view.colorPixelFormat = MTLPixelFormat(render::Renderer::kColorFormat);
        view.framebufferOnly = NO;  // the capture key (P) copies the drawable out
        view.depthStencilPixelFormat = MTLPixelFormatInvalid;  // the renderer keeps its own depth
        view.clearColor = MTLClearColorMake(0.10, 0.10, 0.10, 1);
        view.preferredFramesPerSecond = 120;

        ZDRenderer* renderer = [ZDRenderer new];
        renderer.handler = &handler;
        renderer.input = &input;
        renderer.queue = [(__bridge id<MTLDevice>)device newCommandQueue];
        view.delegate = renderer;

        window.contentView = view;
        [window makeFirstResponder:view];
        [window makeKeyAndOrderFront:nil];
        [app activateIgnoringOtherApps:YES];
        [app run];
    }
    return 0;
}

}  // namespace platform
