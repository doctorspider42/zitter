// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
// The gesture recognizer follows Chromium's BSD-licensed
// chrome/browser/renderer_host/chrome_render_widget_host_view_mac_history_swiper.mm
// (Copyright 2012 The Chromium Authors). The overlay is Zitter's own.

#include "history_swipe_mac.h"

#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>

#include <algorithm>
#include <cmath>

#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/preloading.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/render_view_host.h"
#include "content/public/browser/render_widget_host.h"
#include "content/public/browser/render_widget_host_view.h"
#import "content/public/browser/render_widget_host_view_mac_delegate.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_view_delegate.h"
#include "third_party/blink/public/common/input/web_gesture_event.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/events/blink/did_overscroll_params.h"

namespace {

enum class SwipeDirection { kBack, kForward };

// Recognizer states. See the Chromium file named above for the full story.
enum class SwipeState {
  // Waiting to learn whether the page scrolls with this gesture.
  kPending,
  // Looks like a history swipe; events still reach the page.
  kPotential,
  // Definitely a history swipe; events no longer reach the page.
  kTracking,
  kCompleted,
  kCancelled,
};

// Horizontal travel, in normalized trackpad units, that commits a navigation.
constexpr CGFloat kHistorySwipeThreshold = 0.08;
// Horizontal travel after which the page stops getting the events.
constexpr CGFloat kConsumeEventThreshold = 0.01;
// Vertical travel that rules out a history swipe.
constexpr CGFloat kCancelEventVerticalThreshold = 0.24;
constexpr CGFloat kCancelEventVerticalLowerThreshold = 0.01;

// Overlay geometry, in points.
constexpr CGFloat kPuckSize = 44;
// How far the puck's center travels in from outside the edge when armed.
constexpr CGFloat kPuckTravel = 72;
constexpr CGFloat kGlowWidth = 110;

// Zitter design tokens (design_tokens.rs): bg-raised, ink, line, ket, on-ket.
NSColor* TokenColor(uint32_t argb) {
  return [NSColor colorWithSRGBRed:((argb >> 16) & 0xff) / 255.0
                             green:((argb >> 8) & 0xff) / 255.0
                              blue:(argb & 0xff) / 255.0
                             alpha:((argb >> 24) & 0xff) / 255.0];
}

struct OverlayPalette {
  NSColor* raised;
  NSColor* ink;
  NSColor* line;
  NSColor* ket;
  NSColor* on_ket;
};

OverlayPalette PaletteFor(NSView* view) {
  NSAppearanceName name = [view.effectiveAppearance
      bestMatchFromAppearancesWithNames:@[
        NSAppearanceNameAqua, NSAppearanceNameDarkAqua
      ]];
  const bool dark = [name isEqualToString:NSAppearanceNameDarkAqua];
  return dark ? OverlayPalette{TokenColor(0xff1e1b28), TokenColor(0xfff3f1f8),
                               TokenColor(0xff2c2839), TokenColor(0xff9a92ff),
                               TokenColor(0xff0c0b11)}
              : OverlayPalette{TokenColor(0xffffffff), TokenColor(0xff16141c),
                               TokenColor(0xffdcd7cd), TokenColor(0xff4b40d9),
                               TokenColor(0xffffffff)};
}

// Past the threshold the puck keeps moving, but with growing resistance.
CGFloat PuckDistance(CGFloat progress) {
  if (progress <= 1)
    return kPuckTravel * progress;
  const CGFloat over = progress - 1;
  return kPuckTravel * (1 + 0.3 * (1 - 1 / (1 + over * 1.8)));
}

}  // namespace

// ZitterSwipeOverlay //////////////////////////////////////////////////////////

