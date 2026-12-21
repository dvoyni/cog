// macOS's keyboard: AppKit's key events read as cog_keys into the input snapshot, and each key's label in the current
// layout (architecture.md, Input and Platform code).
//
// Keys are read by their keyCode, the key's place, through SDL's darwin table, as the main thread takes each event
// from the queue, before AppKit sees it: a key going down or up without ⌘ never reaches sendEvent:, so no responder
// beeps for it, while ⌘Q, ⌘H and the other ⌘ chords still reach the menu. An ISO keyboard gives the key left of 1 and
// the key right of left Shift each other's codes, which are swapped back, as SDL does. A modifier key is read from
// flagsChanged's device-dependent flags, which tell left from right; Caps Lock, whose change macOS sends once per
// toggle, reads pressed and released at once. A down AppKit marks isARepeat is the system's repeat, never a press.
// While text input is on, a key going down kept from AppKit goes to text.m's text input instead, which reads it unless
// the input method takes it.
//
// A key's label is what the current layout types on it with no modifier and no dead key pending, UCKeyTranslate's,
// upper-cased as on its cap where that keeps one character, which the shared input code keeps for the keys a layout
// labels; read as the engine starts and again at each kTISNotifySelectedKeyboardInputSourceChanged, which the main
// run loop delivers as the frame reads AppKit's events.
//
// The tests' keys are made as the keyboard makes them, with NSEvent's constructor, their characters set on their
// CGEvent, and posted to the application's own queue, so they never reach the window server or another application.

#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>
#include <IOKit/hidsystem/IOLLEvent.h>

#include "core/api.h"
#include "platform/builtin/macos/macos.h"
#include "platform/builtin/platform.h"
#include "cog.h"

#include <string.h>

// The key codes of the keyboard's keys, kVK_ANSI_A to kVK_UpArrow.
constexpr uint16_t code_count = 128;

// The code flagsChanged may carry for Caps Lock, as SDL reads it.
constexpr uint16_t code_caps_lock_unknown = 0xFF;

