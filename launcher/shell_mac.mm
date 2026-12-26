#include "shell.hpp"

#import <Cocoa/Cocoa.h>
#import <Vision/Vision.h>
#import <WebKit/WebKit.h>

#include <mutex>

static NSString* text(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()] ?: @""; }

static shell::Page page;
static NSWindow* window;
static WKWebView* web;
static NSSize drawn;
static NSView* game;  // under the page: the picture that an engine draws from its own process
static shell::Layer layer;

// A window without a frame refuses the keyboard unless told otherwise.
@interface Window : NSWindow
@end
@implementation Window
- (BOOL)canBecomeKeyWindow {
  return YES;
}
@end

// Private, but how browsers have shown pages drawn by other processes for years.
@interface CALayerHost : CALayer
@property uint32_t contextId;
@end

@interface Host : NSObject <NSApplicationDelegate, WKScriptMessageHandler, WKURLSchemeHandler>
@end

@implementation Host
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)app {
  return YES;
}

- (void)applicationDidChangeScreenParameters:(NSNotification*)note {  // a TV is plugged in, or off
  if (window.styleMask == NSWindowStyleMaskBorderless) [window setFrame:window.screen.frame display:YES];
  CALayer* picture = game.layer.sublayers.firstObject;  // the engine keeps the size it had
  if (picture)
    picture.affineTransform = CGAffineTransformMakeScale(game.bounds.size.width / drawn.width, game.bounds.size.height / drawn.height);
}

// The HOME menu must not stay above the app that the player goes to.
- (void)applicationDidResignActive:(NSNotification*)note {
  if (layer == shell::Layer::Over) window.level = NSNormalWindowLevel;
}

- (void)applicationDidBecomeActive:(NSNotification*)note {
  if (layer == shell::Layer::Over) window.level = NSScreenSaverWindowLevel;
}

- (void)userContentController:(WKUserContentController*)controller didReceiveScriptMessage:(WKScriptMessage*)message {
  if ([message.body isKindOfClass:NSString.class]) page.message([message.body UTF8String]);
}

- (void)webView:(WKWebView*)view startURLSchemeTask:(id<WKURLSchemeTask>)task {
  NSURL* url = task.request.URL;
  const auto file = page.file(url.path.UTF8String ?: "");
  NSData* data = file.empty() ? nil : [NSData dataWithContentsOfFile:text(file.string())];
  NSDictionary* types = @{@"html" : @"text/html; charset=utf-8", @"css" : @"text/css", @"js" : @"text/javascript", @"png" : @"image/png"};
  NSDictionary* headers = @{@"Content-Type" : types[url.pathExtension] ?: @"application/octet-stream", @"Cache-Control" : @"no-store"};
  [task didReceiveResponse:[[NSHTTPURLResponse alloc] initWithURL:url statusCode:data ? 200 : 404 HTTPVersion:nil headerFields:headers]];
  if (data) [task didReceiveData:data];
  [task didFinish];
}

- (void)webView:(WKWebView*)view stopURLSchemeTask:(id<WKURLSchemeTask>)task {
}
@end

static void tick_after(double seconds) {
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(seconds * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
    tick_after(page.tick());
  });
}