// A round puck with a chevron that slides in from the page edge under the
// fingers, plus a soft accent glow along that edge. Crossing the threshold
// fills the puck with the accent and taps the trackpad; letting go either
// flings it onward (navigate) or tucks it back behind the edge (cancel).
@interface ZitterSwipeOverlay : NSView
- (instancetype)initWithDirection:(SwipeDirection)direction;
- (void)showInView:(NSView*)view;
// Raw progress: 0 at rest, 1 at the threshold, may go beyond.
- (void)setProgress:(CGFloat)progress;
- (void)finishCommitted:(BOOL)committed;
@end

@implementation ZitterSwipeOverlay {
  SwipeDirection _direction;
  OverlayPalette _palette;
  // Position and scale follow the fingers.
  CALayer* __strong _puck;
  // Pops when the swipe arms.
  CALayer* __strong _body;
  CAShapeLayer* __strong _chevron;
  CAGradientLayer* __strong _glow;
  CGFloat _progress;
  BOOL _armed;
  BOOL _finished;
}

- (instancetype)initWithDirection:(SwipeDirection)direction {
  if ((self = [super initWithFrame:NSZeroRect])) {
    _direction = direction;
  }
  return self;
}

// The overlay never takes clicks or hovers away from the page.
- (NSView*)hitTest:(NSPoint)point {
  return nil;
}

- (BOOL)isBack {
  return _direction == SwipeDirection::kBack;
}

- (void)buildLayers {
  const CGFloat scale = self.window ? self.window.backingScaleFactor : 2.0;

  CALayer* root = [CALayer layer];
  root.masksToBounds = YES;
  self.layer = root;
  self.wantsLayer = YES;

  _glow = [CAGradientLayer layer];
  _glow.contentsScale = scale;
  _glow.colors = @[
    (__bridge id)[_palette.ket colorWithAlphaComponent:0.13].CGColor,
    (__bridge id)[_palette.ket colorWithAlphaComponent:0].CGColor
  ];
  _glow.startPoint = CGPointMake(self.isBack ? 0 : 1, 0.5);
  _glow.endPoint = CGPointMake(self.isBack ? 1 : 0, 0.5);
  _glow.opacity = 0;
  [root addSublayer:_glow];

  _puck = [CALayer layer];
  _puck.contentsScale = scale;
  _puck.bounds = CGRectMake(0, 0, kPuckSize, kPuckSize);
  _puck.opacity = 0;
  [root addSublayer:_puck];

  _body = [CALayer layer];
  _body.contentsScale = scale;
  _body.frame = _puck.bounds;
  _body.cornerRadius = kPuckSize / 2;
  _body.backgroundColor = _palette.raised.CGColor;
  _body.borderWidth = 0.5;
  _body.borderColor = _palette.line.CGColor;
  _body.shadowColor = NSColor.blackColor.CGColor;
  _body.shadowOpacity = 0.22;
  _body.shadowRadius = 10;
  _body.shadowOffset = CGSizeMake(0, -3);
  CGPathRef shadow = CGPathCreateWithEllipseInRect(_puck.bounds, nullptr);
  _body.shadowPath = shadow;
  CGPathRelease(shadow);
  [_puck addSublayer:_body];

  // A chevron pointing toward where the page will go.
  CGMutablePathRef path = CGPathCreateMutable();
  const CGFloat half = 6.5;
  const CGFloat tip = self.isBack ? -3.5 : 3.5;
  CGPathMoveToPoint(path, nullptr, -tip, half);
  CGPathAddLineToPoint(path, nullptr, tip, 0);
  CGPathAddLineToPoint(path, nullptr, -tip, -half);
  _chevron = [CAShapeLayer layer];
  _chevron.contentsScale = scale;
  _chevron.path = path;
  CGPathRelease(path);
  _chevron.fillColor = nil;
  _chevron.strokeColor = _palette.ink.CGColor;
  _chevron.lineWidth = 2.25;
  _chevron.lineCap = kCALineCapRound;
  _chevron.lineJoin = kCALineJoinRound;
  _chevron.position = CGPointMake(kPuckSize / 2, kPuckSize / 2);
  [_body addSublayer:_chevron];
}

