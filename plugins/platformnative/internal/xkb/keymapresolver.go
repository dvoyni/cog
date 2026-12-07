package xkb

import "slices"

// resolvedKey is a key as resolve works it out, before it is laid out in a
// Keymap.
type resolvedKey struct {
	keycode    uint32
	groups     []resolvedGroup
	outOfRange uint8
	redirect   uint8
	repeats    bool
	// modMap are the real modifiers the modifier maps give the key, and
	// virtualMods the virtual ones its interpretations or its declaration do.
	modMap      uint32
	virtualMods uint32
	// explicitRepeat and explicitVirtualMods are whether the key's declaration
	// gives repeats and virtualMods, which its interpretations then leave.
	explicitRepeat      bool
	explicitVirtualMods bool
}

// resolvedGroup is one group of a resolvedKey: its type and its levels'
// keysyms, as many as the type has levels.
type resolvedGroup struct {
	keyType int
	levels  [][]Keysym
	// explicitActions is whether the group's actions are declared, which keeps
	// interpretations off it.
	explicitActions bool
}

// defaultInterp is the interpretation of a keysym no other matches, as
// libxkbcommon's default_interpret: it repeats.
var defaultInterp = readInterp{repeat: true, virtualModifier: noModifier}

// resolve builds the Keymap the reader's statements declare, as
// libxkbcommon's compiler does: each group's type, automatic where none is
// declared; the interpretations' repeats and virtual modifiers; the virtual
// modifiers' mappings; and the types' masks.
func (r *keymapReader) resolve() *Keymap {
	if len(r.types) == 0 {
		r.types = []readType{{name: "ONE_LEVEL", levels: 1}}
	}
	keys := r.resolveKeys()
	r.applyModMaps(keys)
	interps := r.orderedInterps()
	for i := range keys {
		applyInterps(&keys[i], interps)
	}
	mappings := slices.Clone(r.mappings)
	for _, key := range keys {
		for i := range mappings {
			if key.virtualMods&(1<<(8+i)) != 0 {
				mappings[i] |= key.modMap
			}
		}
	}
	k := &Keymap{mappings: mappings, canonical: realModifiers, layoutNames: r.groupNames}
	for i, mapping := range mappings {
		k.canonical |= mapping
		if r.modifierNames[8+i] == "NumLock" {
			k.numLock = mapping
		}
	}
	modifierCount := uint32(len(r.modifierNames))
	unknown := ^uint32(0)
	if modifierCount < 32 {
		unknown = ^(1<<modifierCount - 1)
	}
	// typeMask answers the real modifiers of a type's or an entry's
	// modifiers, keeping bits that name no modifier as they are.
	typeMask := func(modifiers uint32) uint32 {
		return k.effective(modifiers) | modifiers&unknown
	}
	for _, t := range r.types {
		resolved := keymapType{
			mask:       typeMask(t.modifiers),
			levels:     t.levels,
			firstEntry: uint32(len(k.entries)),
			entryCount: uint32(len(t.entries)),
		}
		for _, e := range t.entries {
			entry := keymapTypeEntry{level: e.level}
			if !hasUnboundVirtualModifiers(e.modifiers, mappings) {
				entry.mask = typeMask(e.modifiers)
			}
			entry.active = e.modifiers == 0 || entry.mask != 0
			k.entries = append(k.entries, entry)
		}
		k.types = append(k.types, resolved)
	}
	k.layout(keys)
	return k
}

