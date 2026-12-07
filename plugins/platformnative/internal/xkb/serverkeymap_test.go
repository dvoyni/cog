package xkb

import (
	"encoding/binary"
	"testing"
)

// serverType is a key type as an XkbGetMap reply holds it, with each entry's
// mask, level and whether it is active.
type serverType struct {
	mask    uint8
	levels  uint8
	entries [][3]uint8 // mask, level, active
}

// serverKey is a key as an XkbGetMap reply holds it: its types by group, its
// group info and its symbols, width by width.
type serverKey struct {
	types     [4]uint8
	groupInfo uint8
	width     uint8
	syms      []Keysym
}

// serverKeymapReply answers the reply an X server answers XkbGetMap with
// for types, keys from firstKeycode and the modifier map's entries, keycode
// and modifiers.
func serverKeymapReply(types []serverType, firstKeycode uint8, keys []serverKey, modifierMap [][2]uint8) []byte {
	le := binary.LittleEndian
	reply := make([]byte, 40)
	reply[0] = 1
	reply[10], reply[11] = firstKeycode, firstKeycode+uint8(len(keys))-1
	le.PutUint16(reply[12:], 7)
	reply[15], reply[16] = uint8(len(types)), uint8(len(types))
	reply[17], reply[20] = firstKeycode, uint8(len(keys))
	reply[31], reply[32], reply[33] = firstKeycode, uint8(len(keys)), uint8(len(modifierMap))
	for _, t := range types {
		reply = append(reply, t.mask, t.mask, 0, 0, t.levels, uint8(len(t.entries)), 1, 0)
		for _, e := range t.entries {
			reply = append(reply, e[2], e[0], e[1], e[0], 0, 0, 0, 0)
		}
		for _, e := range t.entries {
			reply = append(reply, e[0], e[0], 0, 0) // preserve, ignored
		}
	}
	for _, k := range keys {
		reply = append(reply, k.types[0], k.types[1], k.types[2], k.types[3], k.groupInfo, k.width, 0, 0)
		le.PutUint16(reply[len(reply)-2:], uint16(len(k.syms)))
		for _, sym := range k.syms {
			reply = le.AppendUint32(reply, uint32(sym))
		}
	}
	for _, m := range modifierMap {
		reply = append(reply, m[0], m[1])
	}
	for len(reply)%4 != 0 {
		reply = append(reply, 0)
	}
	le.PutUint32(reply[4:], uint32(len(reply)-32)/4)
	return reply
}

// The modifiers the test keymap uses: Shift, Lock, Mod1 for Alt, Mod2 for
// Num Lock and Mod5 for Level3.
const (
	shift = 1 << 0
	lock  = 1 << 1
	mod1  = 1 << 3
	mod2  = 1 << 4
	mod5  = 1 << 7
)

// testServerKeymap is a keymap of two groups: a letter with a second group,
// a key of one group, one clamped, one redirected, one of no group, Shift,
// Alt and Num Lock, and a type whose Level3 entry is inactive.
func testServerKeymap() []byte {
	types := []serverType{
		{mask: 0, levels: 1},
		{mask: shift, levels: 2, entries: [][3]uint8{{shift, 1, 1}}},
		{mask: shift | lock, levels: 2, entries: [][3]uint8{{shift, 1, 1}, {lock, 1, 1}}},
		{mask: shift | mod5, levels: 3, entries: [][3]uint8{{shift, 1, 1}, {mod5, 2, 0}}},
	}
	keys := []serverKey{
		{types: [4]uint8{2, 2}, groupInfo: 2, width: 2, syms: []Keysym{'a', 'A', 0x6c6, 0x6e6}}, // 38: a, Cyrillic ef
		{types: [4]uint8{1}, groupInfo: 1, width: 2, syms: []Keysym{'1', '!'}},                  // 39: one group, wrapped
		{types: [4]uint8{3}, groupInfo: 1 | 0x40, width: 3, syms: []Keysym{'q', 'Q', '@'}},      // 40: clamped
		{types: [4]uint8{0, 0}, groupInfo: 2 | 0x80 | 1<<4, width: 1, syms: []Keysym{'x', 'y'}}, // 41: redirected to group 1
		{}, // 42: no group
		{types: [4]uint8{0}, groupInfo: 1, width: 1, syms: []Keysym{0xffe1}},     // 43: Shift_L
		{types: [4]uint8{0}, groupInfo: 1, width: 1, syms: []Keysym{KeysymAltL}}, // 44: Alt_L
		{types: [4]uint8{0}, groupInfo: 1, width: 1, syms: []Keysym{KeysymNumLock}},
	}
	return serverKeymapReply(types, 38, keys, [][2]uint8{{43, shift}, {44, mod1}, {45, mod2}})
}