- (void)showInView:(NSView*)view {
  if (!view)
    return;
  _palette = PaletteFor(view);
  self.frame = view.bounds;
  self.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  [view addSubview:self positioned:NSWindowAbove relativeTo:nil];
  [self buildLayers];
  [self setProgress:0];
}

- (CGPoint)puckCenterForDistance:(CGFloat)distance {
  const NSRect bounds = self.bounds;
  const CGFloat hidden = -kPuckSize / 2;
  const CGFloat x = self.isBack ? hidden + distance
                                : NSWidth(bounds) - hidden - distance;
  return CGPointMake(x, NSMidY(bounds));
}

- (void)layoutGlow {
  const NSRect bounds = self.bounds;
  _glow.frame = CGRectMake(self.isBack ? 0 : NSWidth(bounds) - kGlowWidth, 0,
                           kGlowWidth, NSHeight(bounds));
}

- (void)setProgress:(CGFloat)progress {
  if (_finished || !_puck)
    return;
  _progress = std::max<CGFloat>(progress, 0);
  const CGFloat clamped = std::min<CGFloat>(_progress, 1);

  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  [self layoutGlow];
  _puck.position = [self puckCenterForDistance:PuckDistance(_progress)];
  const CGFloat s = 0.6 + 0.4 * clamped;
  _puck.transform = CATransform3DMakeScale(s, s, 1);
  _puck.opacity = std::min<CGFloat>(1, _progress * 2.5);
  _glow.opacity = clamped;
  [CATransaction commit];

  const BOOL armed = _progress >= 1;
  if (armed != _armed) {
    _armed = armed;
    [self animateArmed];
  }
}

- (void)animateArmed {
  if (_armed) {
    [NSHapticFeedbackManager.defaultPerformer
        performFeedbackPattern:NSHapticFeedbackPatternAlignment
               performanceTime:NSHapticFeedbackPerformanceTimeNow];
  }
  [CATransaction begin];
  [CATransaction setAnimationDuration:0.16];
  [CATransaction
      setAnimationTimingFunction:
          [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut]];
  _body.backgroundColor = (_armed ? _palette.ket : _palette.raised).CGColor;
  _body.borderColor =
      (_armed ? _palette.ket : _palette.line).CGColor;
  _chevron.strokeColor = (_armed ? _palette.on_ket : _palette.ink).CGColor;
  const CGFloat nudge = _armed ? (self.isBack ? -1.5 : 1.5) : 0;
  _chevron.position = CGPointMake(kPuckSize / 2 + nudge, kPuckSize / 2);
  [CATransaction commit];

  if (_armed) {
    CAKeyframeAnimation* pop =
        [CAKeyframeAnimation animationWithKeyPath:@"transform.scale"];
    pop.values = @[ @1.0, @1.16, @0.97, @1.0 ];
    pop.keyTimes = @[ @0, @0.35, @0.7, @1 ];
    pop.duration = 0.28;
    pop.timingFunction =
        [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];
    [_body addAnimation:pop forKey:@"pop"];
  }
}

- (void)finishCommitted:(BOOL)committed {
  if (_finished)
    return;
  _finished = YES;
  if (!_puck) {
    [self removeFromSuperview];
    return;
  }

  ZitterSwipeOverlay* overlay = self;
  [CATransaction begin];
  [CATransaction setAnimationDuration:committed ? 0.3 : 0.22];
  [CATransaction
      setAnimationTimingFunction:
          committed ? [CAMediaTimingFunction functionWithControlPoints:0.2 :0.8 :0.3 :1]
                    : [CAMediaTimingFunction
                          functionWithName:kCAMediaTimingFunctionEaseInEaseOut]];
  [CATransaction setCompletionBlock:^{
    [overlay removeFromSuperview];
  }];
  if (committed) {
    // Fling onward into the page and dissolve.
    _puck.position =
        [self puckCenterForDistance:PuckDistance(std::max<CGFloat>(_progress, 1)) + 36];
    _puck.transform = CATransform3DMakeScale(1.3, 1.3, 1);
  } else {
    // Tuck back behind the edge.
    _puck.position = [self puckCenterForDistance:0];
    _puck.transform = CATransform3DMakeScale(0.6, 0.6, 1);
  }
  _puck.opacity = 0;
  _glow.opacity = 0;
  [CATransaction commit];
}

