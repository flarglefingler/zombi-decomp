#include "platform/app.h"

#include <cstring>
#include <string>

#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>
#import <Metal/Metal.h>
#import <MetalKit/MetalKit.h>
#import <QuartzCore/QuartzCore.h>

#include "render/renderer.h"

namespace {

// The handler's status text comes partly from game data, whose names are Latin-1 (a sector
// "SCT_18_Pr\xE9Cuisine", sound field areas), and its fixed buffer can cut a multi-byte character
// in two. @(s) returns nil for anything that isn't valid UTF-8, and NSWindow throws on a nil
// subtitle, which ended the viewer. Valid UTF-8 sequences are kept; any other byte is read as
// Latin-1.
NSString* displayString(const char* s) {
    if (NSString* utf8 = [NSString stringWithUTF8String:s]) return utf8;
    std::string out;
    const auto* b = reinterpret_cast<const unsigned char*>(s);
    for (size_t i = 0; b[i];) {
        const unsigned char c = b[i];
        size_t n = c < 0x80 ? 1 : (c >= 0xC2 && c <= 0xDF) ? 2 : (c >= 0xE0 && c <= 0xEF) ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
        bool valid = n != 0;
        for (size_t k = 1; valid && k < n; k++) valid = (b[i + k] & 0xC0) == 0x80;  // stops at the terminator
        if (valid) {
            out.append(reinterpret_cast<const char*>(b + i), n);
            i += n;
        } else {  // Latin-1: the byte is its code point
            out += char(0xC0 | (c >> 6));
            out += char(0x80 | (c & 0x3F));
            i++;
        }
    }
    return [NSString stringWithUTF8String:out.c_str()] ?: @"";
}
id<MTLDevice> gDevice;

// macOS virtual key codes (Carbon kVK_*, positions on the keyboard) to Windows virtual keys,
// which the game's key table uses. 0: no mapping.
u8 windowsKey(unsigned short code) {
    switch (code) {
        case kVK_ANSI_A: return 'A'; case kVK_ANSI_B: return 'B'; case kVK_ANSI_C: return 'C';
        case kVK_ANSI_D: return 'D'; case kVK_ANSI_E: return 'E'; case kVK_ANSI_F: return 'F';
        case kVK_ANSI_G: return 'G'; case kVK_ANSI_H: return 'H'; case kVK_ANSI_I: return 'I';
        case kVK_ANSI_J: return 'J'; case kVK_ANSI_K: return 'K'; case kVK_ANSI_L: return 'L';
        case kVK_ANSI_M: return 'M'; case kVK_ANSI_N: return 'N'; case kVK_ANSI_O: return 'O';
        case kVK_ANSI_P: return 'P'; case kVK_ANSI_Q: return 'Q'; case kVK_ANSI_R: return 'R';
        case kVK_ANSI_S: return 'S'; case kVK_ANSI_T: return 'T'; case kVK_ANSI_U: return 'U';
        case kVK_ANSI_V: return 'V'; case kVK_ANSI_W: return 'W'; case kVK_ANSI_X: return 'X';
        case kVK_ANSI_Y: return 'Y'; case kVK_ANSI_Z: return 'Z';
        case kVK_ANSI_0: return '0'; case kVK_ANSI_1: return '1'; case kVK_ANSI_2: return '2';
        case kVK_ANSI_3: return '3'; case kVK_ANSI_4: return '4'; case kVK_ANSI_5: return '5';
        case kVK_ANSI_6: return '6'; case kVK_ANSI_7: return '7'; case kVK_ANSI_8: return '8';
        case kVK_ANSI_9: return '9';
        case kVK_Return: return 0x0D; case kVK_Tab: return 0x09; case kVK_Space: return 0x20;
        case kVK_Delete: return 0x08; case kVK_Escape: return 0x1B; case kVK_CapsLock: return 0x14;
        case kVK_Shift: return 0xA0; case kVK_RightShift: return 0xA1;
        case kVK_Control: return 0xA2; case kVK_RightControl: return 0xA3;
        case kVK_Option: return 0xA4; case kVK_RightOption: return 0xA5;
        case kVK_Command: return 0x5B; case kVK_RightCommand: return 0x5C;
        case kVK_LeftArrow: return 0x25; case kVK_UpArrow: return 0x26;
        case kVK_RightArrow: return 0x27; case kVK_DownArrow: return 0x28;
        case kVK_Help: return 0x2D; case kVK_ForwardDelete: return 0x2E;
        case kVK_Home: return 0x24; case kVK_End: return 0x23;
        case kVK_PageUp: return 0x21; case kVK_PageDown: return 0x22;
        case kVK_F1: return 0x70; case kVK_F2: return 0x71; case kVK_F3: return 0x72; case kVK_F4: return 0x73;
        case kVK_F5: return 0x74; case kVK_F6: return 0x75; case kVK_F7: return 0x76; case kVK_F8: return 0x77;
        case kVK_F9: return 0x78; case kVK_F10: return 0x79; case kVK_F11: return 0x7A; case kVK_F12: return 0x7B;
        case kVK_ANSI_Keypad0: return 0x60; case kVK_ANSI_Keypad1: return 0x61; case kVK_ANSI_Keypad2: return 0x62;
        case kVK_ANSI_Keypad3: return 0x63; case kVK_ANSI_Keypad4: return 0x64; case kVK_ANSI_Keypad5: return 0x65;
        case kVK_ANSI_Keypad6: return 0x66; case kVK_ANSI_Keypad7: return 0x67; case kVK_ANSI_Keypad8: return 0x68;
        case kVK_ANSI_Keypad9: return 0x69; case kVK_ANSI_KeypadMultiply: return 0x6A;
        case kVK_ANSI_KeypadPlus: return 0x6B; case kVK_ANSI_KeypadMinus: return 0x6D;
        case kVK_ANSI_KeypadDecimal: return 0x6E; case kVK_ANSI_KeypadDivide: return 0x6F;
        case kVK_ANSI_KeypadEnter: return 0x0D; case kVK_ANSI_KeypadClear: return 0x90;
        case kVK_ANSI_Semicolon: return 0xBA; case kVK_ANSI_Equal: return 0xBB; case kVK_ANSI_Comma: return 0xBC;
        case kVK_ANSI_Minus: return 0xBD; case kVK_ANSI_Period: return 0xBE; case kVK_ANSI_Slash: return 0xBF;
        case kVK_ANSI_Grave: return 0xC0; case kVK_ANSI_LeftBracket: return 0xDB;
        case kVK_ANSI_Backslash: return 0xDC; case kVK_ANSI_RightBracket: return 0xDD;
        case kVK_ANSI_Quote: return 0xDE;
        default: return 0;
    }
}
}  // namespace

