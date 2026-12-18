// macOS's text input: the content view as an NSTextInputClient, taking the text the text input system commits while
// the game asks for it (api.md, Input; architecture.md, Input and Platform code).
//
// While text input is on, the content view is the window's first responder, and each key going down that the pump
// keeps from AppKit, one without ⌘, goes to it through interpretKeyEvents: besides being read as a key, as the Go
// engine's AppKit host did. The text input system, the layout's dead keys and an input method, calls it back with the
// text it commits, which joins the input snapshot. The client keeps no text and draws no composition: what an input
// method marks is kept only for unmarkText to commit, and doCommandBySelector:, the text system's Return, Backspace,
// Tab, the arrows and the rest, types nothing, since those are read as keys. The function keys' characters, which
// AppKit puts in Unicode's private-use area from U+F700 to U+F7FF, are never text, as GLFW drops them, nor are control
// characters, which the shared input code drops; U+F8FF, the Apple logo ⌥⇧K types, is.
//
// Off, the default, the window is its own first responder and no key reaches the text input system, so no input
// method swallows a game's keys and nothing is typed. Turning it off drops a composition only where one is marked:
// discardMarkedText in a window that is not key activates the text input system's document and deactivates it again,
// which held the main thread for seconds on a freshly started macOS runner, as the Go engine found (cog#1325). macOS
// has no on-screen keyboard to show.

#import <AppKit/AppKit.h>

#include "core/core.h"
#include "platform/macos/macos.h"
#include "platform/platform.h"

static bool on;

// What an input method marks, its composition, and the range of it selected; nil while none is marked.
static NSString *marked;
static NSRange marked_selected;

// The discardMarkedText calls turning text input off made, for tests.
static uint32_t discards;

// Whether unit, a UTF-16 code unit, is a function key's character.
static bool is_function_key(unichar unit) {
    return unit >= 0xF700 && unit <= 0xF7FF;
}

// The text input system's text, an NSString or an NSAttributedString, as an NSString.
static NSString *plain(id string) {
    return [string isKindOfClass:[NSAttributedString class]] ? ((NSAttributedString *)string).string : string;
}

// Commits string's text into the input snapshot, without its function keys' characters.
static void commit(NSString *string) {
    NSUInteger length = string.length;
    if (!length) return;
    unichar *units = cog_alloc(length * sizeof *units);
    [string getCharacters:units range:NSMakeRange(0, length)];
    NSUInteger kept = 0;
    for (NSUInteger i = 0; i < length; i++)
        if (!is_function_key(units[i])) units[kept++] = units[i];
    const char *utf8 = [NSString stringWithCharacters:units length:kept].UTF8String;
    cog_free(units);
    if (utf8) cog_input_text(utf8);
}

@interface CogView (CogTextInput) <NSTextInputClient>
@end

@implementation CogView (CogTextInput)

- (BOOL)acceptsFirstResponder {
    return on;
}

- (void)insertText:(id)string replacementRange:(NSRange)replacement {
    if (!on) return;
    marked = nil;
    commit(plain(string));
}

- (void)doCommandBySelector:(SEL)selector {
}

- (void)setMarkedText:(id)string selectedRange:(NSRange)selected replacementRange:(NSRange)replacement {
    if (!on) return;
    NSString *text = plain(string);
    marked = text.length ? [text copy] : nil;
    marked_selected = selected;
}

// The marked text accepted as it is.
- (void)unmarkText {
    commit(marked);
    marked = nil;
}

- (BOOL)hasMarkedText {
    return marked != nil;
}

- (NSRange)markedRange {
    return marked ? NSMakeRange(0, marked.length) : NSMakeRange(NSNotFound, 0);
}

- (NSRange)selectedRange {
    return marked ? marked_selected : NSMakeRange(0, 0);
}

- (NSArray<NSAttributedStringKey> *)validAttributesForMarkedText {
    return [NSArray array];
}

- (NSAttributedString *)attributedSubstringForProposedRange:(NSRange)range actualRange:(NSRangePointer)actual {
    return nil;
}

- (NSUInteger)characterIndexForPoint:(NSPoint)point {
    return NSNotFound;
}

// The content's bottom left corner on the screen, where an input method's candidates go until the UI library's text
// fields place them.
- (NSRect)firstRectForCharacterRange:(NSRange)range actualRange:(NSRangePointer)actual {
    if (actual) *actual = range;
    return [self.window convertRectToScreen:[self convertRect:NSMakeRect(0, 0, 0, 0) toView:nil]];
}

@end

void cog_macos_apply_text_input(const cog_window_changes *changes) {
    // macOS has no kinds: only on or off counts.
    bool asked = changes->text_input != COG_TEXT_INPUT_OFF;
    if (!changes->text_input_set || asked == on) return;
    on = asked;
    NSWindow *window = cog_macos_window();
    NSView *view = window.contentView;
    if (on) {
        [window makeFirstResponder:view];
        return;
    }
    if (marked) {
        marked = nil;
        discards++;
        [view.inputContext discardMarkedText];
    }
    [window makeFirstResponder:nil];
}

void cog_macos_type_key(NSEvent *event) {
    if (on) [cog_macos_window().contentView interpretKeyEvents:@[ event ]];
}

// For tests.

static CogView *view(void) {
    return (CogView *)cog_macos_window().contentView;
}

bool cog_macos_text_view_responds(void) {
    NSWindow *window = cog_macos_window();
    return window && window.firstResponder == window.contentView;
}

void cog_macos_insert_text(const char *utf8, bool attributed) {
    @autoreleasepool {
        NSString *string = [NSString stringWithUTF8String:utf8];
        id text = attributed ? [[NSAttributedString alloc] initWithString:string] : string;
        [view() insertText:text replacementRange:NSMakeRange(NSNotFound, 0)];
    }
}

void cog_macos_mark_text(const char *utf8) {
    @autoreleasepool {
        NSString *string = [NSString stringWithUTF8String:utf8];
        [view() setMarkedText:string
                selectedRange:NSMakeRange(string.length, 0)
             replacementRange:NSMakeRange(NSNotFound, 0)];
    }
}

void cog_macos_unmark_text(void) {
    [view() unmarkText];
}

bool cog_macos_has_marked_text(void) {
    return [view() hasMarkedText];
}

uint32_t cog_macos_marked_text_discards(void) {
    return discards;
}