@end

// ZitterHistorySwiper /////////////////////////////////////////////////////////

@protocol ZitterHistorySwiperDelegate
- (BOOL)canNavigate:(SwipeDirection)direction;
- (void)navigate:(SwipeDirection)direction;
- (NSView*)viewThatWantsHistoryOverlay;
- (void)backwardsSwipeNavigationLikely;
@end

@interface ZitterHistorySwiper : NSObject
- (instancetype)initWithDelegate:(id<ZitterHistorySwiperDelegate>)delegate;
- (BOOL)handleEvent:(NSEvent*)event;
- (void)rendererHandledGestureScrollEvent:(const blink::WebGestureEvent&)event
                                 consumed:(BOOL)consumed;
- (void)onOverscrolled:(const ui::DidOverscrollParams&)params;
- (void)touchesBeganWithEvent:(NSEvent*)event;
- (void)touchesMovedWithEvent:(NSEvent*)event;
- (void)touchesCancelledWithEvent:(NSEvent*)event;
- (void)touchesEndedWithEvent:(NSEvent*)event;
@property(nonatomic, weak) id<ZitterHistorySwiperDelegate> delegate;
@end

@implementation ZitterHistorySwiper {
  ZitterSwipeOverlay* __strong _overlay;
  BOOL _receivingTouchEvents;
  // Normalized trackpad coordinates ([0, 1], origin bottom-left).
  NSPoint _touchStartPoint;
  NSPoint _touchCurrentPoint;
  CGFloat _gestureTotalY;
  SwipeDirection _direction;
  BOOL _directionInverted;
  BOOL _firstScrollUnconsumed;
  BOOL _overscrollTriggeredByRenderer;
  BOOL _waitingForFirstGestureScroll;
  SwipeState _state;
  // Magic Mouse only.
  NSSize _mouseScrollDelta;
}

@synthesize delegate = _delegate;

- (instancetype)initWithDelegate:(id<ZitterHistorySwiperDelegate>)delegate {
  if ((self = [super init])) {
    _delegate = delegate;
  }
  return self;
}

- (void)dealloc {
  [_overlay finishCommitted:NO];
}

- (BOOL)handleEvent:(NSEvent*)event {
  if (event.type == NSEventTypeScrollWheel)
    return [self handleScrollWheelEvent:event];
  return NO;
}

- (void)rendererHandledGestureScrollEvent:(const blink::WebGestureEvent&)event
                                 consumed:(BOOL)consumed {
  switch (event.GetType()) {
    case blink::WebInputEvent::Type::kGestureScrollBegin:
      if (event.data.scroll_begin.synthetic ||
          event.data.scroll_begin.inertial_phase ==
              blink::WebGestureEvent::InertialPhaseState::kMomentum) {
        return;
      }
      _waitingForFirstGestureScroll = YES;
      break;
    case blink::WebInputEvent::Type::kGestureScrollUpdate:
      if (_waitingForFirstGestureScroll)
        _firstScrollUnconsumed = !consumed;
      _waitingForFirstGestureScroll = NO;
      break;
    default:
      break;
  }
}

- (void)onOverscrolled:(const ui::DidOverscrollParams&)params {
  _overscrollTriggeredByRenderer =
      params.overscroll_behavior.PropagatesXScroll();
}

- (NSPoint)averagePositionInTouchEvent:(NSEvent*)event {
  NSPoint position = NSZeroPoint;
  int count = 0;
  for (NSTouch* touch in [event touchesMatchingPhase:NSTouchPhaseAny
                                              inView:nil]) {
    position.x += touch.normalizedPosition.x;
    position.y += touch.normalizedPosition.y;
    ++count;
  }
  if (count > 1) {
    position.x /= count;
    position.y /= count;
  }
  return position;
}