// The cog_key of each key code, by its place, as SDL's darwin table places them; COG_KEY_UNKNOWN for a code it places
// nowhere, or that cog_key has no name for. F13, F14 and F15 are Print Screen, Scroll Lock and Pause, which an Apple
// keyboard prints there, Help is Insert, and the keypad's Clear is Num Lock.
static const cog_key keys_of_codes[code_count] = {
    [kVK_ANSI_A] = COG_KEY_A, [kVK_ANSI_B] = COG_KEY_B, [kVK_ANSI_C] = COG_KEY_C, [kVK_ANSI_D] = COG_KEY_D,
    [kVK_ANSI_E] = COG_KEY_E, [kVK_ANSI_F] = COG_KEY_F, [kVK_ANSI_G] = COG_KEY_G, [kVK_ANSI_H] = COG_KEY_H,
    [kVK_ANSI_I] = COG_KEY_I, [kVK_ANSI_J] = COG_KEY_J, [kVK_ANSI_K] = COG_KEY_K, [kVK_ANSI_L] = COG_KEY_L,
    [kVK_ANSI_M] = COG_KEY_M, [kVK_ANSI_N] = COG_KEY_N, [kVK_ANSI_O] = COG_KEY_O, [kVK_ANSI_P] = COG_KEY_P,
    [kVK_ANSI_Q] = COG_KEY_Q, [kVK_ANSI_R] = COG_KEY_R, [kVK_ANSI_S] = COG_KEY_S, [kVK_ANSI_T] = COG_KEY_T,
    [kVK_ANSI_U] = COG_KEY_U, [kVK_ANSI_V] = COG_KEY_V, [kVK_ANSI_W] = COG_KEY_W, [kVK_ANSI_X] = COG_KEY_X,
    [kVK_ANSI_Y] = COG_KEY_Y, [kVK_ANSI_Z] = COG_KEY_Z,
    [kVK_ANSI_0] = COG_KEY_0, [kVK_ANSI_1] = COG_KEY_1, [kVK_ANSI_2] = COG_KEY_2, [kVK_ANSI_3] = COG_KEY_3,
    [kVK_ANSI_4] = COG_KEY_4, [kVK_ANSI_5] = COG_KEY_5, [kVK_ANSI_6] = COG_KEY_6, [kVK_ANSI_7] = COG_KEY_7,
    [kVK_ANSI_8] = COG_KEY_8, [kVK_ANSI_9] = COG_KEY_9,
    [kVK_F1] = COG_KEY_F1, [kVK_F2] = COG_KEY_F2, [kVK_F3] = COG_KEY_F3, [kVK_F4] = COG_KEY_F4,
    [kVK_F5] = COG_KEY_F5, [kVK_F6] = COG_KEY_F6, [kVK_F7] = COG_KEY_F7, [kVK_F8] = COG_KEY_F8,
    [kVK_F9] = COG_KEY_F9, [kVK_F10] = COG_KEY_F10, [kVK_F11] = COG_KEY_F11, [kVK_F12] = COG_KEY_F12,
    [kVK_Escape] = COG_KEY_ESCAPE, [kVK_Return] = COG_KEY_ENTER, [kVK_Tab] = COG_KEY_TAB,
    [kVK_Delete] = COG_KEY_BACKSPACE, [kVK_Space] = COG_KEY_SPACE,
    [kVK_Help] = COG_KEY_INSERT, [kVK_ForwardDelete] = COG_KEY_DELETE, [kVK_Home] = COG_KEY_HOME,
    [kVK_End] = COG_KEY_END, [kVK_PageUp] = COG_KEY_PAGE_UP, [kVK_PageDown] = COG_KEY_PAGE_DOWN,
    [kVK_LeftArrow] = COG_KEY_LEFT, [kVK_RightArrow] = COG_KEY_RIGHT, [kVK_UpArrow] = COG_KEY_UP,
    [kVK_DownArrow] = COG_KEY_DOWN,
    [kVK_ANSI_Grave] = COG_KEY_GRAVE, [kVK_ANSI_Minus] = COG_KEY_MINUS, [kVK_ANSI_Equal] = COG_KEY_EQUAL,
    [kVK_ANSI_LeftBracket] = COG_KEY_LEFT_BRACKET, [kVK_ANSI_RightBracket] = COG_KEY_RIGHT_BRACKET,
    [kVK_ANSI_Backslash] = COG_KEY_BACKSLASH, [kVK_ISO_Section] = COG_KEY_INTL_BACKSLASH,
    [kVK_ANSI_Semicolon] = COG_KEY_SEMICOLON, [kVK_ANSI_Quote] = COG_KEY_APOSTROPHE,
    [kVK_ANSI_Comma] = COG_KEY_COMMA, [kVK_ANSI_Period] = COG_KEY_PERIOD, [kVK_ANSI_Slash] = COG_KEY_SLASH,
    [kVK_Shift] = COG_KEY_LEFT_SHIFT, [kVK_RightShift] = COG_KEY_RIGHT_SHIFT, [kVK_Control] = COG_KEY_LEFT_CTRL,
    [kVK_RightControl] = COG_KEY_RIGHT_CTRL, [kVK_Option] = COG_KEY_LEFT_ALT, [kVK_RightOption] = COG_KEY_RIGHT_ALT,
    [kVK_Command] = COG_KEY_LEFT_SUPER, [kVK_RightCommand] = COG_KEY_RIGHT_SUPER,
    [kVK_ContextualMenu] = COG_KEY_MENU,
    [kVK_CapsLock] = COG_KEY_CAPS_LOCK, [kVK_ANSI_KeypadClear] = COG_KEY_NUM_LOCK, [kVK_F14] = COG_KEY_SCROLL_LOCK,
    [kVK_F13] = COG_KEY_PRINT_SCREEN, [kVK_F15] = COG_KEY_PAUSE,
    [kVK_ANSI_Keypad0] = COG_KEY_KP_0, [kVK_ANSI_Keypad1] = COG_KEY_KP_1, [kVK_ANSI_Keypad2] = COG_KEY_KP_2,
    [kVK_ANSI_Keypad3] = COG_KEY_KP_3, [kVK_ANSI_Keypad4] = COG_KEY_KP_4, [kVK_ANSI_Keypad5] = COG_KEY_KP_5,
    [kVK_ANSI_Keypad6] = COG_KEY_KP_6, [kVK_ANSI_Keypad7] = COG_KEY_KP_7, [kVK_ANSI_Keypad8] = COG_KEY_KP_8,
    [kVK_ANSI_Keypad9] = COG_KEY_KP_9,
    [kVK_ANSI_KeypadDecimal] = COG_KEY_KP_DECIMAL, [kVK_ANSI_KeypadDivide] = COG_KEY_KP_DIVIDE,
    [kVK_ANSI_KeypadMultiply] = COG_KEY_KP_MULTIPLY, [kVK_ANSI_KeypadMinus] = COG_KEY_KP_SUBTRACT,
    [kVK_ANSI_KeypadPlus] = COG_KEY_KP_ADD, [kVK_ANSI_KeypadEnter] = COG_KEY_KP_ENTER,
};

