// Gamepads on macOS and iOS: the GameController framework's controllers with an extended gamepad profile, handed to
// the shared slots through platform.h's backend interface (architecture.md, Input and Platform code; platform.h).
//
// The framework maps Xbox, PlayStation, Switch Pro and MFi pads to the extended gamepad profile itself, and cog maps
// the profile to the standard layout: A, B, X and Y by position, Options, Menu and Home as back, start and guide, the
// sticks' Y flipped to +Y down. Each element's own change handler records its change as it comes, with the value it
// changed to, so a press shorter than a frame is not lost; an optional element a pad lacks has no handler and reads 0.
// The framework calls the handlers on the controller's handler queue, the main queue, which the main thread's run loop
// serves as it reads the system's events.
//
// iOS tells of no pad that comes or goes while the app is in the background, so as the scene comes back the pads the
// framework no longer lists are disconnected and those it lists connected, at the first update after the resume.
//
// Rumble plays on the controller's haptics, as SDL's MFi driver does: a continuous haptic event for the duration on
// the left handle's engine for the low-frequency motor and on the right handle's for the high. A pad without haptics
// has no motors.

#import <CoreHaptics/CoreHaptics.h>
#import <GameController/GameController.h>
#if TARGET_OS_IOS
#import <UIKit/UIKit.h>
#endif

#include "core/api.h"
#include "platform/builtin/platform.h"
#include "cog.h"

#include <stdio.h>

// A connected controller, the device its slot's rumble is handed. Its motors are the low- and high-frequency ones.
@interface CogGamepad : NSObject {
  @public
    GCController *controller;
    uint32_t slot; // COG_GAMEPAD_COUNT once disconnected
    CHHapticEngine *engines[2];               // nil until the motor first rumbles
    id<CHHapticPatternPlayer> players[2];     // the rumble playing, or nil
}
@end

@implementation CogGamepad
@end

static CogGamepad *pads[COG_GAMEPAD_COUNT]; // by slot
// While started: the connection's, the disconnection's and, on iOS, the scene's return from the background.
static id observers[3];

// The pad's slot, COG_GAMEPAD_COUNT once it has been disconnected: a handler queued before its disconnection runs
// after it.
static uint32_t slot_of(CogGamepad *pad) {
    return pad ? pad->slot : COG_GAMEPAD_COUNT;
}

static void record_button(CogGamepad *pad, cog_gamepad_button button, bool down) {
    uint32_t slot = slot_of(pad);
    if (slot < COG_GAMEPAD_COUNT) cog_input_gamepad_button(slot, button, down);
}

static void record_axis(CogGamepad *pad, cog_gamepad_axis axis, float value) {
    uint32_t slot = slot_of(pad);
    if (slot < COG_GAMEPAD_COUNT) cog_input_gamepad_axis(slot, axis, value);
}

// Sets the handlers recording each of the pad's elements, with each one's state as it is now, or with on false clears
// them.
static void follow(CogGamepad *pad, bool on) {
    GCExtendedGamepad *profile = pad->controller.extendedGamepad;
    GCControllerButtonInput *buttons[COG_GAMEPAD_BUTTON_COUNT] = {
        [COG_GAMEPAD_SOUTH] = profile.buttonA,
        [COG_GAMEPAD_EAST] = profile.buttonB,
        [COG_GAMEPAD_WEST] = profile.buttonX,
        [COG_GAMEPAD_NORTH] = profile.buttonY,
        [COG_GAMEPAD_LEFT_SHOULDER] = profile.leftShoulder,
        [COG_GAMEPAD_RIGHT_SHOULDER] = profile.rightShoulder,
        [COG_GAMEPAD_LEFT_STICK] = profile.leftThumbstickButton,
        [COG_GAMEPAD_RIGHT_STICK] = profile.rightThumbstickButton,
        [COG_GAMEPAD_BACK] = profile.buttonOptions,
        [COG_GAMEPAD_START] = profile.buttonMenu,
        [COG_GAMEPAD_GUIDE] = profile.buttonHome,
        [COG_GAMEPAD_DPAD_UP] = profile.dpad.up,
        [COG_GAMEPAD_DPAD_DOWN] = profile.dpad.down,
        [COG_GAMEPAD_DPAD_LEFT] = profile.dpad.left,
        [COG_GAMEPAD_DPAD_RIGHT] = profile.dpad.right,
    };
    GCControllerDirectionPad *sticks[2] = {profile.leftThumbstick, profile.rightThumbstick};
    GCControllerButtonInput *triggers[2] = {profile.leftTrigger, profile.rightTrigger};
    __weak CogGamepad *weak = pad;
    for (uint32_t i = 0; i < COG_GAMEPAD_BUTTON_COUNT; i++) {
        cog_gamepad_button button = i;
        buttons[i].valueChangedHandler = on ? ^(GCControllerButtonInput *, float, BOOL pressed) {
          record_button(weak, button, pressed);
        } : nil;
        if (on) record_button(pad, button, buttons[i].pressed);
    }
    for (uint32_t i = 0; i < 2; i++) {
        cog_gamepad_axis x = i ? COG_GAMEPAD_RIGHT_X : COG_GAMEPAD_LEFT_X, y = x + 1;
        sticks[i].valueChangedHandler = on ? ^(GCControllerDirectionPad *, float x_value, float y_value) {
          record_axis(weak, x, x_value);
          record_axis(weak, y, -y_value);
        } : nil;
        cog_gamepad_axis trigger = i ? COG_GAMEPAD_RIGHT_TRIGGER : COG_GAMEPAD_LEFT_TRIGGER;
        triggers[i].valueChangedHandler = on ? ^(GCControllerButtonInput *, float value, BOOL) {
          record_axis(weak, trigger, value);
        } : nil;
        if (!on) continue;
        record_axis(pad, x, sticks[i].xAxis.value);
        record_axis(pad, y, -sticks[i].yAxis.value);
        record_axis(pad, trigger, triggers[i].value);
    }
}