// resolveKeys answers each declared key that has a keycode, by keycode: its
// groups, their types and levels, and its own fields.
func (r *keymapReader) resolveKeys() []resolvedKey {
	var keys []resolvedKey
	for _, declared := range r.keys {
		keycode, ok := r.keycodes[declared.name]
		if !ok {
			continue
		}
		count := 0
		for i, g := range declared.groups {
			if len(g.levels) > 0 || declared.hasDefaultType || g.defined&groupType != 0 {
				count = i + 1
			}
		}
		key := resolvedKey{
			keycode:    keycode,
			groups:     make([]resolvedGroup, 0, count),
			outOfRange: declared.outOfRange,
			redirect:   uint8(declared.redirect),
		}
		if key.outOfRange == rangeRedirect && int(key.redirect) >= count {
			// A redirect past the key's groups picks its first.
			key.redirect = 0
		}
		for i := range count {
			g := declared.groups[i]
			if i > 0 && g.defined == 0 {
				g = declared.groups[0]
			}
			typeIndex := r.groupType(declared, g)
			levels := make([][]Keysym, r.types[typeIndex].levels)
			copy(levels, g.levels)
			key.groups = append(key.groups, resolvedGroup{keyType: typeIndex, levels: levels, explicitActions: g.defined&groupActions != 0})
		}
		key.explicitRepeat = declared.repeat != repeatDefault
		key.repeats = declared.repeat == repeatYes
		key.explicitVirtualMods = declared.hasVirtualMods
		key.virtualMods = declared.virtualMods
		keys = append(keys, key)
	}
	slices.SortStableFunc(keys, func(a, b resolvedKey) int { return int(a.keycode) - int(b.keycode) })
	return keys
}

// groupType answers the index of a group's type: the group's own, the key's,
// or the automatic one its keysyms give, and the first type where none of
// those is declared.
func (r *keymapReader) groupType(key readKey, g readGroup) int {
	name := g.keyType
	if g.defined&groupType == 0 {
		name = key.defaultType
		if !key.hasDefaultType {
			name = automaticType(g.levels)
		}
	}
	return max(slices.IndexFunc(r.types, func(t readType) bool { return t.name == name }), 0)
}

// automaticType answers the name of the type libxkbcommon gives a group
// declared with no type, from how many levels it has and the case of their
// first keysyms, and "" for more than four levels.
func automaticType(levels [][]Keysym) string {
	keysym := func(level int) Keysym {
		if level >= len(levels) || len(levels[level]) == 0 {
			return NoSymbol
		}
		return levels[level][0]
	}
	width := len(levels)
	alphabetic := keysymIsLower(keysym(0)) && keysymIsUpperOrTitle(keysym(1))
	keypad := keysymIsKeypad(keysym(0)) || keysymIsKeypad(keysym(1))
	switch {
	case width <= 1:
		return "ONE_LEVEL"
	case width == 2 && alphabetic:
		return "ALPHABETIC"
	case width == 2 && keypad:
		return "KEYPAD"
	case width == 2:
		return "TWO_LEVEL"
	case width > 4:
		return ""
	case alphabetic && keysymIsLower(keysym(2)) && keysymIsUpperOrTitle(keysym(3)):
		return "FOUR_LEVEL_ALPHABETIC"
	case alphabetic:
		return "FOUR_LEVEL_SEMIALPHABETIC"
	case keypad:
		return "FOUR_LEVEL_KEYPAD"
	}
	return "FOUR_LEVEL"
}

// applyModMaps gives each key the real modifiers the modifier maps name it
// for, by its name or an alias of it, or by a keysym it types.
func (r *keymapReader) applyModMaps(keys []resolvedKey) {
	for _, m := range r.modMaps {
		var key *resolvedKey
		if m.byKeysym {
			key = keyForKeysym(keys, m.keysym)
		} else {
			if keycode, ok := r.keycodes[r.keyName(m.keyName)]; ok {
				if i, found := slices.BinarySearchFunc(keys, keycode, func(k resolvedKey, keycode uint32) int { return int(k.keycode) - int(keycode) }); found {
					key = &keys[i]
				}
			}
		}
		if key != nil && m.modifier != noModifier {
			key.modMap |= 1 << m.modifier
		}
	}
}

// keyForKeysym answers the key that types keysym in its lowest group, then
// its lowest level, then with the lowest keycode, nil for none.
func keyForKeysym(keys []resolvedKey, keysym Keysym) *resolvedKey {
	for group := 0; ; group++ {
		anyGroup := false
		for level := 0; ; level++ {
			anyLevel := false
			for i := range keys {
				if group >= len(keys[i].groups) || level >= len(keys[i].groups[group].levels) {
					continue
				}
				anyGroup, anyLevel = true, true
				if slices.Contains(keys[i].groups[group].levels[level], keysym) {
					return &keys[i]
				}
			}
			if !anyLevel {
				break
			}
		}
		if !anyGroup {
			return nil
		}
	}
}

