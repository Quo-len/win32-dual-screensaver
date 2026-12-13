// macOS screen saver bundle (DualSaver.saver). System Settings creates one view per display (and
// one for the preview); each renders its saver at the view's logical resolution and draws the
// frame as a CGImage, letting the layer scale it on Retina screens.
#import <ScreenSaver/ScreenSaver.h>
#import <Cocoa/Cocoa.h>
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "Settings.h"
#include "settings/ClockSettings.h"
#include "Clock.h"
#include "PixelCanvas.h"
#include "Random.h"
#include <cmath>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

namespace {

// Settings are shared by every view in the process; they load once and choose the random
// modes once, so all displays agree.
void LoadSharedSettings() {
    static bool loaded = false;
    if (loaded) return;
    loaded = true;
    SeedRand(static_cast<uint32_t>(std::time(nullptr)));
    LoadSettings();
    PickRandomModes();
}

NSString* ToNSString(const wchar_t* text) {
    std::string out;
    for (; text && *text; ++text) out += (*text < 128) ? static_cast<char>(*text) : '?';
    return [NSString stringWithUTF8String:out.c_str()];
}

// DualSaver.app, which has the full settings window; nil when it is not installed.
NSURL* SettingsAppURL() {
    return [[NSWorkspace sharedWorkspace] URLForApplicationWithBundleIdentifier:@"io.github.dualsaver.app"];
}

} // namespace

@interface DualSaverView : ScreenSaverView
@end

@implementation DualSaverView {
    std::vector<uint32_t> _pixels;
    std::unique_ptr<ScreenData> _data;
    int _width;
    int _height;
    int _mode;
    uint64_t _lastFrameMs;
    NSWindow* _sheet;
    NSPopUpButton* _primaryPopup;
    NSPopUpButton* _secondaryPopup;
    NSButton* _randomCheck;
}

- (instancetype)initWithFrame:(NSRect)frame isPreview:(BOOL)isPreview {
    self = [super initWithFrame:frame isPreview:isPreview];
    if (self) {
        LoadSharedSettings();
        [self setAnimationTimeInterval:1.0 / 30.0];
    }
    return self;
}

- (void)startAnimation {
    [super startAnimation];
    const bool primary = self.isPreview || self.window.screen == NSScreen.screens.firstObject;
    _mode = primary ? g_ModePrimary : g_ModeSecondary;
    _data = std::make_unique<ScreenData>();
    _data->isPrimary = primary;
    _data->isPreview = self.isPreview;
    _data->startTime = NowMs();
    _data->termFont = TerminalFont(self.isPreview ? 10 : g_TextSize);
    _width = _height = 0;
    _lastFrameMs = 0;
}

// legacyScreenSaver may keep views alive after they stop, so release everything here.
- (void)stopAnimation {
    [super stopAnimation];
    _data.reset();
    std::vector<uint32_t>().swap(_pixels);
    _width = _height = 0;
}

- (void)animateOneFrame {
    if (!_data) return;
    const int w = static_cast<int>(std::lround(NSWidth(self.bounds)));
    const int h = static_cast<int>(std::lround(NSHeight(self.bounds)));
    if (w <= 0 || h <= 0) return;
    if (w != _width || h != _height) {
        _width = w;
        _height = h;
        _pixels.assign(static_cast<size_t>(w) * h, 0xFF000000);
        _data->fullRedraw = true;
    }

    const ScreensaverDef* def = ScreensaverRegistry::GetById(_mode);
    const Frame frame{ _pixels.data(), w, h, w };
    if (!def || !def->skipsClear) ClearFrame(frame, frame.Bounds());

    RenderContext ctx;
    ctx.data = _data.get();
    ctx.width = w;
    ctx.height = h;
    ctx.frame = frame;
    const FontMetrics fm = MeasureFont(_data->termFont);
    ctx.SetCell(fm.charWidth, fm.height);
    const uint64_t now = NowMs();
    ctx.deltaTime = _lastFrameMs ? FrameDelta(static_cast<double>(now - _lastFrameMs) / 1000.0) : 0.033f;
    _lastFrameMs = now;
    ctx.totalTime = static_cast<double>(now - _data->startTime) / 1000.0;
    ctx.frameIndex = _data->frameCounter;

    _data->BeginFrameDamage();
    ScreensaverRegistry::Execute(_mode, ctx);
    _data->frameCounter++;
    const bool changed = _data->dirtyAll || _data->fullRedraw || !_data->dirtyRects.empty();
    _data->fullRedraw = false;
    if (changed) [self setNeedsDisplay:YES];
}

