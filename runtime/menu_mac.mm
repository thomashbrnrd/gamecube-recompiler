#include "menu.hpp"

#import <AppKit/AppKit.h>

#include <cstring>
#include <memory>
#include <vector>

// A menu item runs a C++ action; items of one group are exclusive (one check mark).
@interface PPCMenuItem : NSMenuItem
@property(nonatomic) std::shared_ptr<std::function<void()>> handler;
@property(nonatomic, strong) NSArray<NSMenuItem*>* group;
@end

@implementation PPCMenuItem
- (void)run:(id)sender {
  for (NSMenuItem* item in self.group) item.state = NSControlStateValueOff;
  if (self.group) self.state = NSControlStateValueOn;
  else self.state = self.state == NSControlStateValueOn ? NSControlStateValueOff : NSControlStateValueOn;
  (*self.handler)();
}
@end

namespace {

struct Choice {
  NSString* title;
  std::function<void()> action;
  bool checked;
};

// Adds exclusive choices to `menu`.
void add_group(NSMenu* menu, const std::vector<Choice>& choices) {
  NSMutableArray<NSMenuItem*>* group = [NSMutableArray array];
  for (const Choice& c : choices) {
    PPCMenuItem* item = [[PPCMenuItem alloc] initWithTitle:c.title action:@selector(run:) keyEquivalent:@""];
    item.target = item;
    item.handler = std::make_shared<std::function<void()>>(c.action);
    item.state = c.checked ? NSControlStateValueOn : NSControlStateValueOff;
    [group addObject:item];
    [menu addItem:item];
  }
  for (NSMenuItem* item in group) static_cast<PPCMenuItem*>(item).group = group;
}

NSMenu* add_menu(NSString* title) {
  NSMenuItem* holder = [[NSMenuItem alloc] initWithTitle:title action:nil keyEquivalent:@""];
  NSMenu* menu = [[NSMenu alloc] initWithTitle:title];
  holder.submenu = menu;
  NSMenu* bar = NSApp.mainMenu;
  // Before the Window menu SDL creates, after the application menu.
  const NSInteger at = bar.numberOfItems > 1 ? bar.numberOfItems - 1 : bar.numberOfItems;
  [bar insertItem:holder atIndex:at];
  return menu;
}

NSMenuItem* header(NSString* title) {
  NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title action:nil keyEquivalent:@""];
  item.enabled = NO;
  return item;
}

}  // namespace

void install_menus(const Settings& current, double speed, MenuActions actions) {
  @autoreleasepool {
    [NSApp activate];  // a game comes to the front when it starts, menus included
    NSMenu* display = add_menu(@"View");
    [display addItem:header(@"Resolution")];
    std::vector<Choice> scales;
    const struct {
      NSString* title;
      float scale;
    } kScales[] = {
        // The game is 4:3, 640x480: these factors land on the usual heights.
        {@"Window Size", 0},           {@"Original — 640×480", 1},           {@"×1.5 — 960×720 (HD)", 1.5f},
        {@"×2.25 — 1440×1080 (Full HD)", 2.25f}, {@"×3 — 1920×1440", 3}, {@"×4.5 — 2880×2160 (4K)", 4.5f}};
    for (const auto& s : kScales)
      scales.push_back({s.title, [a = actions.scale, v = s.scale] { a(v); }, current.scale == s.scale});
    add_group(display, scales);
    [display addItem:[NSMenuItem separatorItem]];
    PPCMenuItem* full = [[PPCMenuItem alloc] initWithTitle:@"Full Screen" action:@selector(run:) keyEquivalent:@"f"];
    full.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagControl;
    full.target = full;
    full.state = current.fullscreen ? NSControlStateValueOn : NSControlStateValueOff;
    full.handler = std::make_shared<std::function<void()>>(
        [a = actions.fullscreen, full] { a(full.state == NSControlStateValueOn); });
    [display addItem:full];
    PPCMenuItem* aspect = [[PPCMenuItem alloc] initWithTitle:@"Keep 4:3 Aspect Ratio" action:@selector(run:)
                                               keyEquivalent:@""];
    aspect.target = aspect;
    aspect.state = current.keep_aspect ? NSControlStateValueOn : NSControlStateValueOff;
    aspect.handler = std::make_shared<std::function<void()>>(
        [a = actions.keep_aspect, aspect] { a(aspect.state == NSControlStateValueOn); });
    [display addItem:aspect];

    NSMenu* game = add_menu(@"Game");
    [game addItem:header(@"Speed")];
    std::vector<Choice> speeds;
    for (double v : {1.0, 2.0, 4.0})
      speeds.push_back({[NSString stringWithFormat:@"×%g", v], [a = actions.speed, v] { a(v); }, speed == v});
    add_group(game, speeds);
    [game addItem:[NSMenuItem separatorItem]];
    [game addItem:header(@"Button Icons")];
    using G = Settings::Glyphs;
    add_group(game, {{@"Match Controller", [a = actions.glyphs] { a(G::kAuto); }, current.glyphs == G::kAuto},
                     {@"PlayStation", [a = actions.glyphs] { a(G::kPlayStation); }, current.glyphs == G::kPlayStation},
                     {@"Original", [a = actions.glyphs] { a(G::kOriginal); }, current.glyphs == G::kOriginal}});
  }
}