void shell::run(const Page& the_page, bool fullscreen) {
  page = the_page;
  NSApplication* app = NSApplication.sharedApplication;
  app.activationPolicy = NSApplicationActivationPolicyRegular;
  static Host* host = [Host new];
  app.delegate = host;
  NSMenu* menu = [NSMenu new];
  [menu addItemWithTitle:@"Hide Mako" action:@selector(hide:) keyEquivalent:@"h"];
  [menu addItemWithTitle:@"Quit Mako" action:@selector(terminate:) keyEquivalent:@"q"];
  app.mainMenu = [NSMenu new];
  [app.mainMenu addItemWithTitle:@"Mako" action:nil keyEquivalent:@""].submenu = menu;

  WKWebViewConfiguration* setup = [WKWebViewConfiguration new];
  setup.mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeNone;  // the music does not wait for a click
  [setup setURLSchemeHandler:host forURLScheme:@"mako"];
  [setup.userContentController addScriptMessageHandler:host name:@"mako"];
  window = [[Window alloc] initWithContentRect:NSMakeRect(0, 0, 1280, 800)
                                     styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable |
                                               NSWindowStyleMaskResizable | NSWindowStyleMaskFullSizeContentView
                                       backing:NSBackingStoreBuffered
                                         defer:NO];
  window.title = @"Mako";
  window.titleVisibility = NSWindowTitleHidden;
  window.titlebarAppearsTransparent = YES;
  window.contentMinSize = NSMakeSize(800, 500);
  window.collectionBehavior = NSWindowCollectionBehaviorFullScreenNone;
  window.releasedWhenClosed = NO;
  web = [[WKWebView alloc] initWithFrame:window.contentView.bounds configuration:setup];
  [web setValue:@NO forKey:@"drawsBackground"];  // the page paints its own, but for the HOME menu
  NSView* all = [[NSView alloc] initWithFrame:web.frame];
  game = [[NSView alloc] initWithFrame:web.frame];
  for (NSView* view in @[ game, web ]) {
    view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [all addSubview:view];
  }
  window.contentView = all;
  [web loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"mako://app/index.html"]]];
  [window center];
  [window makeKeyAndOrderFront:nil];
  [window makeFirstResponder:web];
  // Hidden behind a game, the launcher still has to see the buttons that lead back to it.
  static id awake = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep
                                                                 reason:@"Watching the controller"];
  (void)awake;
  dispatch_async(dispatch_get_main_queue(), ^{
    [app activate];
    if (fullscreen) set_fullscreen(true);
  });
  tick_after(0);
  [app run];
}

void shell::quit() { [NSApp terminate:nil]; }

void shell::script(const std::string& code) { [web evaluateJavaScript:text(code) completionHandler:nil]; }

void shell::on_main(std::function<void()> work) {
  dispatch_async(dispatch_get_main_queue(), ^{
    work();
  });
}

shell::Screen shell::screen() {
  NSScreen* on = window.screen ?: NSScreen.mainScreen;
  const NSRect r = on.frame;
  const double top = NSMaxY(NSScreen.screens.firstObject.frame) - NSMaxY(r);
  return {int([NSScreen.screens indexOfObject:on]), int(r.origin.x), int(top), int(r.size.width), int(r.size.height)};
}

// Not macOS's own full screen: it is a space apart, and Dolphin's fails while macOS leaves that space.
void shell::set_fullscreen(bool on) {
  static const NSWindowStyleMask framed = window.styleMask;
  static NSRect before;
  if ((window.styleMask == NSWindowStyleMaskBorderless) == on) return;
  if (on) before = window.frame;
  window.styleMask = on ? NSWindowStyleMaskBorderless : framed;
  NSApp.presentationOptions =
      on ? NSApplicationPresentationHideDock | NSApplicationPresentationHideMenuBar : NSApplicationPresentationDefault;
  window.hasShadow = !on;  // it draws a thin line around
  [window setFrame:on ? window.screen.frame : before display:YES];
  [window makeFirstResponder:web];
}

static void fade(double to, void (^then)()) {
  [NSAnimationContext
      runAnimationGroup:^(NSAnimationContext* how) {
        how.duration = 0.25;
        window.animator.alphaValue = to;
      }
      completionHandler:then];
}

void shell::stand(Layer wanted) {
  layer = wanted;
  // The windows of an app with a Dock icon do not show over the full screen of another.
  NSApp.activationPolicy = layer == Layer::Normal ? NSApplicationActivationPolicyRegular : NSApplicationActivationPolicyAccessory;
  const auto stand_above = [](bool above) {
    // On every space at once: a game in full screen has its own.
    window.collectionBehavior = above ? NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary |
                                            NSWindowCollectionBehaviorStationary
                                      : NSWindowCollectionBehaviorFullScreenNone;
    window.level = above ? NSScreenSaverWindowLevel : NSNormalWindowLevel;
  };
  window.ignoresMouseEvents = layer == Layer::Curtain;
  if (layer == Layer::Behind)
    return fade(0, ^{
      if (layer != Layer::Behind) return;
      stand_above(false);
      window.alphaValue = 1;
    });
  if (layer == Layer::Over) {
    window.opaque = NO;
    window.backgroundColor = NSColor.clearColor;
    window.alphaValue = 0;  // the page may still show what it did before the game
  }
  stand_above(layer != Layer::Normal);
  if (layer == Layer::Over)
    fade(1, nil);
  else
    window.alphaValue = 1;
}

std::string shell::surface() {
  const NSSize size = drawn = window.screen.frame.size;
  return std::to_string(int(size.width)) + "x" + std::to_string(int(size.height)) + "@" + std::to_string(window.backingScaleFactor);
}