- (void)touchesBeganWithEvent:(NSEvent*)event {
  _receivingTouchEvents = YES;
  _touchStartPoint = [self averagePositionInTouchEvent:event];
  _touchCurrentPoint = _touchStartPoint;
  _gestureTotalY = 0;
  _firstScrollUnconsumed = NO;
  _overscrollTriggeredByRenderer = NO;
  _waitingForFirstGestureScroll = NO;
}

- (void)touchesMovedWithEvent:(NSEvent*)event {
  [self processTouchEvent:event];
}

- (void)touchesCancelledWithEvent:(NSEvent*)event {
  _receivingTouchEvents = NO;
  if (![self processTouchEvent:event])
    return;
  [self cancelHistorySwipe];
}

- (void)touchesEndedWithEvent:(NSEvent*)event {
  _receivingTouchEvents = NO;
  if (![self processTouchEvent:event])
    return;
  if (!_overlay)
    return;
  const BOOL finished = [self updateProgress];
  ZitterSwipeOverlay* overlay = _overlay;
  _overlay = nil;
  _state = SwipeState::kCompleted;
  // Start the animation first, so it is already moving while the page loads.
  [overlay finishCommitted:finished];
  if (finished)
    [_delegate navigate:_direction];
}

- (BOOL)processTouchEvent:(NSEvent*)event {
  if (_state == SwipeState::kCancelled || _state == SwipeState::kCompleted)
    return NO;

  const NSPoint position = [self averagePositionInTouchEvent:event];
  _gestureTotalY += std::abs(position.y - _touchCurrentPoint.y);
  _touchCurrentPoint = position;

  if ([self looksVertical]) {
    [self cancelHistorySwipe];
    return NO;
  }
  if (_state == SwipeState::kPending)
    return NO;

  if (_state == SwipeState::kPotential &&
      std::abs(_touchCurrentPoint.x - _touchStartPoint.x) >
          kConsumeEventThreshold) {
    _state = SwipeState::kTracking;
    if (_direction == SwipeDirection::kBack)
      [_delegate backwardsSwipeNavigationLikely];
  }

  if (_overlay)
    [self updateProgress];
  return YES;
}

- (BOOL)looksVertical {
  const CGFloat y = _gestureTotalY;
  const CGFloat x = std::abs(_touchCurrentPoint.x - _touchStartPoint.x);
  return y > 2 * x ||
         (y * 1.3 > x && y > kCancelEventVerticalLowerThreshold) ||
         y > kCancelEventVerticalThreshold;
}

- (void)cancelHistorySwipe {
  [_overlay finishCommitted:NO];
  _overlay = nil;
  _state = SwipeState::kCancelled;
}

// Returns whether the swipe has gone past the threshold.
- (BOOL)updateProgress {
  CGFloat progress =
      (_touchCurrentPoint.x - _touchStartPoint.x) / kHistorySwipeThreshold;
  if (_direction == SwipeDirection::kBack)
    progress = -progress;
  if (_directionInverted)
    progress = -progress;
  [_overlay setProgress:progress];
  return progress >= 1;
}

- (void)showOverlay:(SwipeDirection)direction {
  // Several input devices at once can confuse Cocoa; start clean.
  [_overlay finishCommitted:NO];
  _overlay = [[ZitterSwipeOverlay alloc] initWithDirection:direction];
  [_overlay showInView:[_delegate viewThatWantsHistoryOverlay]];
}