@interface ZDView : MTKView
@property(nonatomic) platform::Input* input;
@property(nonatomic) platform::AppHandler* handler;
@property(nonatomic) BOOL captured;
@end

@implementation ZDView
- (BOOL)acceptsFirstResponder { return YES; }

- (void)setKey:(NSEvent*)e down:(BOOL)down {
    if (u8 vk = windowsKey(e.keyCode)) self.input->vk[vk] = down;
    NSString* chars = e.charactersIgnoringModifiers.lowercaseString;
    if (chars.length == 0) return;
    unichar c = [chars characterAtIndex:0];
    if (c < 128) self.input->keys[c] = down;
}
- (void)keyDown:(NSEvent*)e {
    platform::KeyPress k;
    k.vk = windowsKey(e.keyCode);
    std::strncpy(k.text, e.characters.UTF8String ?: "", sizeof(k.text) - 1);
    std::strncpy(k.plain, e.charactersIgnoringModifiers.UTF8String ?: "", sizeof(k.plain) - 1);
    const NSEventModifierFlags f = e.modifierFlags;
    k.shift = (f & NSEventModifierFlagShift) != 0;
    k.control = (f & NSEventModifierFlagControl) != 0;
    k.option = (f & NSEventModifierFlagOption) != 0;
    k.command = (f & NSEventModifierFlagCommand) != 0;
    k.repeat = e.isARepeat;
    if (self.handler->keyPress(k)) return;
    if (e.keyCode == kVK_Escape) {
        if (!e.isARepeat && !self.handler->escape()) [self.window close];
        return;
    }
    [self setKey:e down:YES];
}
- (void)keyUp:(NSEvent*)e { [self setKey:e down:NO]; }
- (void)flagsChanged:(NSEvent*)e {
    const NSEventModifierFlags f = e.modifierFlags;
    self.input->shift = (f & NSEventModifierFlagShift) != 0;
    // The device-dependent bits tell left from right (IOKit's NX_DEVICE*KEYMASK)
    bool* vk = self.input->vk;
    vk[0xA0] = (f & 0x02) != 0;  // left shift
    vk[0xA1] = (f & 0x04) != 0;  // right shift
    vk[0xA2] = (f & 0x01) != 0;  // left control
    vk[0xA3] = (f & 0x2000) != 0;
    vk[0xA4] = (f & 0x20) != 0;  // left option
    vk[0xA5] = (f & 0x40) != 0;
    vk[0x5B] = (f & 0x08) != 0;  // left command
    vk[0x5C] = (f & 0x10) != 0;
    vk[0x10] = vk[0xA0] || vk[0xA1];  // the generic codes
    vk[0x11] = vk[0xA2] || vk[0xA3];
    vk[0x12] = vk[0xA4] || vk[0xA5];
}
- (void)moved:(NSEvent*)e {
    self.input->rawMouseX += e.deltaX;
    self.input->rawMouseY += e.deltaY;
}
- (void)mouseMoved:(NSEvent*)e {
    if (self.captured) [self moved:e];  // (uncaptured, only drags count)
}
- (void)mouseDown:(NSEvent*)e {
    self.input->mouseDown = true;
    self.input->mouseButtons |= 1;
}
- (void)mouseUp:(NSEvent*)e {
    self.input->mouseDown = false;
    self.input->mouseButtons &= ~1u;
}
- (void)mouseDragged:(NSEvent*)e {
    self.input->mouseDX += e.deltaX;
    self.input->mouseDY += e.deltaY;
    [self moved:e];
}
- (void)rightMouseDown:(NSEvent*)e {
    self.input->mouseDown = true;
    self.input->mouseButtons |= 2;
}
- (void)rightMouseUp:(NSEvent*)e {
    self.input->mouseDown = false;
    self.input->mouseButtons &= ~2u;
}
- (void)rightMouseDragged:(NSEvent*)e { [self mouseDragged:e]; }
- (void)otherMouseDown:(NSEvent*)e { self.input->mouseButtons |= 4; }
- (void)otherMouseUp:(NSEvent*)e { self.input->mouseButtons &= ~4u; }
- (void)otherMouseDragged:(NSEvent*)e { [self moved:e]; }
- (void)scrollWheel:(NSEvent*)e { self.input->scroll += e.scrollingDeltaY; }

