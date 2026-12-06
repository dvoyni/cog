package xkb

import (
	"slices"
	"strconv"
	"strings"
)

// composeKeysymName is a keysym name and the keysym it names.
type composeKeysymName struct {
	name   string
	keysym uint32
}

// composeKeysymMax is the largest keysym, XKB_KEYSYM_MAX.
const composeKeysymMax = 0x1fffffff

// composeKeysymUnicodeOffset is added to a Unicode code point to make its
// keysym, XKB_KEYSYM_UNICODE_OFFSET.
const composeKeysymUnicodeOffset = 0x01000000

// composeKeysymFromName answers the keysym a Compose file's name stands for, as
// libxkbcommon's xkb_keysym_from_name does without its case-insensitive flag:
// a name of composeKeysymNames, a code point as U and up to eight hex digits, a
// keysym as 0x and up to eight hex digits, or an XF86_ name read without its
// underscore. It answers 0, NoSymbol, for anything else.
func composeKeysymFromName(name string) uint32 {
	// libxkbcommon reads the name as a C string, so a NUL ends it.
	if end := strings.IndexByte(name, 0); end >= 0 {
		name = name[:end]
	}
	index, found := slices.BinarySearchFunc(composeKeysymNames[:], name, func(n composeKeysymName, name string) int {
		return strings.Compare(n.name, name)
	})
	if found {
		return composeKeysymNames[index].keysym
	}
	switch {
	case strings.HasPrefix(name, "U"):
		codePoint, ok := composeKeysymHex(name[1:])
		switch {
		case !ok || codePoint > 0x10ffff:
			return 0
		case codePoint > 0xff:
			return composeKeysymUnicodeOffset + codePoint
		}
		return composeLatin1Keysym(codePoint)
	case strings.HasPrefix(name, "0x"):
		keysym, ok := composeKeysymHex(name[2:])
		if !ok || keysym > composeKeysymMax {
			return 0
		}
		return keysym
	case strings.HasPrefix(name, "XF86_"):
		return composeKeysymFromName("XF86" + name[5:])
	}
	return 0
}

// composeKeysymHex reads digits as one to eight hex digits and nothing else.
func composeKeysymHex(digits string) (uint32, bool) {
	if len(digits) == 0 || len(digits) > 8 {
		return 0, false
	}
	value, err := strconv.ParseUint(digits, 16, 32)
	return uint32(value), err == nil
}

// composeLatin1Keysym answers the keysym of a code point up to U+00FF, as
// libxkbcommon's xkb_utf32_to_keysym does: Latin-1's printable characters are
// their own keysyms, the control characters with a key of their own are those
// keys, NUL is NoSymbol and the other control characters are Unicode keysyms.
func composeLatin1Keysym(codePoint uint32) uint32 {
	switch {
	case codePoint >= 0x20 && codePoint <= 0x7e, codePoint >= 0xa0 && codePoint <= 0xff:
		return codePoint
	case codePoint >= 0x08 && codePoint <= 0x0b, codePoint == 0x0d, codePoint == 0x1b:
		return codePoint | 0xff00 // BackSpace, Tab, Linefeed, Clear, Return, Escape
	case codePoint == 0x7f:
		return 0xffff // Delete
	case codePoint == 0:
		return 0
	}
	return composeKeysymUnicodeOffset + codePoint
}

// composeKeysymIsModifier reports whether a keysym is a modifier's, which a
// Compose sequence passes over, as libxkbcommon's xkb_keysym_is_modifier does:
// Shift_L to Hyper_R, ISO_Lock to ISO_Level5_Lock, Mode_switch and Num_Lock.
func composeKeysymIsModifier(keysym uint32) bool {
	return (keysym >= 0xffe1 && keysym <= 0xffee) ||
		(keysym >= 0xfe01 && keysym <= 0xfe13) ||
		keysym == 0xff7e ||
		keysym == 0xff7f
}