- (BOOL)handleMagicMouseWheelEvent:(NSEvent*)event {
  if (event.phase == NSEventPhaseNone)
    return NO;
  _mouseScrollDelta.width += event.scrollingDeltaX;
  _mouseScrollDelta.height += event.scrollingDeltaY;
  if (std::abs(_mouseScrollDelta.width) <= std::abs(_mouseScrollDelta.height))
    return NO;

  const BOOL isRightScroll = event.scrollingDeltaX < 0;
  const SwipeDirection direction =
      isRightScroll ? SwipeDirection::kForward : SwipeDirection::kBack;
  if (![_delegate canNavigate:direction])
    return NO;

  __block ZitterSwipeOverlay* overlay =
      [[ZitterSwipeOverlay alloc] initWithDirection:direction];
  __weak ZitterHistorySwiper* weakSelf = self;
  [event trackSwipeEventWithOptions:NSEventSwipeTrackingLockDirection
           dampenAmountThresholdMin:-1
                                max:1
                       usingHandler:^(CGFloat amount, NSEventPhase phase,
                                      BOOL isComplete, BOOL* stop) {
                         ZitterHistorySwiper* swiper = weakSelf;
                         if (phase == NSEventPhaseBegan) {
                           [overlay showInView:[swiper.delegate
                                                   viewThatWantsHistoryOverlay]];
                           return;
                         }
                         [overlay setProgress:std::abs(amount) / 0.3];
                         if (phase == NSEventPhaseEnded) {
                           [overlay finishCommitted:YES];
                           overlay = nil;
                           [swiper.delegate navigate:direction];
                         } else if (isComplete) {
                           [overlay finishCommitted:NO];
                           overlay = nil;
                         }
                       }];
  return YES;
}

- (BOOL)handleScrollWheelEvent:(NSEvent*)event {
  if (event.phase == NSEventPhaseBegan) {
    _state = SwipeState::kPending;
    _mouseScrollDelta = NSZeroSize;
  }

  // Only gesture events in the Changed phase can start or feed a swipe.
  if (event.phase != NSEventPhaseChanged &&
      event.momentumPhase != NSEventPhaseChanged) {
    return NO;
  }
  if (_state != SwipeState::kPending)
    return [self shouldConsumeWheelEvent:event];
  // Momentum never starts a swipe.
  if (event.momentumPhase != NSEventPhaseNone)
    return NO;
  // Respects System Settings › Trackpad › Swipe between pages.
  if (!NSEvent.swipeTrackingFromScrollEventsEnabled)
    return NO;
  // Wait until the page declined to scroll and allowed overscroll in x.
  if (!_firstScrollUnconsumed || !_overscrollTriggeredByRenderer)
    return NO;
  // A gesture phase without touches comes from a Magic Mouse.
  if (!_receivingTouchEvents)
    return [self handleMagicMouseWheelEvent:event];

  const CGFloat xDelta = _touchCurrentPoint.x - _touchStartPoint.x;
  if (std::abs(xDelta) < 0.001)
    return NO;
  BOOL isRightScroll = xDelta > 0;
  if (event.directionInvertedFromDevice)
    isRightScroll = !isRightScroll;
  const SwipeDirection direction =
      isRightScroll ? SwipeDirection::kForward : SwipeDirection::kBack;
  if (![_delegate canNavigate:direction])
    return NO;

  _direction = direction;
  _directionInverted = event.directionInvertedFromDevice;
  _state = SwipeState::kPotential;
  [self showOverlay:direction];
  return [self shouldConsumeWheelEvent:event];
}

- (BOOL)shouldConsumeWheelEvent:(NSEvent*)event {
  switch (_state) {
    case SwipeState::kPending:
    case SwipeState::kCancelled:
      return NO;
    case SwipeState::kTracking:
    case SwipeState::kCompleted:
      return YES;
    case SwipeState::kPotential:
      // Still unsure: let vertical scrolling through to the page.
      return event.scrollingDeltaY == 0;
  }
}

@end

// ZitterRenderWidgetHostViewMacDelegate ///////////////////////////////////////

@interface ZitterRenderWidgetHostViewMacDelegate
    : NSObject <RenderWidgetHostViewMacDelegate, ZitterHistorySwiperDelegate>