void shell::show_engine(uint32_t picture) {
  game.layer = nil;
  game.wantsLayer = picture != 0;
  static id awake;
  if (awake) [NSProcessInfo.processInfo endActivity:awake];
  awake = nil;
  if (!picture) return;
  awake = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiated | NSActivityIdleDisplaySleepDisabled
                                                       reason:@"Playing"];
  CALayerHost* host = [NSClassFromString(@"CALayerHost") new];
  host.contextId = picture;
  host.anchorPoint = CGPointZero;
  [game.layer addSublayer:host];
  game.layer.backgroundColor = NSColor.blackColor.CGColor;
  [NSCursor setHiddenUntilMouseMoves:YES];
}

bool shell::fills_screen(int64_t process) {
  const NSSize size = window.screen.frame.size;
  NSArray* all = CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionAll, kCGNullWindowID));
  for (NSDictionary* w in all) {
    CGRect r;
    if ([w[(id)kCGWindowOwnerPID] longLongValue] == process && [w[(id)kCGWindowLayer] intValue] == 0 &&
        CGRectMakeWithDictionaryRepresentation((CFDictionaryRef)w[(id)kCGWindowBounds], &r) && r.size.width >= size.width &&
        r.size.height > 0.9 * size.height)  // macOS keeps a band beside the camera
      return true;
  }
  return false;
}

static int64_t in_front;

// macOS leaves the launcher in front until it gives its place up, and a game takes a moment to be an app.
static void yield_to(int64_t process, int tries) {
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 4), dispatch_get_main_queue(), ^{
    if (in_front != process || !tries) return;
    NSRunningApplication* game = [NSRunningApplication runningApplicationWithProcessIdentifier:pid_t(process)];
    if (game.active) return;
    if (game.finishedLaunching) {
      [NSApp yieldActivationToApplication:game];
      [game activateWithOptions:0];
    }
    yield_to(process, tries - 1);
  });
}

void shell::bring_to_front(int64_t process) {
  in_front = process;
  if (process)
    yield_to(process, 40);
  else
    [NSApp activateIgnoringOtherApps:YES];  // a plain request may be refused: the game had the front, not the launcher
}

void shell::freeze(int64_t process, bool frozen) { kill(pid_t(process), frozen ? SIGSTOP : SIGCONT); }

void shell::ask_to_quit(int64_t process) { kill(pid_t(process), SIGTERM); }

void shell::link_folder(const std::filesystem::path& target, const std::filesystem::path& link) {
  std::error_code error;
  std::filesystem::create_directory_symlink(target, link, error);
}

std::string shell::dolphin() {
  NSURL* app = [NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:@"org.dolphin-emu.dolphin"];
  return app ? [app URLByAppendingPathComponent:@"Contents/MacOS/Dolphin"].path.UTF8String : "";
}

std::filesystem::path shell::dolphin_data(const std::string&) {
  return [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/Dolphin"].UTF8String;
}

std::vector<shell::Box> shell::writing(const std::filesystem::path& cover, Box part) {
  static std::mutex one_at_a_time;  // side by side, Vision's requests wait for each other forever
  std::lock_guard lock(one_at_a_time);
  std::vector<Box> found;
  @autoreleasepool {
    NSData* data = [NSData dataWithContentsOfFile:text(cover.string())];
    CGImageRef whole = [NSBitmapImageRep imageRepWithData:data].CGImage;
    if (!whole) return found;
    const double w = CGImageGetWidth(whole), h = CGImageGetHeight(whole);
    CGImageRef image = CGImageCreateWithImageInRect(whole, CGRectMake(part.x * w, part.y * h, part.width * w, part.height * h));
    VNRecognizeTextRequest* words = [VNRecognizeTextRequest new];
    VNDetectTextRectanglesRequest* shapes = [VNDetectTextRectanglesRequest new];  // sees fancier lettering
    [[[VNImageRequestHandler alloc] initWithCGImage:image options:@{}] performRequests:@[ words, shapes ] error:nil];
    CGImageRelease(image);
    for (NSArray* results in @[ words.results ?: @[], shapes.results ?: @[] ])
      for (VNDetectedObjectObservation* seen in results) {
        const CGRect b = seen.boundingBox;
        found.push_back({b.origin.x, 1 - b.origin.y - b.size.height, b.size.width, b.size.height});
      }
  }
  return found;
}