std::string choose_disc() {
  @autoreleasepool {
    [NSApplication sharedApplication];
    [NSApp activate];
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    panel.message = @"Choose your game disc image (.iso)";
    panel.canChooseDirectories = NO;
    panel.allowsMultipleSelection = NO;
    if ([panel runModal] != NSModalResponseOK) return {};
    return panel.URL.path.UTF8String;
  }
}

void show_error(const std::string& message) {
  @autoreleasepool {
    [NSApplication sharedApplication];
    NSAlert* alert = [[NSAlert alloc] init];
    alert.messageText = @"ppcrecomp";
    alert.informativeText = [NSString stringWithUTF8String:message.c_str()];
    [alert runModal];
  }
}

static NSImage* banner_icon(const uint32_t* rgba, int width, int height) {
  {
    NSBitmapImageRep* source = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
                                                                       pixelsWide:width
                                                                       pixelsHigh:height
                                                                    bitsPerSample:8
                                                                  samplesPerPixel:4
                                                                         hasAlpha:YES
                                                                         isPlanar:NO
                                                                   colorSpaceName:NSDeviceRGBColorSpace
                                                                      bytesPerRow:width * 4
                                                                     bitsPerPixel:32];
    std::memcpy(source.bitmapData, rgba, size_t(width) * height * 4);
    NSImage* banner = [[NSImage alloc] initWithSize:NSMakeSize(width, height)];
    [banner addRepresentation:source];

    // Background: a gradient from the banner's mean colour, darkened, so any banner sits well on it.
    double sum[3] = {};
    const auto* bytes = reinterpret_cast<const uint8_t*>(rgba);
    for (int i = 0; i < width * height; ++i)
      for (int c = 0; c < 3; ++c) sum[c] += bytes[i * 4 + c];
    const double n = 255.0 * width * height;
    NSColor* mean = [NSColor colorWithDeviceRed:sum[0] / n green:sum[1] / n blue:sum[2] / n alpha:1];
    NSGradient* gradient = [[NSGradient alloc] initWithStartingColor:[mean blendedColorWithFraction:0.85
                                                                                            ofColor:NSColor.blackColor]
                                                         endingColor:[mean blendedColorWithFraction:0.45
                                                                                            ofColor:NSColor.blackColor]];
    // macOS icon grid: a rounded square inset in a 1024-point canvas; the banner is three times wider than tall.
    NSImage* icon = [NSImage imageWithSize:NSMakeSize(1024, 1024)
                                   flipped:NO
                            drawingHandler:^BOOL(NSRect) {
                              NSBezierPath* shape = [NSBezierPath bezierPathWithRoundedRect:NSMakeRect(100, 100, 824, 824)
                                                                                    xRadius:185
                                                                                    yRadius:185];
                              [gradient drawInBezierPath:shape angle:90];
                              NSGraphicsContext.currentContext.imageInterpolation = NSImageInterpolationHigh;
                              const CGFloat w = 760, h = w * height / width;
                              [banner drawInRect:NSMakeRect(512 - w / 2, 512 - h / 2, w, h)];
                              return YES;
                            }];
    return icon;
  }
}

void set_app_icon(const uint32_t* rgba, int width, int height) {
  @autoreleasepool {
    NSApp.applicationIconImage = banner_icon(rgba, width, height);
  }
}

bool write_app_icon(const uint32_t* rgba, int width, int height, const std::string& png_path) {
  @autoreleasepool {
    NSImage* icon = banner_icon(rgba, width, height);
    NSBitmapImageRep* bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
                                                                       pixelsWide:1024
                                                                       pixelsHigh:1024
                                                                    bitsPerSample:8
                                                                  samplesPerPixel:4
                                                                         hasAlpha:YES
                                                                         isPlanar:NO
                                                                   colorSpaceName:NSDeviceRGBColorSpace
                                                                      bytesPerRow:0
                                                                     bitsPerPixel:0];
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:bitmap];
    [icon drawInRect:NSMakeRect(0, 0, 1024, 1024)];
    [NSGraphicsContext restoreGraphicsState];
    NSData* png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    return [png writeToFile:[NSString stringWithUTF8String:png_path.c_str()] atomically:YES];
  }
}