cog_key cog_macos_key_of_code(uint16_t code, bool iso) {
    if (iso && (code == kVK_ISO_Section || code == kVK_ANSI_Grave)) code = kVK_ISO_Section + kVK_ANSI_Grave - code;
    return code < code_count ? keys_of_codes[code] : COG_KEY_UNKNOWN;
}

bool cog_macos_iso_keyboard(void) {
    return KBGetLayoutType(LMGetKbdType()) == kKeyboardISO;
}

// A modifier key but Caps Lock: its device flag, the other side's, and the flag both sides share.
typedef struct modifier {
    cog_key key;
    uint64_t own, other, either;
} modifier;

static const modifier modifiers[] = {
    {COG_KEY_LEFT_SHIFT, NX_DEVICELSHIFTKEYMASK, NX_DEVICERSHIFTKEYMASK, NX_SHIFTMASK},
    {COG_KEY_RIGHT_SHIFT, NX_DEVICERSHIFTKEYMASK, NX_DEVICELSHIFTKEYMASK, NX_SHIFTMASK},
    {COG_KEY_LEFT_CTRL, NX_DEVICELCTLKEYMASK, NX_DEVICERCTLKEYMASK, NX_CONTROLMASK},
    {COG_KEY_RIGHT_CTRL, NX_DEVICERCTLKEYMASK, NX_DEVICELCTLKEYMASK, NX_CONTROLMASK},
    {COG_KEY_LEFT_ALT, NX_DEVICELALTKEYMASK, NX_DEVICERALTKEYMASK, NX_ALTERNATEMASK},
    {COG_KEY_RIGHT_ALT, NX_DEVICERALTKEYMASK, NX_DEVICELALTKEYMASK, NX_ALTERNATEMASK},
    {COG_KEY_LEFT_SUPER, NX_DEVICELCMDKEYMASK, NX_DEVICERCMDKEYMASK, NX_COMMANDMASK},
    {COG_KEY_RIGHT_SUPER, NX_DEVICERCMDKEYMASK, NX_DEVICELCMDKEYMASK, NX_COMMANDMASK},
};

static const modifier *modifier_of(cog_key key) {
    for (size_t i = 0; i < sizeof modifiers / sizeof *modifiers; i++)
        if (modifiers[i].key == key) return &modifiers[i];
    return nullptr;
}

// By its device flag, unless the flag both sides share says otherwise than the two device flags, as SDL reads them.
static bool held(const modifier *m, uint64_t flags) {
    bool either = flags & m->either;
    return either != ((flags & (m->own | m->other)) != 0) ? either : (flags & m->own) != 0;
}

bool cog_macos_modifier_down(cog_key key, uint64_t flags) {
    const modifier *m = modifier_of(key);
    return m && held(m, flags);
}

// The cog_key of the key of code on the keyboard typed on last, which matters only for the two codes ISO swaps.
static cog_key key_of_code(uint16_t code) {
    bool swapped = code == kVK_ISO_Section || code == kVK_ANSI_Grave;
    return cog_macos_key_of_code(code, swapped && cog_macos_iso_keyboard());
}

void cog_macos_press_key(cog_key key, bool repeat) {
    if (repeat)
        cog_input_key_repeat(key);
    else
        cog_input_key(key, true);
}

bool cog_macos_read_key(NSEvent *event) {
    NSEventType type = event.type;
    if (type != NSEventTypeKeyDown && type != NSEventTypeKeyUp && type != NSEventTypeFlagsChanged) return false;
    uint16_t code = event.keyCode;
    if (type == NSEventTypeFlagsChanged && code == code_caps_lock_unknown) code = kVK_CapsLock;
    cog_key key = key_of_code(code);
    uint64_t flags = event.modifierFlags;
    if (type == NSEventTypeFlagsChanged) {
        const modifier *m = modifier_of(key);
        if (key == COG_KEY_CAPS_LOCK) {
            cog_input_key(key, true);
            cog_input_key(key, false);
        } else if (m) {
            cog_input_key(key, held(m, flags));
        }
        return false;
    }
    bool kept = !(flags & NSEventModifierFlagCommand);
    if (type == NSEventTypeKeyUp)
        cog_input_key(key, false);
    else if (!kept || !cog_macos_type_key(event, key))
        cog_macos_press_key(key, event.ARepeat);
    return kept;
}

