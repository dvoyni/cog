// iOS's window: one UIWindow over the whole of the scene UIKit connected, whose root view controller's view hosts a
// CAMetalLayer at the screen's native scale, for gfx's surface (architecture.md, Window and Platform code). Sizes are
// in pixels and UIKit's in points, so the view's bounds are converted at its scale: the window's size is the whole
// screen in pixels, its scale the view's, and its safe area what the view's safe-area insets leave of it. The view
// reports the window's state, and the screen's, once shown, then at each layout and each change of its insets, so a
// turn's resize and its new safe area come in one report. The on-screen keyboard's area is the end frame the keyboard's
// frame notifications tell, in the screen's coordinates, turned to the view's, which differ in Split View and Stage
// Manager, and cut to it, reported at each notification and with every report after. It takes several fingers at once,
// and hands each UITouch of its touch methods to touches.c's translation, which makes its points pixels at the view's
// scale.
//
// The view controller supports the orientations the game locked the window to, within those the bundle's Info.plist
// lists, which UIApplication gives; a lock changed while the window is open asks UIKit to turn the scene to them. iOS 15
// turns it only to the device's orientation, which is unknown until the device moves and may be one the lock leaves
// out, so there the view moves to a new view controller, which UIKit shows at once in an orientation it supports.
//
// The window has focus while UIKit's scene is active, so an incoming call's banner, Control Center or the app switcher,
// which leave the scene in the foreground but inactive, take it.

#import <QuartzCore/CAMetalLayer.h>
#import <UIKit/UIKit.h>

#include "core/api.h"
#include "platform/builtin/ios/ios.h"
#include "platform/builtin/platform.h"
#include "cog.h"

#include <math.h>
#include <string.h>

static UIWindow *window;

// The window's one view, which hosts the CAMetalLayer and moves from view controller to view controller.
static CogView *view;

// Whether the scene is active: read as the window opens, then as the scene delegate hears it change.
static bool active;

// The orientations the view controller supports, as a UIInterfaceOrientationMask: set before it is made.
static UIInterfaceOrientationMask supported;

// The on-screen keyboard's frame, in the screen's coordinates, as its last frame notification ended it; empty while it
// is hidden.
static CGRect keyboard_frame;

static cog_size to_pixels(CGSize size) {
    return (cog_size){(int32_t)lround(size.width), (int32_t)lround(size.height)};
}

cog_rect cog_ios_safe_area(cog_size size, float scale, cog_insets insets) {
    float left = roundf(insets.left * scale), top = roundf(insets.top * scale);
    float right = roundf(insets.right * scale), bottom = roundf(insets.bottom * scale);
    return (cog_rect){left, top, fmaxf((float)size.w - left - right, 0), fmaxf((float)size.h - top - bottom, 0)};
}

// UIKit's names for the orientations in mask, joined by ", " into names, which holds 64 bytes.
static void name_orientations(uint32_t mask, char names[static 64]) {
    static const struct {
        UIInterfaceOrientationMask bit;
        const char *name;
    } orientations[] = {
        {UIInterfaceOrientationMaskPortrait, "portrait"},
        {UIInterfaceOrientationMaskPortraitUpsideDown, "portrait upside down"},
        {UIInterfaceOrientationMaskLandscapeLeft, "landscape left"},
        {UIInterfaceOrientationMaskLandscapeRight, "landscape right"},
    };
    names[0] = '\0';
    for (size_t i = 0; i < sizeof orientations / sizeof orientations[0]; i++) {
        if (!(mask & orientations[i].bit)) continue;
        if (names[0]) strcat(names, ", ");
        strcat(names, orientations[i].name);
    }
    if (!names[0]) strcpy(names, "none");
}

uint32_t cog_ios_supported_orientations(cog_orientation orientation, uint32_t bundle) {
    static const struct {
        const char *name;
        UIInterfaceOrientationMask mask;
    } asked[] = {
        [COG_ORIENTATION_ANY] = {"any", UIInterfaceOrientationMaskAll},
        [COG_ORIENTATION_LANDSCAPE] = {"landscape", UIInterfaceOrientationMaskLandscape},
        [COG_ORIENTATION_PORTRAIT] = {"portrait", UIInterfaceOrientationMaskPortrait},
    };
    uint32_t shared = (uint32_t)asked[orientation].mask & bundle;
    if (shared) return shared;
    char names[64];
    name_orientations(bundle, names);
    core_api->fail_later("platform_api->set_window_orientation: %s shares no orientation with the bundle's Info.plist, which lists %s, "
                   "so the window keeps the bundle's",
                   asked[orientation].name, names);
    return bundle;
}

// The screen in pixels in the interface's orientation, whose native bounds are portrait's, and its maximum frames per
// second.
void cog_ios_report_display(UIScreen *screen) {
    cog_size native = to_pixels(screen.nativeBounds.size);
    CGSize points = screen.bounds.size;
    bool turned = (points.width > points.height) != (native.w > native.h);
    cog_display_report(&(cog_display_state){
        .size = turned ? (cog_size){native.h, native.w} : native,
        .refresh_rate = (float)screen.maximumFramesPerSecond,
    });
}

static void report(void) {
    double scale = view.contentScaleFactor;
    CGSize points = view.bounds.size;
    cog_size size = to_pixels(CGSizeMake(points.width * scale, points.height * scale));
    UIEdgeInsets insets = view.safeAreaInsets;
    CGRect keyboard = [view convertRect:keyboard_frame fromCoordinateSpace:window.windowScene.screen.coordinateSpace];
    cog_window_report(&(cog_window_state){
        .size = size,
        .focused = active,
        .scale = (float)scale,
        .safe_area = cog_ios_safe_area(size, (float)scale,
                                       (cog_insets){(float)insets.left, (float)insets.top, (float)insets.right,
                                                    (float)insets.bottom}),
        .keyboard_area = cog_window_cut_rect(
            size, (cog_rect){(float)(keyboard.origin.x * scale), (float)(keyboard.origin.y * scale),
                             (float)(keyboard.size.width * scale), (float)(keyboard.size.height * scale)}),
    });
    cog_ios_report_display(window.windowScene.screen);
}

