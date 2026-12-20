// macOS's text input: the content view as an NSTextInputClient, taking the text the text input system commits and the
// composition an input method marks, while the game asks for it (api.md, Input; architecture.md, Input and Platform
// code).
//
// While text input is on, the content view is the window's first responder, and each key going down that the pump
// keeps from AppKit, one without ⌘, goes to it through interpretKeyEvents:, as SDL's AppKit backend hands it. The text
// input system, the layout's dead keys and an input method, calls it back with the text it commits, which joins the
// input snapshot, and the text it marks, the composition, given whole with its selection. The key itself waits, as
// SDL's pending key: insertText: reads it before the text it types, and marking or unmarking text drops it, as does
// text marked before the key came, so a key the input method took is withheld, the Enter that commits a composition
// among them; a key that typed nothing, such as an arrow, is read once interpretKeyEvents: returns. The client keeps no
// text but what is marked, so a replacement range, as the accent picker a held key opens sends, names text cog never
// gave, and is applied as one Backspace before the new text, as SDL applies it. doCommandBySelector:, the text system's
// Return, Backspace, Tab, the arrows and the rest, types nothing, since those are read as keys. The function keys'
// characters, which AppKit puts in Unicode's private-use area from U+F700 to U+F7FF, are never text, as GLFW drops
// them, nor are control characters, which the shared input code drops; U+F8FF, the Apple logo ⌥⇧K types, is.
//
// The candidates go where firstRectForCharacterRange: answers, whatever range it is asked for: the candidate area's
// caret, the height of its line, from window pixels to the screen's points; invalidateCharacterCoordinates tells the
// system as the area moves while a composition is marked, since one starting asks anew.
//
// Off, the default, the window is its own first responder and no key reaches the text input system, so no input
// method swallows a game's keys and nothing is typed. Turning it off commits the marked text, then has the input
// method drop it only where some is marked: discardMarkedText in a window that is not key activates the text input
// system's document and deactivates it again, which held the main thread for seconds on a freshly started macOS
// runner, as the Go engine found (cog#1325). macOS has no on-screen keyboard to show.

#import <AppKit/AppKit.h>

#include "core/core.h"
#include "platform/macos/macos.h"
#include "platform/platform.h"
#include "core/api.h"

static bool on;

// What an input method marks, its composition, and the range of it selected; nil while none is marked.
static NSString *marked;
static NSRange marked_selected;

// The key going down that interpretKeyEvents: is handling, until it is read or withheld; COG_KEY_UNKNOWN for none.
static cog_key pending = COG_KEY_UNKNOWN;
static bool pending_repeat;

// The candidate area last applied, in window pixels, and its caret in from its left edge.
static cog_rect area;
static float caret_x;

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
    unichar *units = core_api->alloc(length * sizeof *units);
    [string getCharacters:units range:NSMakeRange(0, length)];
    NSUInteger kept = 0;
    for (NSUInteger i = 0; i < length; i++)
        if (!is_function_key(units[i])) units[kept++] = units[i];
    const char *utf8 = [NSString stringWithCharacters:units length:kept].UTF8String;
    core_api->free(units);
    if (utf8) cog_input_text(utf8);
}

// The UTF-8 bytes of string's first offset UTF-16 units, offset clamped to its length; each half of a surrogate pair
// counts two, so an offset inside a pair lands inside its character, which the shared input code moves back to its
// start.
static uint32_t utf8_bytes(NSString *string, NSUInteger offset) {
    uint32_t bytes = 0;
    for (NSUInteger i = 0; i < offset && i < string.length; i++) {
        unichar unit = [string characterAtIndex:i];
        bytes += unit < 0x80 ? 1 : unit < 0x800 || (unit >= 0xD800 && unit <= 0xDFFF) ? 2 : 3;
    }
    return bytes;
}

// The composition given to the input snapshot: the marked text with its selection, or "" for none.
static void tell_composition(void) {
    if (!marked) {
        cog_input_composition("", 0, 0);
        return;
    }
    const char *utf8 = marked.UTF8String;
    if (!utf8) return;
    NSUInteger end = marked_selected.location + marked_selected.length;
    cog_input_composition(utf8, utf8_bytes(marked, marked_selected.location), utf8_bytes(marked, end));
}

// The marked text committed as it is, the composition ending; nothing where none is marked.
static void commit_marked(void) {
    if (!marked) return;
    NSString *text = marked;
    marked = nil;
    commit(text);
    tell_composition();
}

