package xkb

// Keymap is a keymap read by ReadKeymap, or from an X server by
// ReadServerKeymap: each key's keysyms by layout and level, which level the
// modifiers in force pick, which keys repeat, the real modifiers each key
// sets, and the masks of Caps Lock and Num Lock. Looking a key up allocates
// nothing.
//
// A keycode is XKB's, the evdev code plus 8, which is what X11's key events
// and Wayland's keymap carry; Wayland's wl_keyboard.key carries the evdev code
// itself. A layout is an index from 0, as wl_keyboard.modifiers' group and
// XKB's state carry it. Modifiers are a mask of the keymap's modifier
// indices, as wl_keyboard.modifiers carries them: the real modifiers in bits
// 0 to 7, and the virtual ones, in the order the keymap declares them, from
// bit 8.
type Keymap struct {
	// firstKeycode is the keycode of keys[0].
	firstKeycode uint32
	keys         []keymapKey
	groups       []keymapGroup
	types        []keymapType
	entries      []keymapTypeEntry
	keysyms      []Keysym
	// layouts is how many layouts the keymap has: the most groups of any key.
	layouts     uint32
	layoutNames []string
	// mappings are the real modifiers each virtual modifier maps to, by its
	// index less 8.
	mappings []uint32
	// canonical is the mask of the modifiers a modifiers' mask keeps as it is:
	// the real ones and those the virtual ones map to.
	canonical uint32
	// numLock is the mask NumLock maps to, 0 where it maps to none.
	numLock uint32
}

// keymapKey is one key of a Keymap.
type keymapKey struct {
	// firstGroup is the index of the key's first group in Keymap.groups.
	firstGroup uint32
	groupCount uint8
	// outOfRange is what a layout past the key's groups picks:
	// rangeWrap, rangeClamp or rangeRedirect to redirect.
	outOfRange uint8
	redirect   uint8
	repeats    bool
	// modifiers are the real modifiers the modifier map gives the key.
	modifiers uint8
}

// What a layout past a key's groups picks, its keymapKey.outOfRange.
const (
	// rangeWrap wraps the layout into the key's groups.
	rangeWrap uint8 = iota
	// rangeClamp picks the key's last group.
	rangeClamp
	// rangeRedirect picks the key's group keymapKey.redirect.
	rangeRedirect
)

// keymapGroup is one group of a key, a layout's half of it.
type keymapGroup struct {
	// keyType is the index of the group's type in Keymap.types.
	keyType uint32
	// firstKeysym is the index of the keysym of the group's first level in
	// Keymap.keysyms, the type's levels after it.
	firstKeysym uint32
}

// keymapType is a key type: which modifiers it looks at, and which level
// each of their combinations picks.
type keymapType struct {
	mask       uint32
	levels     uint32
	firstEntry uint32
	entryCount uint32
}

// keymapTypeEntry is one of a key type's map entries: the level its
// modifiers pick, if it is active.
type keymapTypeEntry struct {
	mask   uint32
	level  uint32
	active bool
}

// realModifiers is the mask of the eight real modifiers.
const realModifiers uint32 = 0xff

// lockModifier is the real modifier Lock, which Caps Lock locks.
const lockModifier uint32 = 1 << 1

// Layouts answers how many layouts the keymap has.
func (k *Keymap) Layouts() uint32 {
	return k.layouts
}

// LayoutName answers the name the keymap gives layout, such as "English
// (US)", and "" for none: a virtual keyboard's keymap leaves its first
// layout nameless.
func (k *Keymap) LayoutName(layout uint32) string {
	if layout >= uint32(len(k.layoutNames)) {
		return ""
	}
	return k.layoutNames[layout]
}

// Keysym answers the keysym keycode types in layout with modifiers in force,
// NoSymbol for none: the first, where its level holds several. layout is
// wrapped into the keymap's layouts and then into the key's own groups, as
// libxkbcommon's state wraps them.
func (k *Keymap) Keysym(keycode, layout, modifiers uint32) Keysym {
	key, group := k.keyLayout(keycode, layout)
	if key == nil {
		return NoSymbol
	}
	return k.levelKeysym(key, group, k.keyLevel(key, group, modifiers))
}

