// iOS's keyboard: the window's view reading UIKit's key presses, and a hidden UITextField taking the on-screen
// keyboard's text and composition while the game asks for it (api.md, Input; architecture.md, Input and Platform code).
//
// A first responder adopting UIKeyInput brings up the on-screen keyboard, so while text input is off the window's
// view, which adopts none, is the first responder: UIKit gives it each key's presses, and no keyboard shows. On, a
// hidden UITextField inside it is, as SDL's UIKit backend keeps one, since Apple offers only a few keyboards and
// languages to a view adopting UIKeyInput alone: the on-screen keyboard shows, where no hardware keyboard is
// attached, and the presses come to the field first. Whichever is the first responder reads each press with a UIKey
// through keys.c; the field then hands it on up the responder chain to UIKit's text system, which types it into the
// field, so a key is read before the text it types.
//
// At each change of the field's text, keys.c is handed it with its marked text and selection: the composition while
// text is marked, else the edit since it was last told. Each kind, on turning on included, empties the field and sets
// its keyboard type and secure entry, with autocorrection, spell checking and autocapitalization off; UIKit reads them
// as the field becomes the first responder, so a change of kind while on has it resign and become it again. Off
// commits the marked text, then makes the window's view the first responder again, hiding the keyboard.

#import <UIKit/UIKit.h>

#include "platform/builtin/ios/ios.h"
#include "platform/builtin/platform.h"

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
// chain: those the field has read, on their way to the text system.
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

// The hidden text field, inside the window's view, its own delegate for Return.
@interface CogTextField : UITextField <UITextFieldDelegate>
@end

// Hands keys.c the field's text, its marked text and the selection from the marked text's start.
static void hand_edit(UITextField *field) {
    UITextRange *marked = field.markedTextRange;
    if (!marked || marked.empty) {
        cog_ios_field_edited(field.text.UTF8String, nullptr, 0, 0);
        return;
    }
    UITextRange *selected = field.selectedTextRange;
    NSInteger start = [field offsetFromPosition:marked.start toPosition:selected.start];
    NSInteger end = [field offsetFromPosition:marked.start toPosition:selected.end];
    cog_ios_field_edited(field.text.UTF8String, [field textInRange:marked].UTF8String, (uint32_t)MAX(start, 0),
                         (uint32_t)MAX(end, 0));
}

@implementation CogTextField

- (instancetype)init {
    self = [super init];
    self.hidden = YES;
    self.delegate = self;
    self.autocorrectionType = UITextAutocorrectionTypeNo;
    self.spellCheckingType = UITextSpellCheckingTypeNo;
    self.autocapitalizationType = UITextAutocapitalizationTypeNone;
    [self addTarget:self action:@selector(edited) forControlEvents:UIControlEventEditingChanged];
    return self;
}

- (void)edited {
    hand_edit(self);
}

// The keyboard's Return, which types nothing into a field of one line.
- (BOOL)textFieldShouldReturn:(UITextField *)field {
    cog_ios_insert_text("\n");
    return NO;
}

// The keyboard's delete key with nothing to delete, which changes no text, still reads as Backspace.
- (void)deleteBackward {
    if (!self.hasText) cog_ios_delete_backward();
    [super deleteBackward];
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

// The field, made inside the window's view as text input first turns on; the window never closes on iOS.
static CogTextField *field;

// Text input's kind, as the last change applied set it.
static cog_text_input kind;

void cog_ios_take_keys(void) {
    UIResponder *responder = kind != COG_TEXT_INPUT_OFF ? field : cog_ios_view();
    if (!responder.isFirstResponder) [responder becomeFirstResponder];
}

// Commits the field's marked text, read as the edit it makes.
static void commit_marked(void) {
    if (!field.markedTextRange) return;
    [field unmarkText];
    hand_edit(field);
}

void cog_ios_apply_text_input(const cog_window_changes *changes) {
    if (!changes->text_input_set) return;
    cog_text_input was = kind;
    kind = changes->text_input;
    if (kind != was) {
        commit_marked();
        if (kind != COG_TEXT_INPUT_OFF) {
            if (!field) {
                field = [CogTextField new];
                [cog_ios_view() addSubview:field];
            }
            // Emptied for each kind, which a secure field would empty as it is edited again.
            field.text = @"";
            cog_ios_field_emptied();
            cog_ios_text_traits traits = cog_ios_text_traits_of(kind);
            field.keyboardType = (UIKeyboardType)traits.keyboard_type;
            field.secureTextEntry = traits.secure;
            [field resignFirstResponder];
        }
    }
    // Asked on again, as the game's field is tapped once more, it shows the keyboard the user hid.
    cog_ios_take_keys();
}
