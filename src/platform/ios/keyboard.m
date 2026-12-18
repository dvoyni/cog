// iOS's keyboard: the window's view reading UIKit's key presses, and a hidden text view adopting UIKeyInput taking the
// on-screen keyboard's text while the game asks for it (api.md, Input; architecture.md, Input and Platform code).
//
// A first responder adopting UIKeyInput brings up the on-screen keyboard, so while text input is off the window's view,
// which adopts none, is the first responder: UIKit gives it each key's presses, and no keyboard shows. On, a hidden view
// of its own adopting UIKeyInput is, as SDL's UIKit backend keeps a hidden text field: the on-screen keyboard shows,
// where no hardware keyboard is attached, and the presses come to that view first. Whichever is the first responder
// reads each press with a UIKey through keys.c; the text view then hands it on up the responder chain to UIKit's text
// system, which types it into the text view, so a key is read before the text it types. Off makes the window's view
// the first responder again, hiding the keyboard; what the keyboard commits as the text view resigns, a composition
// included, is dropped.
//
// The text view keeps no text and adopts no UITextInput, so the keyboard offers it no suggestions or autocorrection,
// which work on the text a view keeps, and what an input method composes stays in the keyboard until it commits it.

#import <UIKit/UIKit.h>

#include "platform/ios/ios.h"
#include "platform/platform.h"

// Whether text input is on, as the last change applied set it.
static bool on;

// The modifiers that change what a key types, which Caps Lock and the keypad's flag do not.
static const UIKeyModifierFlags typing_modifiers =
    UIKeyModifierShift | UIKeyModifierControl | UIKeyModifierAlternate | UIKeyModifierCommand;

// Reads each press with a UIKey, going down, or up, and what a key going down with no modifier types.
static void read_presses(NSSet<UIPress *> *presses, bool down) {
    for (UIPress *press in presses) {
        UIKey *key = press.key;
        if (!key) continue;
        bool unmodified = down && !(key.modifierFlags & typing_modifiers);
        cog_ios_read_press((uint32_t)key.keyCode, down, unmodified ? key.charactersIgnoringModifiers.UTF8String : nullptr);
    }
}

// The window's view reads the presses while it is the first responder, and leaves every other press to the responder
// chain: those the text view has read, on their way to the text system.
@implementation CogView (CogKeys)

- (BOOL)canBecomeFirstResponder {
    return YES;
}

- (void)pressesBegan:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event {
    if (self.isFirstResponder)
        read_presses(presses, true);
    else
        [super pressesBegan:presses withEvent:event];
}

- (void)pressesChanged:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event {
    if (!self.isFirstResponder) [super pressesChanged:presses withEvent:event];
}

- (void)pressesEnded:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event {
    if (self.isFirstResponder)
        read_presses(presses, false);
    else
        [super pressesEnded:presses withEvent:event];
}

- (void)pressesCancelled:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event {
    if (self.isFirstResponder)
        read_presses(presses, false);
    else
        [super pressesCancelled:presses withEvent:event];
}

@end

// The hidden text view, inside the window's view.
@interface CogTextView : UIView <UIKeyInput>
@end

@implementation CogTextView

- (BOOL)canBecomeFirstResponder {
    return YES;
}

// Always, so the keyboard's delete key always deletes, which reads as Backspace.
- (BOOL)hasText {
    return YES;
}

- (void)insertText:(NSString *)text {
    if (on) cog_ios_insert_text(text.UTF8String);
}

- (void)deleteBackward {
    if (on) cog_ios_delete_backward();
}

- (void)pressesBegan:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event {
    read_presses(presses, true);
    [super pressesBegan:presses withEvent:event];
}

- (void)pressesEnded:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event {
    read_presses(presses, false);
    [super pressesEnded:presses withEvent:event];
}

- (void)pressesCancelled:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event {
    read_presses(presses, false);
    [super pressesCancelled:presses withEvent:event];
}

@end

// The text view, made inside the window's view as text input first turns on; the window never closes on iOS.
static CogTextView *text_view;

void cog_ios_take_keys(void) {
    CogView *view = cog_ios_view();
    if (on && !text_view) {
        text_view = [CogTextView new];
        text_view.hidden = YES;
        [view addSubview:text_view];
    }
    UIResponder *responder = on ? text_view : view;
    if (!responder.isFirstResponder) [responder becomeFirstResponder];
}

void cog_ios_apply_text_input(const cog_window_changes *changes) {
    if (!changes->text_input_set) return;
    on = changes->text_input != COG_TEXT_INPUT_OFF;
    // Asked on again, as the game's field is tapped once more, it shows the keyboard the user hid.
    cog_ios_take_keys();
}