- (void)drawRect:(NSRect)rect {
    [[NSColor blackColor] setFill];
    NSRectFill(rect);
    if (_pixels.empty()) return;
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    // 0xAARRGGBB words are B, G, R, A bytes in memory: 32-bit little-endian, alpha ignored.
    CGContextRef bitmap = CGBitmapContextCreate(_pixels.data(), static_cast<size_t>(_width), static_cast<size_t>(_height), 8,
                                                static_cast<size_t>(_width) * 4, space,
                                                kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little);
    CGColorSpaceRelease(space);
    if (!bitmap) return;
    CGImageRef image = CGBitmapContextCreateImage(bitmap);
    CGContextRelease(bitmap);
    CGContextRef ctx = NSGraphicsContext.currentContext.CGContext;
    CGContextSetInterpolationQuality(ctx, kCGInterpolationNone);
    CGContextDrawImage(ctx, NSRectToCGRect(self.bounds), image);
    CGImageRelease(image);
}

- (BOOL)hasConfigureSheet {
    return YES;
}

- (NSPopUpButton*)modePopupSelecting:(int)mode {
    NSPopUpButton* popup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (const ScreensaverDef& def : ScreensaverRegistry::GetAll()) {
        [popup addItemWithTitle:ToNSString(def.name)];
        popup.lastItem.tag = def.id;
    }
    [popup selectItemWithTag:mode];
    return popup;
}

- (NSWindow*)configureSheet {
    _primaryPopup = [self modePopupSelecting:g_ModePrimary];
    _secondaryPopup = [self modePopupSelecting:g_ModeSecondary];
    _randomCheck = [NSButton checkboxWithTitle:@"Random mode (new savers each start)" target:nil action:nil];
    _randomCheck.state = g_RandomMode ? NSControlStateValueOn : NSControlStateValueOff;

    NSGridView* grid = [NSGridView gridViewWithViews:@[
        @[ [NSTextField labelWithString:@"Main display:"], _primaryPopup ],
        @[ [NSTextField labelWithString:@"Other displays:"], _secondaryPopup ],
        @[ [NSGridCell emptyContentView], _randomCheck ],
    ]];
    const bool haveApp = SettingsAppURL() != nil;
    NSTextField* note = [NSTextField wrappingLabelWithString:haveApp
        ? @"All Settings opens DualSaver.app for speeds, sizes, themes and the random pool; the screen saver shares them."
        : @"Speeds, sizes, themes and the random pool are set in DualSaver.app. Drag it from the disk image to Applications to change them."];
    NSButton* cancel = [NSButton buttonWithTitle:@"Cancel" target:self action:@selector(closeSheet:)];
    NSButton* ok = [NSButton buttonWithTitle:@"OK" target:self action:@selector(saveSheet:)];
    ok.keyEquivalent = @"\r";
    NSMutableArray<NSView*>* buttonViews = [NSMutableArray arrayWithObjects:cancel, ok, nil];
    if (haveApp) {
        [buttonViews insertObject:[NSButton buttonWithTitle:@"All Settings..." target:self action:@selector(openAllSettings:)]
                          atIndex:0];
    }
    NSStackView* buttons = [NSStackView stackViewWithViews:buttonViews];
    NSStackView* stack = [NSStackView stackViewWithViews:@[ grid, note, buttons ]];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeTrailing;
    stack.edgeInsets = NSEdgeInsetsMake(20, 20, 20, 20);
    stack.spacing = 16;

    _sheet = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 480, 220) styleMask:NSWindowStyleMaskTitled
                                           backing:NSBackingStoreBuffered defer:NO];
    _sheet.contentView = stack;
    return _sheet;
}

- (void)saveSheet:(id)sender {
    g_ModePrimary = static_cast<int>(_primaryPopup.selectedTag);
    g_ModeSecondary = static_cast<int>(_secondaryPopup.selectedTag);
    g_RandomMode = _randomCheck.state == NSControlStateValueOn ? 1 : 0;
    SaveSettings();
    _mode = (_data && !_data->isPrimary) ? g_ModeSecondary : g_ModePrimary;
    if (_data) _data->customState.reset();
    [self closeSheet:sender];
}

// Keeps the choices made in the sheet, then opens the settings window of DualSaver.app, which
// reads and writes the same settings file.
- (void)openAllSettings:(id)sender {
    [self saveSheet:sender];
    NSURL* app = SettingsAppURL();
    if (!app) return;
    NSWorkspaceOpenConfiguration* config = [NSWorkspaceOpenConfiguration configuration];
    config.arguments = @[ @"--config" ];
    config.createsNewApplicationInstance = YES;
    [[NSWorkspace sharedWorkspace] openApplicationAtURL:app configuration:config completionHandler:nil];
}

- (void)closeSheet:(id)sender {
    if (_sheet.sheetParent) [_sheet.sheetParent endSheet:_sheet];
    else [_sheet close];
}

@end
