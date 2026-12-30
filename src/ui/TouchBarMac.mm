// The macOS part of ui/TouchBarMac.h (Scattah Studio 0.11). Manual retain / release (-fno-objc-arc, as the other .mm files).

#include "ui/TouchBarMac.h"

#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>

#include <cmath>
#include <memory>

static NSTouchBarItemIdentifier const scattahStripIdentifier = @"com.scattah.studio.touchbar.strip";

@interface ScattahTouchView : NSView
@end

@interface ScattahTouchBarMaker : NSObject <NSTouchBarDelegate>
@end

namespace lynx::touchbar
{
namespace
{
constexpr double stripWidth = 685.0; // the app's part of the bar, beside the system's own buttons

struct State;
std::unique_ptr<State> state;

CGImageRef makeImage (const juce::Image& image)
{
    const juce::Image::BitmapData px (image, juce::Image::BitmapData::readOnly);
    CFDataRef data = CFDataCreate (nullptr, px.data, (CFIndex) px.lineStride * (CFIndex) px.height);
    if (data == nullptr) return nullptr;
    CGDataProviderRef provider = CGDataProviderCreateWithCFData (data);
    CFRelease (data);
    CGColorSpaceRef space = CGColorSpaceCreateWithName (kCGColorSpaceSRGB);
    CGImageRef made = CGImageCreate ((size_t) px.width, (size_t) px.height, 8, 32, (size_t) px.lineStride, space,
                                     (CGBitmapInfo) kCGBitmapByteOrder32Little | (CGBitmapInfo) kCGImageAlphaPremultipliedFirst, provider, nullptr,
                                     false, kCGRenderingIntentDefault);
    CGColorSpaceRelease (space);
    CGDataProviderRelease (provider);
    return made;
}

struct State final : private juce::Timer
{
    Host host;
    NSTouchBar* bar = nil;
    ScattahTouchBarMaker* maker = nil;
    ScattahTouchView* view = nil; // (made when the bar asks for it: never on a Mac without one)
    bool shown = false;

    explicit State (Host h) : host (std::move (h))
    {
        maker = [[ScattahTouchBarMaker alloc] init];
        bar = [[NSTouchBar alloc] init];
        bar.delegate = maker;
        bar.defaultItemIdentifiers = @[ scattahStripIdentifier ];
        [NSApp setTouchBar: bar]; // (the application answers for every window of it)
        startTimer (500);
    }
    ~State() override
    {
        stopTimer();
        [NSApp setTouchBar: nil];
        bar.delegate = nil;
        [view release];
        [bar release];
        [maker release];
    }

    void timerCallback() override
    {
        @autoreleasepool
        {
            const bool now = view != nil && view.window != nil && [NSApp isActive];
            if (now != shown)
            {
                shown = now;
                startTimer (now ? 33 : 500);
                if (! now && host.gone) host.gone();
            }
            if (! now) return;
            const auto width = (int) std::lround (view.bounds.size.width);
            if (width < 100) return;
            const auto image = host.frame (width);
            if (! image.isValid()) return;
            CGImageRef made = makeImage (image);
            if (made == nullptr) return;
            [CATransaction begin];
            [CATransaction setDisableActions: YES];
            view.layer.contents = (id) made;
            view.layer.contentsScale = 2.0;
            [CATransaction commit];
            CGImageRelease (made);
        }
    }
};
} // namespace

void install (Host h) { state = std::make_unique<State> (std::move (h)); }
void remove() { state.reset(); }
bool showing() { return state != nullptr && state->shown; }

static NSView* viewForBar()
{
    if (state == nullptr) return nil;
    if (state->view == nil)
    {
        state->view = [[ScattahTouchView alloc] initWithFrame: NSMakeRect (0.0, 0.0, stripWidth, 30.0)];
        state->view.wantsLayer = YES;
        state->view.allowedTouchTypes = NSTouchTypeMaskDirect;
        state->view.translatesAutoresizingMaskIntoConstraints = NO;
        [state->view.widthAnchor constraintEqualToConstant: stripWidth].active = YES;
        [state->view.heightAnchor constraintEqualToConstant: 30.0].active = YES;
    }
    return state->view;
}
static void touched (NSTouch* touch, NSView* view, int phase)
{
    if (state == nullptr || ! state->host.touch) return;
    const NSPoint at = [touch locationInView: view];
    state->host.touch ((int) ([(id) touch.identity hash] & 0x7fffffff), (float) at.x, phase);
}
} // namespace lynx::touchbar

@implementation ScattahTouchView
- (void) each: (NSEvent*) event phase: (NSTouchPhase) phase as: (int) number
{
    for (NSTouch* touch in [event touchesMatchingPhase: phase inView: self])
        lynx::touchbar::touched (touch, self, number);
}
- (void) touchesBeganWithEvent: (NSEvent*) event     { [self each: event phase: NSTouchPhaseBegan as: 0]; }
- (void) touchesMovedWithEvent: (NSEvent*) event     { [self each: event phase: NSTouchPhaseMoved as: 1]; }
- (void) touchesEndedWithEvent: (NSEvent*) event     { [self each: event phase: NSTouchPhaseEnded as: 2]; }
- (void) touchesCancelledWithEvent: (NSEvent*) event { [self each: event phase: NSTouchPhaseCancelled as: 2]; }
@end

@implementation ScattahTouchBarMaker
- (nullable NSTouchBarItem*) touchBar: (NSTouchBar*) touchBar makeItemForIdentifier: (NSTouchBarItemIdentifier) identifier
{
    (void) touchBar;
    if (! [identifier isEqualToString: scattahStripIdentifier]) return nil;
    NSView* view = lynx::touchbar::viewForBar();
    if (view == nil) return nil;
    NSCustomTouchBarItem* item = [[[NSCustomTouchBarItem alloc] initWithIdentifier: identifier] autorelease];
    item.view = view;
    return item;
}
@end