// Plays strength on the pad's motor, its handle's engine made and started where it is not, for seconds, ending what
// it played before.
static void play(CogGamepad *pad, uint32_t motor, float strength, float seconds) {
    [pad->players[motor] stopAtTime:CHHapticTimeImmediate error:nil];
    pad->players[motor] = nil;
    if (strength <= 0 || seconds <= 0) return;
    if (!pad->engines[motor]) {
        GCHapticsLocality locality = motor ? GCHapticsLocalityRightHandle : GCHapticsLocalityLeftHandle;
        pad->engines[motor] = [pad->controller.haptics createEngineWithLocality:locality];
        if (!pad->engines[motor]) return; // a pad without that handle's motor
    }
    NSError *error = nil;
    CHHapticEventParameter *intensity =
        [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity value:strength];
    CHHapticEvent *event = [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous
                                                         parameters:@[ intensity ]
                                                       relativeTime:0
                                                           duration:seconds];
    CHHapticPattern *pattern = [[CHHapticPattern alloc] initWithEvents:@[ event ] parameters:@[] error:&error];
    // Starting a running engine does nothing, and restarts one the system stopped.
    id<CHHapticPatternPlayer> player =
        pattern && [pad->engines[motor] startAndReturnError:&error]
            ? [pad->engines[motor] createPlayerWithPattern:pattern error:&error]
            : nil;
    if (player && [player startAtTime:CHHapticTimeImmediate error:&error])
        pad->players[motor] = player;
    else
        core_api->fail_later("gamepad %s: its rumble does not play: %s", pad->controller.vendorName.UTF8String ?: "",
                       error.localizedDescription.UTF8String ?: "no reason given");
}

// The slot's backend rumble, for a controller with haptics.
static void rumble(void *device, float low, float high, float seconds) {
    CogGamepad *pad = (__bridge CogGamepad *)device;
    play(pad, 0, low, seconds);
    play(pad, 1, high, seconds);
}

// The connected pad of controller, or nil.
static CogGamepad *pad_of(GCController *controller) {
    for (uint32_t i = 0; i < COG_GAMEPAD_COUNT; i++)
        if (pads[i] && pads[i]->controller == controller) return pads[i];
    return nil;
}

// The controller's family: the framework tells no vendor or product but a category, such as "DualSense" or "Switch Pro
// Controller", read as a name, before the vendor's name.
static cog_gamepad_family find_family(GCController *controller) {
    cog_gamepad_family family = cog_gamepad_find_family(0, 0, controller.productCategory.UTF8String ?: "");
    if (family != COG_GAMEPAD_FAMILY_UNKNOWN) return family;
    return cog_gamepad_find_family(0, 0, controller.vendorName.UTF8String ?: "");
}

uint32_t cog_apple_gamepad_connect(void *given) {
    GCController *controller = (__bridge GCController *)given;
    if (!controller.extendedGamepad || pad_of(controller)) return COG_GAMEPAD_COUNT;
    CogGamepad *pad = [CogGamepad new];
    pad->controller = controller;
    pad->slot = cog_input_gamepad_connect(controller.vendorName.UTF8String, find_family(controller),
                                          controller.haptics ? rumble : nullptr, (__bridge void *)pad);
    if (pad->slot == COG_GAMEPAD_COUNT) return COG_GAMEPAD_COUNT;
    pads[pad->slot] = pad;
    follow(pad, true);
    return pad->slot;
}

