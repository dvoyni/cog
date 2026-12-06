package xkb

import (
	"slices"
	"strconv"
	"strings"
)

// Keysym is an XKB keysym: what a key's level holds, a character or a
// function such as BackSpace or dead_acute.
type Keysym uint32

// NoSymbol is the keysym of a level that holds none.
const NoSymbol Keysym = 0

// The keysyms the keymap reader treats specially, as libxkbcommon does.
const (
	keysymVoidSymbol  Keysym = 0xffffff
	keysymKPSpace     Keysym = 0xff80
	keysymKPTab       Keysym = 0xff89
	keysymKPEnter     Keysym = 0xff8d
	keysymKPMultiply  Keysym = 0xffaa
	keysymKP9         Keysym = 0xffb9
	keysymKPEqual     Keysym = 0xffbd
	keysymBackSpace   Keysym = 0xff08
	keysymClear       Keysym = 0xff0b
	keysymReturn      Keysym = 0xff0d
	keysymEscape      Keysym = 0xff1b
	keysymDelete      Keysym = 0xffff
	keysymNumeric0    Keysym = 0x10081200
	keysymNumeric9    Keysym = 0x10081209
	keysymNumericStar Keysym = 0x1008120a
	keysymNumericPd   Keysym = 0x1008120b
	keysymUnicode     Keysym = 0x01000000
	keysymUnicodeMin  Keysym = 0x01000100
	keysymUnicodeMax  Keysym = 0x0110ffff
	keysymSurrogate0  Keysym = 0x0100d800
	keysymSurrogate1  Keysym = 0x0100dfff
	keysymMax         Keysym = 0x1fffffff
)

// keysymName is a keysym's name, an entry of keysymNames.
type keysymName struct {
	name   string
	keysym Keysym
}

// keysymCodepoint is a legacy keysym's code point, an entry of
// keysymCodepoints.
type keysymCodepoint struct {
	keysym     uint16
	codepoint  uint16
	deprecated bool
}

// keysymCase is a keysym's case mapping, an entry of the case tables: whether
// it has a lower case and an upper case, and the distance to them.
type keysymCase struct {
	lower  bool
	upper  bool
	offset int32
}

// KeysymRune answers the character keysym types, 0 for none, as
// xkb_keysym_to_utf32 does: the control characters of BackSpace, Tab, Return,
// Escape and Delete among them.
func KeysymRune(keysym Keysym) rune {
	switch {
	case keysym >= 0x20 && keysym <= 0x7e, keysym >= 0xa0 && keysym <= 0xff:
		return rune(keysym)
	case keysym == keysymKPSpace:
		return ' '
	case keysym >= keysymBackSpace && keysym <= keysymClear,
		keysym >= keysymKPMultiply && keysym <= keysymKP9,
		keysym == keysymReturn, keysym == keysymEscape, keysym == keysymDelete,
		keysym == keysymKPTab, keysym == keysymKPEnter, keysym == keysymKPEqual:
		return rune(keysym & 0x7f)
	case keysym >= keysymSurrogate0 && keysym <= keysymSurrogate1:
		return 0
	case keysym >= keysymUnicode && keysym <= keysymUnicodeMax:
		return rune(keysym - keysymUnicode)
	case keysym >= keysymNumeric0 && keysym <= keysymNumeric9:
		return rune(keysym-keysymNumeric0) + '0'
	case keysym == keysymNumericStar:
		return '*'
	case keysym == keysymNumericPd:
		return '#'
	}
	if keysym > 0xffff {
		return 0
	}
	i, found := slices.BinarySearchFunc(keysymCodepoints[:], uint16(keysym), func(c keysymCodepoint, keysym uint16) int { return int(c.keysym) - int(keysym) })
	if !found {
		return 0
	}
	return rune(keysymCodepoints[i].codepoint)
}

// runeKeysym answers the keysym of the character r, as xkb_utf32_to_keysym
// does.
func runeKeysym(r rune) Keysym {
	switch {
	case r >= 0x20 && r <= 0x7e, r >= 0xa0 && r <= 0xff:
		return Keysym(r)
	case r >= rune(keysymBackSpace&0x7f) && r <= rune(keysymClear&0x7f),
		r == rune(keysymReturn&0x7f), r == rune(keysymEscape&0x7f):
		return Keysym(r) | 0xff00
	case r == rune(keysymDelete&0x7f):
		return keysymDelete
	case r == 0, r >= 0xd800 && r <= 0xdfff, r > 0x10ffff:
		return NoSymbol
	}
	for _, c := range keysymCodepoints {
		if rune(c.codepoint) == r && !c.deprecated {
			return Keysym(c.keysym)
		}
	}
	return Keysym(r) | keysymUnicode
}

