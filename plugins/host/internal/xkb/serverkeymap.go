package xkb

import (
	"encoding/binary"
	"errors"
)

// The keysyms whose keys a plugin asks ModifiersOf the modifiers of.
const (
	KeysymNumLock Keysym = 0xff7f
	KeysymMetaL   Keysym = 0xffe7
	KeysymMetaR   Keysym = 0xffe8
	KeysymAltL    Keysym = 0xffe9
	KeysymAltR    Keysym = 0xffea
	KeysymSuperL  Keysym = 0xffeb
	KeysymSuperR  Keysym = 0xffec
)

// The parts of a reply to XkbGetMap ReadServerKeymap reads, bits of its
// present field.
const (
	serverKeyTypes    = 1 << 0
	serverKeySyms     = 1 << 1
	serverModifierMap = 1 << 2
	serverParts       = serverKeyTypes | serverKeySyms | serverModifierMap
)

// errServerKeymapShort is what ReadServerKeymap answers for a reply that
// ends before what its header says it holds.
var errServerKeymapShort = errors.New("xkb: the server's keymap ends early")

// ReadServerKeymap reads into k the keymap an X server answers XkbGetMap
// with, its key types, key symbols and modifier map, as SDL reads it through
// Xlib: each type's masks are the real modifiers the server resolved, so k's
// modifiers are the real ones alone, bits 0 to 7, as X11's key events carry
// them, and its layouts are XKB's groups. It reuses k's storage, so that a
// keymap read again into the same k allocates nothing once its storage has
// grown. Its layouts have no names, and its keys answer Repeats false: the
// server repeats keys itself. Where the reply holds less than its header
// says, or names a type it does not hold, k is left empty and the error
// says so.
func (k *Keymap) ReadServerKeymap(reply []byte) error {
	if err := k.readServerKeymap(reply); err != nil {
		k.clear()
		return err
	}
	return nil
}

func (k *Keymap) readServerKeymap(reply []byte) error {
	k.clear()
	k.canonical = realModifiers
	le := binary.LittleEndian
	if len(reply) < 40 {
		return errServerKeymapShort
	}
	if present := le.Uint16(reply[12:]); present&serverParts != serverParts {
		return errors.New("xkb: the server's keymap lacks its types, symbols or modifier map")
	}
	typeCount, firstKeycode, keyCount := int(reply[15]), uint32(reply[17]), int(reply[20])
	modifierMapCount := int(reply[33])
	data := reply[40:]

	for range typeCount {
		if len(data) < 8 {
			return errServerKeymapShort
		}
		entryCount, hasPreserve := uint32(data[5]), data[6] != 0
		k.types = append(k.types, keymapType{mask: uint32(data[0]), levels: uint32(data[4]), firstEntry: uint32(len(k.entries)), entryCount: entryCount})
		size := 8 + 8*int(entryCount)
		if hasPreserve {
			size += 4 * int(entryCount)
		}
		if len(data) < size {
			return errServerKeymapShort
		}
		for entry := range entryCount {
			e := data[8+8*entry:]
			k.entries = append(k.entries, keymapTypeEntry{active: e[0] != 0, mask: uint32(e[1]), level: uint32(e[2])})
		}
		data = data[size:]
	}

	k.firstKeycode = firstKeycode
	for range keyCount {
		if len(data) < 8 {
			return errServerKeymapShort
		}
		groupInfo, width, symCount := data[4], uint32(data[5]), int(le.Uint16(data[6:]))
		if len(data) < 8+4*symCount {
			return errServerKeymapShort
		}
		key := keymapKey{firstGroup: uint32(len(k.groups)), groupCount: groupInfo & 0x0f, redirect: groupInfo >> 4 & 0x03}
		switch groupInfo >> 6 {
		case 1:
			key.outOfRange = rangeClamp
		case 2:
			key.outOfRange = rangeRedirect
		}
		if symCount < int(key.groupCount)*int(width) {
			return errServerKeymapShort
		}
		for group := range uint32(key.groupCount) {
			keyType := uint32(data[group])
			if keyType >= uint32(len(k.types)) || k.types[keyType].levels > width {
				return errors.New("xkb: the server's keymap names a type it does not hold")
			}
			k.groups = append(k.groups, keymapGroup{keyType: keyType, firstKeysym: uint32(len(k.keysyms))})
			for level := range width {
				k.keysyms = append(k.keysyms, Keysym(le.Uint32(data[8+4*(group*width+level):])))
			}
		}
		k.layouts = max(k.layouts, uint32(key.groupCount))
		k.keys = append(k.keys, key)
		data = data[8+4*symCount:]
	}

	if len(data) < 2*modifierMapCount {
		return errServerKeymapShort
	}
	for entry := range modifierMapCount {
		if key := k.key(uint32(data[2*entry])); key != nil {
			key.modifiers = data[2*entry+1]
		}
	}
	k.numLock = k.ModifiersOf(KeysymNumLock)
	return nil
}

// clear empties k, keeping its storage.
func (k *Keymap) clear() {
	*k = Keymap{
		keys:        k.keys[:0],
		groups:      k.groups[:0],
		types:       k.types[:0],
		entries:     k.entries[:0],
		keysyms:     k.keysyms[:0],
		layoutNames: k.layoutNames[:0],
		mappings:    k.mappings[:0],
	}
}

// ModifiersOf answers the real modifiers the modifier map gives the keys
// typing any of keysyms at their first level in the first layout, as SDL
// finds X11's Alt, Super and Num Lock: Mod1 for Alt_L and Alt_R, Mod4 for
// Super_L and Super_R, and Mod2 for Num_Lock in the usual keymaps.
func (k *Keymap) ModifiersOf(keysyms ...Keysym) uint32 {
	var modifiers uint32
	for i := range k.keys {
		key := &k.keys[i]
		if key.modifiers == 0 || key.groupCount == 0 {
			continue
		}
		keysym := k.keysyms[k.groups[key.firstGroup].firstKeysym]
		for _, wanted := range keysyms {
			if keysym == wanted {
				modifiers |= uint32(key.modifiers)
			}
		}
	}
	return modifiers
}