// Reads the pending key, if any.
static void read_pending(void) {
    if (pending == COG_KEY_UNKNOWN) return;
    cog_macos_press_key(pending, pending_repeat);
    pending = COG_KEY_UNKNOWN;
}

@interface CogView (CogTextInput) <NSTextInputClient>
@end

@implementation CogView (CogTextInput)

- (BOOL)acceptsFirstResponder {
    return on;
}

- (void)insertText:(id)string replacementRange:(NSRange)replacement {
    if (!on) return;
    read_pending();
    if (replacement.location != NSNotFound) {
        cog_input_key(COG_KEY_BACKSPACE, true);
        cog_input_key(COG_KEY_BACKSPACE, false);
    }
    bool was_marked = marked != nil;
    marked = nil;
    commit(plain(string));
    if (was_marked) tell_composition();
}

- (void)doCommandBySelector:(SEL)selector {
}

- (void)setMarkedText:(id)string selectedRange:(NSRange)selected replacementRange:(NSRange)replacement {
    if (!on) return;
    pending = COG_KEY_UNKNOWN;
    NSString *text = plain(string);
    marked = text.length ? [text copy] : nil;
    marked_selected = selected;
    tell_composition();
}

// The marked text accepted as it is.
- (void)unmarkText {
    if (!marked) return;
    pending = COG_KEY_UNKNOWN;
    commit_marked();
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

// The candidate area's caret on the screen, the height of its line, whatever range is asked for.
- (NSRect)firstRectForCharacterRange:(NSRange)range actualRange:(NSRangePointer)actual {
    if (actual) *actual = range;
    double scale = self.window.backingScaleFactor;
    double height = self.bounds.size.height;
    NSRect caret = NSMakeRect((area.x + caret_x) / scale, height - (area.y + area.h) / scale, 0, area.h / scale);
    return [self.window convertRectToScreen:[self convertRect:caret toView:nil]];
}

@end

void cog_macos_apply_text_input(const cog_window_changes *changes) {
    NSWindow *window = cog_macos_window();
    NSView *view = window.contentView;
    if (changes->text_input_area_set) {
        area = changes->text_input_area;
        caret_x = changes->text_input_caret_x;
        if (marked) [view.inputContext invalidateCharacterCoordinates];
    }
    // macOS has no kinds: only on or off counts.
    bool asked = changes->text_input != COG_TEXT_INPUT_OFF;
    if (!changes->text_input_set || asked == on) return;
    if (asked) {
        on = true;
        [window makeFirstResponder:view];
        return;
    }
    bool was_marked = marked != nil;
    commit_marked();
    on = false;
    if (was_marked) {
        discards++;
        [view.inputContext discardMarkedText];
    }
    [window makeFirstResponder:nil];
}

bool cog_macos_type_key(NSEvent *event, cog_key key) {
    if (!on) return false;
    pending = marked ? COG_KEY_UNKNOWN : key;
    pending_repeat = event.ARepeat;
    [cog_macos_window().contentView interpretKeyEvents:@[ event ]];
    read_pending();
    return true;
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
    cog_macos_replace_text(utf8, attributed, NSNotFound, 0);
}

void cog_macos_replace_text(const char *utf8, bool attributed, uint64_t location, uint64_t length) {
    @autoreleasepool {
        NSString *string = [NSString stringWithUTF8String:utf8];
        id text = attributed ? [[NSAttributedString alloc] initWithString:string] : string;
        [view() insertText:text replacementRange:NSMakeRange(location, length)];
    }
}

void cog_macos_mark_text(const char *utf8, uint64_t location, uint64_t length) {
    @autoreleasepool {
        NSString *string = [NSString stringWithUTF8String:utf8];
        [view() setMarkedText:string
                selectedRange:NSMakeRange(location, length)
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

// A rectangle's x, y, width and height into out.
static void copy_rect(NSRect rect, double out[4]) {
    out[0] = rect.origin.x;
    out[1] = rect.origin.y;
    out[2] = rect.size.width;
    out[3] = rect.size.height;
}

void cog_macos_first_rect(double out[4]) {
    copy_rect([view() firstRectForCharacterRange:NSMakeRange(0, 0) actualRange:nullptr], out);
}

void cog_macos_content_on_screen(double out[4]) {
    NSWindow *window = cog_macos_window();
    copy_rect([window contentRectForFrameRect:window.frame], out);
}