// keysymFromName answers the keysym name names, NoSymbol for none, as
// xkb_keysym_from_name does without its flags: a keysym's name, Uxxxx for a
// code point, 0xXXXXXXXX for a keysym's value, or an XF86_ name read without
// its underscore. The keymap and Compose readers both resolve names with it.
func keysymFromName(name string) Keysym {
	// libxkbcommon reads the name as a C string, so a NUL ends it.
	if end := strings.IndexByte(name, 0); end >= 0 {
		name = name[:end]
	}
	if i, found := slices.BinarySearchFunc(keysymNames[:], name, func(n keysymName, name string) int { return strings.Compare(n.name, name) }); found {
		return keysymNames[i].keysym
	}
	switch {
	case strings.HasPrefix(name, "U"):
		value, ok := keysymHex(name[1:])
		switch {
		case !ok:
			return NoSymbol
		case value > 0xff && value <= 0x10ffff:
			return keysymUnicode + Keysym(value)
		case value <= 0xff:
			return runeKeysym(rune(value))
		}
		return NoSymbol
	case strings.HasPrefix(name, "0x"):
		value, ok := keysymHex(name[2:])
		if !ok || Keysym(value) > keysymMax {
			return NoSymbol
		}
		return Keysym(value)
	case strings.HasPrefix(name, "XF86_"):
		return keysymFromName("XF86" + name[5:])
	}
	return NoSymbol
}

// keysymHex parses the hexadecimal digits of a Uxxxx or 0xXXXX keysym name,
// at most eight.
func keysymHex(digits string) (uint32, bool) {
	if digits == "" || len(digits) > 8 {
		return 0, false
	}
	value, err := strconv.ParseUint(digits, 16, 32)
	return uint32(value), err == nil
}

// keysymCaseOf answers keysym's case mapping, and false for a keysym with
// none.
func keysymCaseOf(keysym Keysym) (keysymCase, bool) {
	switch {
	case keysym <= legacyCaseLast:
		k := uint32(keysym)
		return legacyCaseData[uint32(legacyCaseOffsets1[uint32(legacyCaseOffsets2[k>>legacyCaseShift2])+(k>>legacyCaseShift1)&legacyCaseMask1])+k&legacyCaseMask0], true
	case keysym >= keysymUnicodeMin && keysym <= unicodeCaseLast:
		k := uint32(keysym - keysymUnicode)
		return unicodeCaseData[uint32(unicodeCaseOffsets1[uint32(unicodeCaseOffsets2[k>>unicodeCaseShift2])+(k>>unicodeCaseShift1)&unicodeCaseMask1])+k&unicodeCaseMask0], true
	}
	return keysymCase{}, false
}

// keysymIsLower answers whether keysym is a lower case letter, one with an
// upper case and no lower case, as xkb_keysym_is_lower does.
func keysymIsLower(keysym Keysym) bool {
	c, ok := keysymCaseOf(keysym)
	return ok && c.upper && !c.lower
}

// keysymIsUpperOrTitle answers whether keysym is an upper or title case
// letter, one with a lower case, as xkb_keysym_is_upper_or_title does.
func keysymIsUpperOrTitle(keysym Keysym) bool {
	c, ok := keysymCaseOf(keysym)
	return ok && c.lower
}

// keysymIsModifier answers whether keysym is a modifier's, which a Compose
// sequence passes over, as xkb_keysym_is_modifier does: Shift_L to Hyper_R,
// ISO_Lock to ISO_Level5_Lock, Mode_switch and Num_Lock.
func keysymIsModifier(keysym Keysym) bool {
	return keysym >= 0xffe1 && keysym <= 0xffee ||
		keysym >= 0xfe01 && keysym <= 0xfe13 ||
		keysym == 0xff7e ||
		keysym == 0xff7f
}

// keysymIsKeypad answers whether keysym is one of the keypad's, KP_Space to
// KP_Equal.
func keysymIsKeypad(keysym Keysym) bool {
	return keysym >= keysymKPSpace && keysym <= keysymKPEqual
}
