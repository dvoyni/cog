// iOS's window: one UIWindow over the whole of the scene UIKit connected, whose root view controller's view hosts a
// CAMetalLayer at the screen's native scale, for gfx's surface (architecture.md, Window and Platform code). Sizes are
// in pixels and UIKit's in points, so the view's bounds are converted at its scale: the window's size is the whole
// screen in pixels. The view reports the window's state at each layout, so a change of its bounds is a resize.
//
// The window has focus while UIKit's scene is active, so an incoming call's banner, Control Center or the app switcher,
// which leave the scene in the foreground but inactive, take it. Its safe area is the whole of it, until the view's
// safe-area insets (#1642) give it.

#import <QuartzCore/CAMetalLayer.h>
#import <UIKit/UIKit.h>

#include "platform/ios/ios.h"
#include "platform/platform.h"
#include "cog.h"

#include <math.h>

static UIWindow *window;

// Whether the scene is active: read as the window opens, then as the scene delegate hears it change.
static bool active;

static void report(void) {
    UIView *view = window.rootViewController.view;
    double scale = view.contentScaleFactor;
    CGSize points = view.bounds.size;
    cog_size size = {(int32_t)lround(points.width * scale), (int32_t)lround(points.height * scale)};
    cog_window_report(&(cog_window_state){
        .size = size,
        .focused = active,
        .scale = (float)scale,
        .safe_area = {0, 0, (float)size.w, (float)size.h},
    });
}

// The root view controller's view, backed by a CAMetalLayer.
@interface CogView : UIView
@end

@implementation CogView

+ (Class)layerClass {
    return [CAMetalLayer class];
}

- (void)layoutSubviews {
    [super layoutSubviews];
    if (window) report();
}

@end

@interface CogViewController : UIViewController
@end

@implementation CogViewController

- (void)loadView {
    self.view = [CogView new];
}

@end

const char *cog_ios_open_window(UIWindowScene *scene) {
    UIWindow *made = [[UIWindow alloc] initWithWindowScene:scene];
    if (!made) return "UIKit made no UIWindow";
    made.rootViewController = [CogViewController new];
    UIView *view = made.rootViewController.view;
    // A view backed by a CAMetalLayer draws at scale 1 unless told the screen's.
    view.contentScaleFactor = scene.screen.nativeScale;
    window = made;
    active = scene.activationState == UISceneActivationStateForegroundActive;
    [window makeKeyAndVisible];
    report();
    return nullptr;
}

void *cog_ios_metal_layer(void) {
    return (__bridge void *)window.rootViewController.view.layer;
}

void cog_ios_window_focus(bool focused) {
    active = focused;
    if (window) report();
}