- (instancetype)initWithRenderWidgetHost:(content::RenderWidgetHost*)host;
@end

@implementation ZitterRenderWidgetHostViewMacDelegate {
  int32_t _processId;
  int32_t _routingId;
  ZitterHistorySwiper* __strong _swiper;
}

- (instancetype)initWithRenderWidgetHost:(content::RenderWidgetHost*)host {
  if ((self = [super init])) {
    _processId = host->GetProcess()->GetDeprecatedID();
    _routingId = host->GetRoutingID();
    _swiper = [[ZitterHistorySwiper alloc] initWithDelegate:self];
  }
  return self;
}

- (void)dealloc {
  _swiper.delegate = nil;
}

- (content::RenderWidgetHost*)host {
  return content::RenderWidgetHost::FromID(_processId, _routingId);
}

- (content::WebContents*)webContents {
  content::RenderWidgetHost* host = self.host;
  content::RenderViewHost* view = host ? content::RenderViewHost::From(host) : nullptr;
  return view ? content::WebContents::FromRenderViewHost(view) : nullptr;
}

- (BOOL)handleEvent:(NSEvent*)event {
  return [_swiper handleEvent:event];
}

- (void)touchesMovedWithEvent:(NSEvent*)event {
  [_swiper touchesMovedWithEvent:event];
}

- (void)touchesBeganWithEvent:(NSEvent*)event {
  [_swiper touchesBeganWithEvent:event];
}

- (void)touchesCancelledWithEvent:(NSEvent*)event {
  [_swiper touchesCancelledWithEvent:event];
}

- (void)touchesEndedWithEvent:(NSEvent*)event {
  [_swiper touchesEndedWithEvent:event];
}

- (void)rendererHandledGestureScrollEvent:(const blink::WebGestureEvent&)event
                                 consumed:(BOOL)consumed {
  [_swiper rendererHandledGestureScrollEvent:event consumed:consumed];
}

- (void)rendererHandledOverscrollEvent:(const ui::DidOverscrollParams&)params {
  [_swiper onOverscrolled:params];
}

// ZitterHistorySwiperDelegate

- (BOOL)canNavigate:(SwipeDirection)direction {
  content::WebContents* contents = self.webContents;
  if (!contents)
    return NO;
  auto& controller = contents->GetController();
  return direction == SwipeDirection::kBack ? controller.CanGoBack()
                                            : controller.CanGoForward();
}

- (void)navigate:(SwipeDirection)direction {
  if (![self canNavigate:direction])
    return;
  auto& controller = self.webContents->GetController();
  if (direction == SwipeDirection::kBack)
    controller.GoBack();
  else
    controller.GoForward();
}

- (NSView*)viewThatWantsHistoryOverlay {
  content::RenderWidgetHost* host = self.host;
  content::RenderWidgetHostView* view = host ? host->GetView() : nullptr;
  return view ? view->GetNativeView().GetNativeNSView() : nil;
}

- (void)backwardsSwipeNavigationLikely {
  if (content::WebContents* contents = self.webContents) {
    contents->BackNavigationLikely(
        content::preloading_predictor::kBackGestureNavigation,
        ui::mojom::WindowOpenDisposition::kCurrentTab);
  }
}

@end

namespace zitter::content_embedder {
namespace {

class HistorySwipeViewDelegate final : public content::WebContentsViewDelegate {
 public:
  NSObject<RenderWidgetHostViewMacDelegate>* GetDelegateForHost(
      content::RenderWidgetHost* host,
      bool is_popup) override {
    if (is_popup)
      return nil;
    return [[ZitterRenderWidgetHostViewMacDelegate alloc]
        initWithRenderWidgetHost:host];
  }
};

}  // namespace

std::unique_ptr<content::WebContentsViewDelegate> CreateHistorySwipeViewDelegate(
    content::WebContents*) {
  return std::make_unique<HistorySwipeViewDelegate>();
}

}  // namespace zitter::content_embedder