// Each of a view's touches, handed to the translation (platform.h's iOS's touches).
static void hand_touches(UIView *view, NSSet<UITouch *> *touches, cog_ios_touch_phase phase) {
    float scale = (float)view.contentScaleFactor;
    for (UITouch *touch in touches) {
        CGPoint location = [touch locationInView:view];
        uint64_t address = (uint64_t)(uintptr_t)(__bridge void *)touch;
        cog_ios_read_touch(phase, address, (cog_vec2){(float)location.x, (float)location.y}, scale);
    }
}

// The root view controller's view, backed by a CAMetalLayer.
@implementation CogView

+ (Class)layerClass {
    return [CAMetalLayer class];
}

- (void)layoutSubviews {
    [super layoutSubviews];
    if (window) report();
}

- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    hand_touches(self, touches, COG_IOS_TOUCH_BEGAN);
}

- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    hand_touches(self, touches, COG_IOS_TOUCH_MOVED);
}

- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    hand_touches(self, touches, COG_IOS_TOUCH_ENDED);
}

- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    hand_touches(self, touches, COG_IOS_TOUCH_CANCELLED);
}

- (void)safeAreaInsetsDidChange {
    [super safeAreaInsetsDidChange];
    if (window) report();
}

@end

@interface CogViewController : UIViewController
@end

@implementation CogViewController

- (UIInterfaceOrientationMask)supportedInterfaceOrientations {
    return supported;
}

@end

// A new view controller for the window, holding its view, which no other may hold.
static UIViewController *holding_view(void) {
    CogViewController *controller = [CogViewController new];
    controller.view = view;
    return controller;
}

// The orientations for_window supports for the orientation the game locked it to.
static UIInterfaceOrientationMask orientations_for(UIWindow *for_window, cog_orientation orientation) {
    UIInterfaceOrientationMask bundle =
        [UIApplication.sharedApplication supportedInterfaceOrientationsForWindow:for_window];
    return cog_ios_supported_orientations(orientation, (uint32_t)bundle);
}

// Asks UIKit to turn the scene to an orientation the view controller supports, where it shows another.
static void turn_to_supported(void) {
    if (@available(iOS 16.0, *)) {
        [window.rootViewController setNeedsUpdateOfSupportedInterfaceOrientations];
        UIWindowSceneGeometryPreferencesIOS *preferences =
            [[UIWindowSceneGeometryPreferencesIOS alloc] initWithInterfaceOrientations:supported];
        [window.windowScene requestGeometryUpdateWithPreferences:preferences
                                                    errorHandler:^(NSError *error) {
                                                      core_api->fail_later("platform_api->set_window_orientation: iOS does not turn "
                                                                     "the window: %s",
                                                                     error.localizedDescription.UTF8String);
                                                    }];
    } else {
        // A view has one view controller at most, so the old one lets it go first.
        window.rootViewController.view = nil;
        window.rootViewController = holding_view();
        // Out of the window for a moment, the view lost the first responder, or the text field inside it did.
        cog_ios_take_keys();
    }
}

const char *cog_ios_open_window(UIWindowScene *scene, const cog_window_changes *changes) {
    UIWindow *made = [[UIWindow alloc] initWithWindowScene:scene];
    if (!made) return "UIKit made no UIWindow";
    supported = orientations_for(made, changes->orientation);
    view = [CogView new];
    // A view takes one finger at a time unless told otherwise.
    view.multipleTouchEnabled = YES;
    // A view backed by a CAMetalLayer draws at scale 1 unless told the screen's.
    view.contentScaleFactor = scene.screen.nativeScale;
    made.rootViewController = holding_view();
    active = scene.activationState == UISceneActivationStateForegroundActive;
    // Each frame change tells where the keyboard ends, below the screen as it hides; a hide is empty all the same,
    // since a floating keyboard's may end on it.
    [NSNotificationCenter.defaultCenter addObserverForName:UIKeyboardWillChangeFrameNotification
                                                    object:nil
                                                     queue:nil
                                                usingBlock:^(NSNotification *notification) {
                                                  keyboard_frame =
                                                      [notification.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue];
                                                  if (window) report();
                                                }];
    [NSNotificationCenter.defaultCenter addObserverForName:UIKeyboardWillHideNotification
                                                    object:nil
                                                     queue:nil
                                                usingBlock:^(NSNotification *) {
                                                  keyboard_frame = (CGRect){};
                                                  if (window) report();
                                                }];
    [made makeKeyAndVisible];
    // Reported from here on, once shown: UIKit lays the view out first in the scene's orientation, which a lock may
    // turn at once.
    window = made;
    report();
    return nullptr;
}

void cog_ios_apply_window_changes(const cog_window_changes *changes) {
    cog_ios_apply_text_input(changes);
    if (!changes->orientation_set) return;
    UIInterfaceOrientationMask asked = orientations_for(window, changes->orientation);
    // The scene already shows one of the orientations supported.
    if (asked == supported) return;
    supported = asked;
    turn_to_supported();
}

CogView *cog_ios_view(void) {
    return view;
}

void *cog_ios_metal_layer(void) {
    return (__bridge void *)view.layer;
}

void cog_ios_window_focus(bool focused) {
    active = focused;
    if (window) report();
}