// Label answers the character of keycode's first level in layout, the key's
// label in that layout, and 0 for none or a control character.
func (k *Keymap) Label(keycode, layout uint32) rune {
	key, group := k.keyLayout(keycode, layout)
	if key == nil {
		return 0
	}
	r := KeysymRune(k.levelKeysym(key, group, 0))
	if r < 0x20 || r >= 0x7f && r < 0xa0 {
		return 0
	}
	return r
}

// Repeats answers whether keycode repeats while held.
func (k *Keymap) Repeats(keycode uint32) bool {
	key := k.key(keycode)
	return key != nil && key.repeats
}

// ModifierMap answers the real modifiers the keymap's modifier map gives
// keycode, those it sets in force while held or locked: Shift's, Lock's, and
// Mod1's for Alt in the usual keymaps.
func (k *Keymap) ModifierMap(keycode uint32) uint32 {
	key := k.key(keycode)
	if key == nil {
		return 0
	}
	return uint32(key.modifiers)
}

// CapsLock answers whether modifiers hold Caps Lock's modifier, Lock.
func (k *Keymap) CapsLock(modifiers uint32) bool {
	return k.resolve(modifiers)&lockModifier != 0
}

// NumLock answers whether modifiers hold every modifier Num Lock's virtual
// modifier, NumLock, maps to, and false where it maps to none.
func (k *Keymap) NumLock(modifiers uint32) bool {
	return k.numLock != 0 && k.resolve(modifiers)&k.numLock == k.numLock
}

// RealModifiers answers the real modifiers modifiers hold in force, in bits
// 0 to 7 as XKB names them, Shift, Lock, Control and Mod1 to Mod5: its real
// ones, and those each of its virtual ones maps to, so that a mask naming
// the virtual Alt holds the real modifier Alt maps to, Mod1 in the usual
// keymaps.
func (k *Keymap) RealModifiers(modifiers uint32) uint32 {
	return k.effective(modifiers)
}

// key answers keycode's key, nil for none.
func (k *Keymap) key(keycode uint32) *keymapKey {
	i := keycode - k.firstKeycode
	if keycode < k.firstKeycode || i >= uint32(len(k.keys)) {
		return nil
	}
	return &k.keys[i]
}

// keyLayout answers keycode's key and which of its groups layout picks, as
// xkb_state_key_get_layout does, and a nil key for a key with no group.
func (k *Keymap) keyLayout(keycode, layout uint32) (*keymapKey, uint32) {
	key := k.key(keycode)
	if key == nil || key.groupCount == 0 {
		return nil, 0
	}
	layout %= k.layouts
	groups := uint32(key.groupCount)
	switch {
	case layout < groups:
		return key, layout
	case key.outOfRange == rangeClamp:
		return key, groups - 1
	case key.outOfRange == rangeRedirect:
		return key, uint32(key.redirect)
	}
	return key, layout % groups
}

// keyLevel answers which level of the key's group modifiers pick, as
// xkb_state_key_get_level does.
func (k *Keymap) keyLevel(key *keymapKey, group, modifiers uint32) uint32 {
	keyType := &k.types[k.groups[key.firstGroup+group].keyType]
	active := k.resolve(modifiers) & keyType.mask
	for _, entry := range k.entries[keyType.firstEntry : keyType.firstEntry+keyType.entryCount] {
		if entry.active && entry.mask == active {
			return entry.level
		}
	}
	return 0
}

// levelKeysym answers the first keysym of level in the key's group, NoSymbol
// for none.
func (k *Keymap) levelKeysym(key *keymapKey, group, level uint32) Keysym {
	g := &k.groups[key.firstGroup+group]
	if level >= k.types[g.keyType].levels {
		return NoSymbol
	}
	return k.keysyms[g.firstKeysym+level]
}

// resolve answers modifiers with each virtual modifier the keymap does not
// keep as it is replaced by the real ones it maps to, as libxkbcommon's
// xkb_state_update_mask resolves them.
func (k *Keymap) resolve(modifiers uint32) uint32 {
	return modifiers&k.canonical | k.effective(modifiers&^k.canonical)
}

// effective answers the real modifiers of modifiers: its real ones, and those
// its virtual ones map to.
func (k *Keymap) effective(modifiers uint32) uint32 {
	mask := modifiers & realModifiers
	for i, mapping := range k.mappings {
		if modifiers&(1<<(8+i)) != 0 {
			mask |= mapping
		}
	}
	return mask
}