// The mouse capture: hidden, detached from the cursor (the cursor stays put and the events
// report the device's movement), and the cursor parked in the window's centre.
- (void)setCapture:(BOOL)capture {
    if (capture == self.captured) return;
    self.captured = capture;
    if (capture) {
        const NSRect frame = [self.window convertRectToScreen:[self convertRect:self.bounds toView:nil]];
        const CGFloat screenHeight = NSScreen.screens.firstObject.frame.size.height;
        CGWarpMouseCursorPosition(CGPointMake(NSMidX(frame), screenHeight - NSMidY(frame)));
        CGAssociateMouseAndMouseCursorPosition(false);
        [NSCursor hide];
    } else {
        CGAssociateMouseAndMouseCursorPosition(true);
        [NSCursor unhide];
    }
    self.input->rawMouseX = self.input->rawMouseY = 0;
}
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
    ZDView* zv = (ZDView*)view;
    [zv setCapture:self.handler->wantsMouseCapture() && view.window.isKeyWindow];

    CFTimeInterval now = CACurrentMediaTime();
    f32 dt = self.lastTime > 0 ? f32(now - self.lastTime) : 0;
    self.lastTime = now;
    self.handler->update(dt, *self.input);
    self.input->mouseDX = self.input->mouseDY = self.input->scroll = 0;
    self.input->rawMouseX = self.input->rawMouseY = 0;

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
        if (s && *s) view.window.subtitle = displayString(s);
    }
}
@end

@interface ZDAppDelegate : NSObject <NSApplicationDelegate>
@end
@implementation ZDAppDelegate
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)app { return YES; }
- (void)applicationWillTerminate:(NSNotification*)n {
    CGAssociateMouseAndMouseCursorPosition(true);  // never leave the cursor detached
}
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
        window.acceptsMouseMovedEvents = YES;  // the captured mouse moves without a button held
        [window center];

        static Input input;
        ZDView* view = [[ZDView alloc] initWithFrame:frame device:(__bridge id<MTLDevice>)device];
        view.input = &input;
        view.handler = &handler;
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
        // Losing focus releases the mouse at once: the capture is otherwise only re-checked when a
        // frame draws, and frames can stop while the window is hidden, which would leave the
        // cursor hidden and detached for the whole system (the next frame with focus takes it back)
        NSNotificationCenter* nc = NSNotificationCenter.defaultCenter;
        [nc addObserverForName:NSWindowDidResignKeyNotification object:window queue:nil
                    usingBlock:^(NSNotification*) { [view setCapture:NO]; }];
        [nc addObserverForName:NSApplicationDidResignActiveNotification object:nil queue:nil
                    usingBlock:^(NSNotification*) { [view setCapture:NO]; }];
        [window makeFirstResponder:view];
        [window makeKeyAndOrderFront:nil];
        [app activateIgnoringOtherApps:YES];
        [app run];
        [view setCapture:NO];
    }
    return 0;
}

}  // namespace platform