// Connects the framework's controllers present and left out, while slots are free.
static void connect_present(void) {
    for (GCController *controller in GCController.controllers) cog_apple_gamepad_connect((__bridge void *)controller);
}

// Frees the pad's slot, its handlers and rumble ended.
static void disconnect(CogGamepad *pad) {
    uint32_t slot = pad->slot;
    follow(pad, false);
    for (uint32_t motor = 0; motor < 2; motor++) {
        [pad->players[motor] stopAtTime:CHHapticTimeImmediate error:nil];
        [pad->engines[motor] stopWithCompletionHandler:nil];
    }
    pad->slot = COG_GAMEPAD_COUNT;
    pads[slot] = nil;
    cog_input_gamepad_disconnect(slot);
}

void cog_apple_gamepad_disconnect(void *given) {
    CogGamepad *pad = pad_of((__bridge GCController *)given);
    if (!pad) return;
    disconnect(pad);
    if (observers[0]) connect_present();
}

#if TARGET_OS_IOS
// The pads that came or went while the app was in the background: those the framework no longer lists disconnected,
// then those it lists connected.
static void follow_changes_while_away(void) {
    NSArray<GCController *> *present = GCController.controllers;
    for (uint32_t i = 0; i < COG_GAMEPAD_COUNT; i++)
        if (pads[i] && ![present containsObject:pads[i]->controller]) disconnect(pads[i]);
    connect_present();
}
#endif

void cog_apple_gamepads_start(void) {
    NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
    observers[0] = [center addObserverForName:GCControllerDidConnectNotification
                                       object:nil
                                        queue:NSOperationQueue.mainQueue
                                   usingBlock:^(NSNotification *note) {
                                     cog_apple_gamepad_connect((__bridge void *)note.object);
                                   }];
    observers[1] = [center addObserverForName:GCControllerDidDisconnectNotification
                                       object:nil
                                        queue:NSOperationQueue.mainQueue
                                   usingBlock:^(NSNotification *note) {
                                     cog_apple_gamepad_disconnect((__bridge void *)note.object);
                                   }];
#if TARGET_OS_IOS
    observers[2] = [center addObserverForName:UISceneWillEnterForegroundNotification
                                       object:nil
                                        queue:NSOperationQueue.mainQueue
                                   usingBlock:^(NSNotification *) {
                                     follow_changes_while_away();
                                   }];
#endif
    connect_present();
}

void cog_apple_gamepads_stop(void) {
    for (uint32_t i = 0; i < sizeof observers / sizeof observers[0]; i++) {
        if (observers[i]) [NSNotificationCenter.defaultCenter removeObserver:observers[i]];
        observers[i] = nil;
    }
    for (uint32_t i = 0; i < COG_GAMEPAD_COUNT; i++)
        if (pads[i]) disconnect(pads[i]);
}

void *cog_apple_make_gamepad(void) {
    return (__bridge_retained void *)[GCController controllerWithExtendedGamepad];
}

void cog_apple_free_gamepad(void *controller) {
    (void)(__bridge_transfer GCController *)controller;
}

// Serves the main queue until what was queued on it before this call has run.
static void serve_main_queue(void) {
    __block bool served = false;
    dispatch_async(dispatch_get_main_queue(), ^{
      served = true;
    });
    while (!served) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 1, true);
}

void cog_apple_set_gamepad_element(void *controller, const char *element, float x, float y) {
    GCExtendedGamepad *profile = ((__bridge GCController *)controller).extendedGamepad;
    id input = [profile valueForKey:[NSString stringWithUTF8String:element]];
    if ([input isKindOfClass:GCControllerDirectionPad.class])
        [(GCControllerDirectionPad *)input setValueForXAxis:x yAxis:y];
    else
        [(GCControllerButtonInput *)input setValue:x];
    serve_main_queue();
}

#if TARGET_OS_IOS
void cog_apple_post_scene_return(void) {
    [NSNotificationCenter.defaultCenter postNotificationName:UISceneWillEnterForegroundNotification object:nil];
    serve_main_queue();
}
#endif

void *cog_apple_present_gamepad(void) {
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0, true);
    for (GCController *controller in GCController.controllers)
        if (controller.extendedGamepad) return (__bridge void *)controller;
    return nullptr;
}

void cog_apple_gamepad_vendor(void *controller, char *vendor, size_t size) {
    const char *name = ((__bridge GCController *)controller).vendorName.UTF8String;
    snprintf(vendor, size, "%s", name ? name : "");
}