func TestAServerKeymapIsLookedUpAsTheServerHasIt(t *testing.T) {
	var keymap Keymap
	if err := keymap.ReadServerKeymap(testServerKeymap()); err != nil {
		t.Fatal(err)
	}
	if keymap.Layouts() != 2 {
		t.Errorf("Layouts() = %d, want 2", keymap.Layouts())
	}
	for _, c := range []struct {
		keycode, layout, modifiers uint32
		want                       Keysym
	}{
		{38, 0, 0, 'a'}, {38, 0, shift, 'A'}, {38, 0, lock, 'A'}, {38, 0, shift | lock, 'a'}, {38, 0, mod2, 'a'},
		{38, 1, 0, 0x6c6}, {38, 1, shift, 0x6e6}, {38, 2, 0, 'a'},
		{39, 1, shift, '!'},
		{40, 1, 0, 'q'}, {40, 0, mod5, 'q'}, {40, 0, shift | mod2, 'Q'},
		{41, 0, 0, 'x'}, {41, 1, 0, 'y'},
		{42, 0, 0, NoSymbol}, {37, 0, 0, NoSymbol}, {46, 0, 0, NoSymbol},
	} {
		if got := keymap.Keysym(c.keycode, c.layout, c.modifiers); got != c.want {
			t.Errorf("Keysym(%d, %d, %#x) = %#x, want %#x", c.keycode, c.layout, c.modifiers, got, c.want)
		}
	}
	if keymap.Label(38, 0) != 'a' || keymap.Label(38, 1) != 'ф' || keymap.Label(43, 0) != 0 {
		t.Errorf("the labels of a in each group and of Shift are %q, %q and %q, want 'a', 'ф' and none", keymap.Label(38, 0), keymap.Label(38, 1), keymap.Label(43, 0))
	}
	if keymap.ModifierMap(43) != shift || keymap.ModifierMap(44) != mod1 || keymap.ModifierMap(38) != 0 {
		t.Errorf("the modifier maps of Shift, Alt and a are %#x, %#x and %#x, want Shift, Mod1 and none", keymap.ModifierMap(43), keymap.ModifierMap(44), keymap.ModifierMap(38))
	}
	if got := keymap.ModifiersOf(KeysymAltL, KeysymAltR); got != mod1 {
		t.Errorf("Alt's modifiers are %#x, want Mod1", got)
	}
	if !keymap.NumLock(mod2|shift) || keymap.NumLock(shift) || !keymap.CapsLock(lock) {
		t.Error("Num Lock is not Mod2 or Caps Lock not Lock")
	}
}

func TestAServerKeymapCutShortIsRefusedAndLeftEmpty(t *testing.T) {
	reply := testServerKeymap()
	var keymap Keymap
	for _, size := range []int{0, 39, 48, len(reply) - 8} {
		if err := keymap.ReadServerKeymap(reply[:size]); err == nil {
			t.Errorf("a reply cut to %d bytes of %d was read", size, len(reply))
		}
		if keymap.Layouts() != 0 || keymap.Keysym(38, 0, 0) != NoSymbol {
			t.Errorf("a reply cut to %d bytes left a keymap of %d layouts", size, keymap.Layouts())
		}
	}
}

func TestReadingAServerKeymapAgainAllocatesNothing(t *testing.T) {
	reply := testServerKeymap()
	var keymap Keymap
	if err := keymap.ReadServerKeymap(reply); err != nil {
		t.Fatal(err)
	}
	allocations := testing.AllocsPerRun(100, func() {
		if err := keymap.ReadServerKeymap(reply); err != nil {
			t.Fatal(err)
		}
	})
	if allocations != 0 {
		t.Errorf("reading a server keymap again allocates %v times", allocations)
	}
}