// orderedInterps answers the interpretations from the most specific to the
// least: those of a keysym before those of any, and within each, by how they
// match, as libxkbcommon orders them.
func (r *keymapReader) orderedInterps() []readInterp {
	var ordered []readInterp
	for _, ofKeysym := range []bool{true, false} {
		for _, match := range []int{matchExactly, matchAll, matchNone, matchAny, matchAnyOrNone} {
			for _, interp := range r.interps {
				if interp.match == match && (interp.keysym != NoSymbol) == ofKeysym {
					ordered = append(ordered, interp)
				}
			}
		}
	}
	return ordered
}

// applyInterps works out whether key repeats and its virtual modifiers from
// the interpretations of its keysyms, as libxkbcommon's ApplyInterpsToKey
// does, where its declaration gives neither.
func applyInterps(key *resolvedKey, interps []readInterp) {
	var virtualMods uint32
	// found are a level's interpretations so far, in a buffer for the few
	// keysyms a level holds.
	var buffer [8]int
	for group, g := range key.groups {
		if g.explicitActions {
			continue
		}
		for level, keysyms := range g.levels {
			found := buffer[:0]
			for _, keysym := range keysyms {
				interp := findInterp(interps, keysym, level, key.modMap, found)
				found = append(found, interp)
				i := defaultInterp
				if interp >= 0 {
					i = interps[interp]
				}
				if group == 0 && level == 0 && !key.explicitRepeat && i.repeat {
					key.repeats = true
				}
				if (group == 0 && level == 0 || !i.levelOneOnly) && i.virtualModifier != noModifier {
					virtualMods |= 1 << i.virtualModifier
				}
			}
		}
	}
	if !key.explicitVirtualMods {
		key.virtualMods = virtualMods
	}
}

// findInterp answers the index of the first interpretation that matches
// keysym at level of a key with the modifier map modMap, and -1 for none,
// where the default interpretation applies. An interpretation of any keysym
// found already for another keysym of the level, in found, matches no more.
func findInterp(interps []readInterp, keysym Keysym, level int, modMap uint32, found []int) int {
	for i, interp := range interps {
		if interp.keysym != keysym && interp.keysym != NoSymbol {
			continue
		}
		mods := modMap
		if interp.levelOneOnly && level != 0 {
			mods = 0
		}
		var matches bool
		switch interp.match {
		case matchNone:
			matches = interp.modifiers&mods == 0
		case matchAnyOrNone:
			matches = mods == 0 || interp.modifiers&mods != 0
		case matchAny:
			matches = interp.modifiers&mods != 0
		case matchAll:
			matches = interp.modifiers&mods == interp.modifiers
		case matchExactly:
			matches = interp.modifiers == mods
		}
		if !matches {
			continue
		}
		if i > 0 && interp.keysym == NoSymbol && slices.Contains(found, i) {
			return -1
		}
		return i
	}
	return -1
}

// hasUnboundVirtualModifiers answers whether modifiers holds a virtual
// modifier that maps to none, which deactivates a type's map entry.
func hasUnboundVirtualModifiers(modifiers uint32, mappings []uint32) bool {
	for i, mapping := range mappings {
		if modifiers&(1<<(8+i)) != 0 && mapping == 0 {
			return true
		}
	}
	return false
}

// layout lays the keys out in k, from the lowest keycode to the highest.
func (k *Keymap) layout(keys []resolvedKey) {
	if len(keys) == 0 {
		return
	}
	k.firstKeycode = keys[0].keycode
	k.keys = make([]keymapKey, keys[len(keys)-1].keycode-k.firstKeycode+1)
	for _, key := range keys {
		k.keys[key.keycode-k.firstKeycode] = keymapKey{
			firstGroup: uint32(len(k.groups)),
			groupCount: uint8(len(key.groups)),
			outOfRange: key.outOfRange,
			redirect:   key.redirect,
			repeats:    key.repeats,
			modifiers:  uint8(key.modMap),
		}
		k.layouts = max(k.layouts, uint32(len(key.groups)))
		for _, g := range key.groups {
			k.groups = append(k.groups, keymapGroup{keyType: uint32(g.keyType), firstKeysym: uint32(len(k.keysyms))})
			for _, level := range g.levels {
				first := NoSymbol
				if len(level) > 0 {
					first = level[0]
				}
				k.keysyms = append(k.keysyms, first)
			}
		}
	}
}