// Labels.

// What layout types on the key of code going down, with no modifier and no dead key pending, into label, as
// cog_apple_label_key labels it; left "" where it types nothing.
static void read_label(const UCKeyboardLayout *layout, UInt32 keyboard, uint16_t code, cog_key_label label) {
    UInt32 dead_keys = 0;
    UniChar typed[4];
    UniCharCount length = 0;
    if (UCKeyTranslate(layout, code, kUCKeyActionDown, 0, keyboard, kUCKeyTranslateNoDeadKeysMask, &dead_keys,
                       sizeof typed / sizeof *typed, &length, typed) != noErr ||
        !length)
        return;
    const char *utf8 = [NSString stringWithCharacters:typed length:length].UTF8String;
    if (utf8) cog_apple_label_key(utf8, label);
}

// Records what the current layout types on each key, nothing where it gives no Unicode data.
static void read_labels(void) {
    cog_key_label labels[COG_KEY_COUNT] = {};
    @autoreleasepool {
        TISInputSourceRef source = TISCopyCurrentKeyboardLayoutInputSource();
        CFDataRef data = source ? TISGetInputSourceProperty(source, kTISPropertyUnicodeKeyLayoutData) : nullptr;
        if (data) {
            const UCKeyboardLayout *layout = (const UCKeyboardLayout *)CFDataGetBytePtr(data);
            UInt32 keyboard = LMGetKbdType();
            bool iso = cog_macos_iso_keyboard();
            for (uint16_t code = 0; code < code_count; code++) {
                cog_key key = cog_macos_key_of_code(code, iso);
                if (key != COG_KEY_UNKNOWN) read_label(layout, keyboard, code, labels[key]);
            }
        }
        if (source) CFRelease(source);
    }
    cog_input_labels(labels);
}

// The layout's changes this process was told of, each after its labels were read.
static uint64_t layout_changes;

static void layout_changed(CFNotificationCenterRef, void *, CFNotificationName, const void *, CFDictionaryRef) {
    read_labels();
    layout_changes++;
}

void cog_macos_follow_layout(void) {
    read_labels();
    CFNotificationCenterAddObserver(CFNotificationCenterGetDistributedCenter(), &layout_changes, layout_changed,
                                    kTISNotifySelectedKeyboardInputSourceChanged, nullptr,
                                    CFNotificationSuspensionBehaviorDeliverImmediately);
}

// For tests.

uint64_t cog_macos_layout_changes(void) {
    return layout_changes;
}

// The event of the key of code with flags, repeating where repeat, typing typed, made as the keyboard makes it.
static NSEvent *make_key(cog_macos_key_event type, uint16_t code, uint64_t flags, bool repeat, const char *typed) {
    // Where the key types nothing, NSF35FunctionKey's character, which no key binding names.
    NSString *characters = type == COG_MACOS_FLAGS_CHANGED ? @""
                           : typed                         ? [NSString stringWithUTF8String:typed]
                                                           : @"";
    NSEvent *made = [NSEvent keyEventWithType:(NSEventType)type
                                     location:NSZeroPoint
                                modifierFlags:flags
                                    timestamp:0
                                 windowNumber:cog_macos_window().windowNumber
                                      context:nil
                                   characters:characters
                  charactersIgnoringModifiers:characters
                                    isARepeat:repeat
                                      keyCode:code];
    CGEventRef cg = made.CGEvent;
    if (characters.length) {
        UniChar units[16];
        NSUInteger length = characters.length < 16 ? characters.length : 16;
        [characters getCharacters:units range:NSMakeRange(0, length)];
        CGEventKeyboardSetUnicodeString(cg, length, units);
    }
    return [NSEvent eventWithCGEvent:cg];
}

void cog_macos_post_key(cog_macos_key_event type, uint16_t code, uint64_t flags, bool repeat, const char *typed) {
    @autoreleasepool {
        [NSApp postEvent:make_key(type, code, flags, repeat, typed) atStart:NO];
    }
}

void cog_macos_read_made_key(cog_macos_key_event type, uint16_t code, const char *typed) {
    @autoreleasepool {
        cog_macos_read_key(make_key(type, code, 0, false, typed));
    }
}

bool cog_macos_application_hidden(void) {
    return NSApp.hidden;
}

void cog_macos_unhide(void) {
    [NSApp unhide:nil];
}
