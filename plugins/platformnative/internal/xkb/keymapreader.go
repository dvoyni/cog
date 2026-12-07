package xkb

import (
	"errors"
	"fmt"
	"strconv"
	"strings"
)

// ReadKeymap reads a keymap in XKB's text format, version 1, as a Wayland
// compositor sends it in wl_keyboard.keymap: libxkbcommon's own dump of one
// xkb_keymap, with no includes. It reads what lookups need, as libxkbcommon
// compiles it, and skips what they do not: actions, indicators and
// statements it does not know.
func ReadKeymap(text []byte) (*Keymap, error) {
	tokens, err := scanKeymap(text)
	if err != nil {
		return nil, fmt.Errorf("xkb: keymap: %w", err)
	}
	r := keymapReader{
		tokens:   tokens,
		keycodes: make(map[string]uint32, expectedKeys),
		keyNames: make(map[uint32]string, expectedKeys),
		aliases:  map[string]string{},
		keyIndex: make(map[string]int, expectedKeys),
	}
	r.defaultInterp.virtualModifier = noModifier
	r.modifierNames = append(r.modifierNames, realModifierNames[:]...)
	if err := r.readFile(); err != nil {
		return nil, fmt.Errorf("xkb: keymap: %w", err)
	}
	return r.resolve(), nil
}

// keymapReader reads a keymap's statements into what they declare, for
// resolve to build a Keymap from.
type keymapReader struct {
	tokens []keymapToken
	pos    int

	// modifierNames are the modifiers' names by index: the real ones, then
	// the virtual ones as declared.
	modifierNames []string
	// mappings are the mappings the virtual modifiers are declared with, by
	// index less 8.
	mappings []uint32

	// keycodes are the keys' keycodes by name, and keyNames their names by
	// keycode.
	keycodes map[string]uint32
	keyNames map[uint32]string
	aliases  map[string]string

	types         []readType
	interps       []readInterp
	defaultInterp readInterp

	keys       []readKey
	keyIndex   map[string]int
	modMaps    []readModMap
	groupNames []string
}

// realModifierNames are the real modifiers' names, by index.
var realModifierNames = [8]string{"Shift", "Lock", "Control", "Mod1", "Mod2", "Mod3", "Mod4", "Mod5"}

// expectedKeys is about how many keys a compositor's keymap names, which its
// reader's maps are made for.
const expectedKeys = 512

// noModifier is the index of no modifier.
const noModifier = -1

// maxGroups is how many groups a key may have in the text format's version 1.
const maxGroups = 4

// The kinds of modifiers a name may name in a mask.
const (
	modifiersReal = 1 << iota
	modifiersVirtual
	modifiersBoth = modifiersReal | modifiersVirtual
)

// readType is a key type as declared.
type readType struct {
	name      string
	modifiers uint32
	entries   []readTypeEntry
	levels    uint32
}

// readTypeEntry is a key type's map entry as declared.
type readTypeEntry struct {
	modifiers uint32
	level     uint32
}

// The ways an interpretation matches a key's modifier map.
const (
	matchNone = iota
	matchAnyOrNone
	matchAny
	matchAll
	matchExactly
)

// matchNames are the names of the ways an interpretation matches, by way.
var matchNames = [...]string{"NoneOf", "AnyOfOrNone", "AnyOf", "AllOf", "Exactly"}

// readInterp is a symbol interpretation as declared.
type readInterp struct {
	keysym          Keysym
	match           int
	modifiers       uint32
	virtualModifier int
	levelOneOnly    bool
	repeat          bool
	// defined are the fields the declaration gives, interpRepeat and the
	// rest, for a later declaration of the same keysym and match to override.
	defined uint8
}

// The fields an interpretation's declaration gives, its readInterp.defined.
const (
	interpVirtualModifier = 1 << iota
	interpRepeat
	interpLevelOneOnly
)

// readKey is a key's symbols as declared.
type readKey struct {
	name        string
	groups      []readGroup
	defaultType string
	// hasDefaultType is whether the key gives defaultType.
	hasDefaultType bool
	// repeat is the key's repeat, repeatDefault where it gives none.
	repeat         int
	virtualMods    uint32
	hasVirtualMods bool
	outOfRange     uint8
	redirect       uint32
}

// A key's repeat as declared, its readKey.repeat.
const (
	repeatDefault = iota
	repeatYes
	repeatNo
)

// readGroup is a key's group as declared.
type readGroup struct {
	// defined are the fields the declaration gives: groupSymbols and the rest.
	defined uint8
	keyType string
	levels  [][]Keysym
}

// The fields a group's declaration gives, its readGroup.defined.
const (
	groupSymbols = 1 << iota
	groupType
	groupActions
)

// readModMap is one key of a modifier_map statement: by name, or by a keysym
// it types.
type readModMap struct {
	modifier int
	keyName  string
	keysym   Keysym
	byKeysym bool
}

// errKeymapSyntax is a keymap the reader cannot follow.
var errKeymapSyntax = errors.New("syntax error")

// peek answers the token at the reader's position.
func (r *keymapReader) peek() keymapToken {
	return r.tokens[r.pos]
}

// peekAt answers the token offset tokens past the reader's position, the
// last one past the end.
func (r *keymapReader) peekAt(offset int) keymapToken {
	return r.tokens[min(r.pos+offset, len(r.tokens)-1)]
}

// next answers the token at the reader's position and moves past it.
func (r *keymapReader) next() keymapToken {
	t := r.tokens[r.pos]
	if t.kind != tokenEnd {
		r.pos++
	}
	return t
}

// isPunct answers whether the token at the reader's position is the
// punctuation mark mark.
func (r *keymapReader) isPunct(mark string) bool {
	t := r.peek()
	return t.kind == tokenPunct && t.text == mark
}

// isIdent answers whether the token at the reader's position is the
// identifier name, whatever its case.
func (r *keymapReader) isIdent(name string) bool {
	t := r.peek()
	return t.kind == tokenIdent && strings.EqualFold(t.text, name)
}

// accept moves past the punctuation mark mark, answering whether it was there.
func (r *keymapReader) accept(mark string) bool {
	if r.isPunct(mark) {
		r.pos++
		return true
	}
	return false
}

// expect moves past the punctuation mark mark, or fails.
func (r *keymapReader) expect(mark string) error {
	if !r.accept(mark) {
		return r.syntaxError("expected " + mark)
	}
	return nil
}

// syntaxError answers a syntax error at the reader's position.
func (r *keymapReader) syntaxError(what string) error {
	return fmt.Errorf("line %d: %s: %w", r.peek().line, what, errKeymapSyntax)
}

// skipStatement moves past the statement at the reader's position, to its
// semicolon, or to the brace closing what holds it. A stray closing bracket
// or parenthesis is skipped as part of the statement.
func (r *keymapReader) skipStatement() error {
	depth := 0
	for {
		t := r.peek()
		switch {
		case t.kind == tokenEnd:
			return r.syntaxError("unterminated statement")
		case t.kind != tokenPunct:
		case t.text == "{" || t.text == "[" || t.text == "(":
			depth++
		case t.text == "}" && depth == 0:
			return nil
		case t.text == "}" || t.text == "]" || t.text == ")":
			depth = max(depth-1, 0)
		case t.text == ";" && depth == 0:
			r.pos++
			return nil
		}
		r.pos++
	}
}

// skipBalanced moves past the bracketed expression at the reader's position.
func (r *keymapReader) skipBalanced() error {
	depth := 0
	for {
		t := r.next()
		switch {
		case t.kind == tokenEnd:
			return r.syntaxError("unbalanced brackets")
		case t.kind != tokenPunct:
		case t.text == "{" || t.text == "[" || t.text == "(":
			depth++
		case t.text == "}" || t.text == "]" || t.text == ")":
			depth--
		}
		if depth == 0 {
			return nil
		}
	}
}

// skipExpression moves past the expression at the reader's position, to the
// comma, semicolon or bracket that ends it.
func (r *keymapReader) skipExpression() error {
	for {
		t := r.peek()
		switch {
		case t.kind == tokenEnd:
			return r.syntaxError("unterminated expression")
		case t.kind != tokenPunct:
			r.pos++
		case t.text == "{" || t.text == "[" || t.text == "(":
			if err := r.skipBalanced(); err != nil {
				return err
			}
		case t.text == "," || t.text == ";" || t.text == "}" || t.text == "]" || t.text == ")":
			return nil
		default:
			r.pos++
		}
	}
}

// readFile reads the keymap: one xkb_keymap holding its sections, or the
// sections alone.
func (r *keymapReader) readFile() error {
	for r.peek().kind != tokenEnd {
		if r.accept(";") {
			continue
		}
		t := r.peek()
		if t.kind != tokenIdent {
			return r.syntaxError("expected a section")
		}
		keyword := strings.ToLower(t.text)
		switch {
		case keyword == "xkb_keymap":
			r.pos++
			if r.peek().kind == tokenString {
				r.pos++
			}
			if err := r.expect("{"); err != nil {
				return err
			}
			for !r.isPunct("}") {
				if r.accept(";") {
					continue
				}
				if err := r.readSection(); err != nil {
					return err
				}
			}
			r.pos++
		case strings.HasPrefix(keyword, "xkb_"):
			if err := r.readSection(); err != nil {
				return err
			}
		default:
			// A flag before a section, such as default or partial.
			r.pos++
		}
	}
	return nil
}

// readSection reads one section: xkb_keycodes, xkb_types, xkb_compatibility
// or xkb_symbols, skipping any other.
func (r *keymapReader) readSection() error {
	for r.peek().kind == tokenIdent && !strings.HasPrefix(strings.ToLower(r.peek().text), "xkb_") {
		r.pos++
	}
	t := r.next()
	if t.kind != tokenIdent {
		return r.syntaxError("expected a section")
	}
	var statement func() error
	switch strings.ToLower(t.text) {
	case "xkb_keycodes":
		statement = r.readKeycodesStatement
	case "xkb_types":
		statement = r.readTypesStatement
	case "xkb_compatibility", "xkb_compatibility_map", "xkb_compat", "xkb_compat_map":
		statement = r.readCompatStatement
	case "xkb_symbols":
		statement = r.readSymbolsStatement
	default:
		statement = r.skipStatement
	}
	if r.peek().kind == tokenString {
		r.pos++
	}
	if err := r.expect("{"); err != nil {
		return err
	}
	for !r.isPunct("}") {
		if r.peek().kind == tokenEnd {
			return r.syntaxError("unterminated section")
		}
		if r.accept(";") {
			continue
		}
		if r.skipMergeMode() {
			continue
		}
		if err := statement(); err != nil {
			return err
		}
	}
	r.pos++
	r.accept(";")
	return nil
}

// skipMergeMode moves past an include, or the merge mode a statement starts
// with, answering whether there was one. The keymap a compositor sends has
// neither, and the reader treats every statement as overriding the last.
func (r *keymapReader) skipMergeMode() bool {
	switch {
	case r.isIdent("include"), r.isIdent("augment"), r.isIdent("override"), r.isIdent("replace"), r.isIdent("alternate"):
		r.pos++
		if r.peek().kind == tokenString {
			r.pos++
		}
		return true
	}
	return false
}

// readKeycodesStatement reads a statement of xkb_keycodes: a key's name and
// keycode, which take the place of an earlier key of the name or the
// keycode, or an alias.
func (r *keymapReader) readKeycodesStatement() error {
	switch t := r.peek(); {
	case t.kind == tokenKeyName && r.peekAt(1).text == "=" && r.peekAt(2).kind == tokenNumber:
		keycode := uint32(r.peekAt(2).value)
		if old, ok := r.keycodes[t.text]; ok {
			delete(r.keyNames, old)
		}
		if old, ok := r.keyNames[keycode]; ok {
			delete(r.keycodes, old)
		}
		delete(r.aliases, t.text)
		r.keycodes[t.text] = keycode
		r.keyNames[keycode] = t.text
		r.pos += 3
	case r.isIdent("alias") && r.peekAt(1).kind == tokenKeyName && r.peekAt(2).text == "=" && r.peekAt(3).kind == tokenKeyName:
		r.aliases[r.peekAt(1).text] = r.peekAt(3).text
		r.pos += 4
	}
	return r.skipStatement()
}

// readTypesStatement reads a statement of xkb_types: virtual modifiers, or a
// key type.
func (r *keymapReader) readTypesStatement() error {
	switch {
	case r.isIdent("virtual_modifiers"):
		return r.readVirtualModifiers()
	case r.isIdent("type") && r.peekAt(1).kind == tokenString && r.peekAt(2).text == "{":
		r.pos++
		keyType := readType{name: r.next().text, levels: 1}
		r.pos++
		for !r.isPunct("}") {
			if err := r.readTypeField(&keyType); err != nil {
				return err
			}
		}
		r.pos++
		for i := range r.types {
			if r.types[i].name == keyType.name {
				r.types[i] = keyType
				return r.skipStatement()
			}
		}
		r.types = append(r.types, keyType)
	}
	return r.skipStatement()
}

// readTypeField reads one statement of a key type's body: its modifiers or a
// map entry, skipping the others.
func (r *keymapReader) readTypeField(keyType *readType) error {
	if r.accept(";") {
		return nil
	}
	if r.peek().kind == tokenEnd {
		return r.syntaxError("unterminated type")
	}
	field := strings.ToLower(r.peek().text)
	r.pos++
	switch {
	case field == "modifiers" && r.accept("="):
		mask, ok, err := r.readMask(modifiersBoth)
		if err != nil {
			return err
		}
		if ok {
			keyType.modifiers = mask
		}
	case field == "map" && r.accept("["):
		mask, ok, err := r.readMask(modifiersBoth)
		if err != nil {
			return err
		}
		if err := r.expect("]"); err != nil {
			return err
		}
		if err := r.expect("="); err != nil {
			return err
		}
		level, levelOK := r.readIndex("Level")
		if !ok || !levelOK {
			break
		}
		entry := readTypeEntry{modifiers: mask & keyType.modifiers, level: level - 1}
		keyType.levels = max(keyType.levels, level)
		replaced := false
		for i := range keyType.entries {
			if keyType.entries[i].modifiers == entry.modifiers {
				keyType.entries[i].level = entry.level
				replaced = true
			}
		}
		if !replaced {
			keyType.entries = append(keyType.entries, entry)
		}
	}
	return r.skipStatement()
}

// readCompatStatement reads a statement of xkb_compatibility: virtual
// modifiers, an interpretation, or the interpretations' defaults.
func (r *keymapReader) readCompatStatement() error {
	switch {
	case r.isIdent("virtual_modifiers"):
		return r.readVirtualModifiers()
	case r.isIdent("interpret") && r.peekAt(1).text == ".":
		r.pos += 2
		field := strings.ToLower(r.next().text)
		if r.accept("=") {
			if err := r.readInterpField(&r.defaultInterp, field); err != nil {
				return err
			}
		}
	case r.isIdent("interpret"):
		r.pos++
		return r.readInterp()
	}
	return r.skipStatement()
}

// readInterp reads an interpretation: its keysym, how it matches, and its
// body.
func (r *keymapReader) readInterp() error {
	interp := r.defaultInterp
	interp.keysym, _ = r.readKeysym()
	interp.match = matchAnyOrNone
	interp.modifiers = realModifiers
	if r.accept("+") {
		matched := false
		if t := r.peek(); t.kind == tokenIdent && r.peekAt(1).text == "(" {
			for match, name := range matchNames {
				if strings.EqualFold(t.text, name) {
					interp.match = match
					matched = true
				}
			}
			if !matched {
				return r.skipStatement()
			}
			r.pos += 2
			mask, ok, err := r.readMask(modifiersReal)
			if err != nil {
				return err
			}
			if !ok {
				return r.skipStatement()
			}
			interp.modifiers = mask
			if err := r.expect(")"); err != nil {
				return err
			}
		} else if r.isIdent("any") {
			r.pos++
			interp.match = matchAny
		} else {
			mask, ok, err := r.readMask(modifiersReal)
			if err != nil {
				return err
			}
			if !ok {
				return r.skipStatement()
			}
			interp.match = matchExactly
			interp.modifiers = mask
		}
	}
	if err := r.expect("{"); err != nil {
		return err
	}
	for !r.isPunct("}") {
		if r.accept(";") {
			continue
		}
		t := r.next()
		if t.kind == tokenEnd {
			return r.syntaxError("unterminated interpretation")
		}
		if r.accept("=") {
			if err := r.readInterpField(&interp, strings.ToLower(t.text)); err != nil {
				return err
			}
		}
		if err := r.skipStatement(); err != nil {
			return err
		}
	}
	r.pos++
	r.addInterp(interp)
	return r.skipStatement()
}

// readInterpField reads the value of an interpretation's field into interp:
// its virtual modifier, repeat or level one use, skipping its action and
// the others.
func (r *keymapReader) readInterpField(interp *readInterp, field string) error {
	switch field {
	case "virtualmodifier", "virtualmod":
		if t := r.peek(); t.kind == tokenIdent {
			if index := r.modifierIndex(t.text, modifiersVirtual); index != noModifier {
				r.pos++
				interp.virtualModifier = index
				interp.defined |= interpVirtualModifier
			}
		}
	case "repeat":
		if set, ok := r.readBool(); ok {
			interp.repeat = set
			interp.defined |= interpRepeat
		}
	case "usemodmap", "usemodmapmods":
		t := r.peek()
		if t.kind != tokenIdent {
			break
		}
		switch strings.ToLower(t.text) {
		case "levelone", "level1":
			interp.levelOneOnly = true
		case "anylevel", "any":
			interp.levelOneOnly = false
		default:
			return nil
		}
		r.pos++
		interp.defined |= interpLevelOneOnly
	}
	return nil
}

// addInterp adds interp, overriding with the fields it gives an earlier one
// of the same keysym and match.
func (r *keymapReader) addInterp(interp readInterp) {
	for i := range r.interps {
		old := &r.interps[i]
		if old.keysym != interp.keysym || old.match != interp.match || old.modifiers != interp.modifiers {
			continue
		}
		if interp.defined&interpVirtualModifier != 0 {
			old.virtualModifier = interp.virtualModifier
		}
		if interp.defined&interpRepeat != 0 {
			old.repeat = interp.repeat
		}
		if interp.defined&interpLevelOneOnly != 0 {
			old.levelOneOnly = interp.levelOneOnly
		}
		return
	}
	r.interps = append(r.interps, interp)
}

// readSymbolsStatement reads a statement of xkb_symbols: virtual modifiers, a
// layout's name, a key, or a modifier map.
func (r *keymapReader) readSymbolsStatement() error {
	switch {
	case r.isIdent("virtual_modifiers"):
		return r.readVirtualModifiers()
	case (r.isIdent("name") || r.isIdent("groupname")) && r.peekAt(1).text == "[":
		r.pos += 2
		group, ok := r.readIndex("Group")
		if r.accept("]") && r.accept("=") && ok && group <= maxGroups && r.peek().kind == tokenString {
			for uint32(len(r.groupNames)) < group {
				r.groupNames = append(r.groupNames, "")
			}
			r.groupNames[group-1] = r.next().text
		}
	case r.isIdent("key") && r.peekAt(1).kind == tokenKeyName && r.peekAt(2).text == "{":
		name := r.keyName(r.peekAt(1).text)
		r.pos += 3
		key := readKey{name: name}
		if err := r.readKeyBody(&key); err != nil {
			return err
		}
		if i, ok := r.keyIndex[name]; ok {
			r.keys[i] = key
		} else {
			r.keyIndex[name] = len(r.keys)
			r.keys = append(r.keys, key)
		}
	case r.isIdent("modifier_map") || r.isIdent("mod_map") || r.isIdent("modmap"):
		r.pos++
		return r.readModMap()
	}
	return r.skipStatement()
}

// keyName answers the name of the key name names: name itself, or the key
// it is an alias of.
func (r *keymapReader) keyName(name string) string {
	if _, isKey := r.keycodes[name]; !isKey {
		if real, ok := r.aliases[name]; ok {
			return real
		}
	}
	return name
}

// readKeyBody reads a key's body, up to and past its closing brace.
func (r *keymapReader) readKeyBody(key *readKey) error {
	for {
		if r.accept("}") {
			return nil
		}
		if r.peek().kind == tokenEnd {
			return r.syntaxError("unterminated key")
		}
		if err := r.readKeyField(key); err != nil {
			return err
		}
		if !r.accept(",") && !r.isPunct("}") {
			if err := r.skipExpression(); err != nil {
				return err
			}
			if !r.accept(",") && !r.isPunct("}") {
				return r.syntaxError("expected , or }")
			}
		}
	}
}

// readKeyField reads one field of a key's body: a list of keysyms or
// actions for its next group, or a named field, skipping those lookups do
// not need.
func (r *keymapReader) readKeyField(key *readKey) error {
	if r.isPunct("[") {
		if r.isActionList() {
			key.defineActions(key.fieldGroup(groupActions, false, 0, true))
			return r.skipBalanced()
		}
		group, ok := key.fieldGroup(groupSymbols, false, 0, true)
		return r.readSymbols(key, group, ok)
	}
	set := true
	if r.accept("!") {
		set = false
	}
	t := r.next()
	if t.kind != tokenIdent {
		return r.syntaxError("expected a key's field")
	}
	field := strings.ToLower(t.text)
	group, hasGroup, groupOK := uint32(0), false, true
	if r.accept("[") {
		hasGroup = true
		group, groupOK = r.readIndex("Group")
		groupOK = groupOK && group >= 1 && group <= maxGroups
		if err := r.expect("]"); err != nil {
			return err
		}
		group--
	}
	if !r.accept("=") {
		key.setGroupsField(field, set)
		return nil
	}
	switch field {
	case "type":
		if r.peek().kind != tokenString || !groupOK {
			return nil
		}
		name := r.next().text
		if !hasGroup {
			key.defaultType, key.hasDefaultType = name, true
			return nil
		}
		key.growTo(group + 1)
		key.groups[group].keyType = name
		key.groups[group].defined |= groupType
	case "symbols":
		group, groupOK = key.fieldGroup(groupSymbols, hasGroup, group, groupOK)
		return r.readSymbols(key, group, groupOK)
	case "actions":
		key.defineActions(key.fieldGroup(groupActions, hasGroup, group, groupOK))
	case "vmods", "virtualmods", "virtualmodifiers":
		mask, ok, err := r.readMask(modifiersVirtual)
		if err != nil {
			return err
		}
		if ok {
			key.virtualMods, key.hasVirtualMods = mask, true
		}
	case "repeating", "repeats", "repeat":
		if t := r.peek(); t.kind == tokenIdent && strings.EqualFold(t.text, "default") {
			r.pos++
			key.repeat = repeatDefault
		} else if set, ok := r.readBool(); ok && set {
			key.repeat = repeatYes
		} else if ok {
			key.repeat = repeatNo
		}
	case "groupswrap", "wrapgroups", "groupsclamp", "clampgroups":
		if set, ok := r.readBool(); ok {
			key.setGroupsField(field, set)
		}
	case "groupsredirect", "redirectgroups":
		if redirect, ok := r.readIndex("Group"); ok && redirect >= 1 && redirect <= maxGroups {
			key.outOfRange, key.redirect = rangeRedirect, redirect-1
		}
	}
	return nil
}

// isActionList answers whether the bracket at the reader's position opens a
// list of actions rather than of keysyms.
func (r *keymapReader) isActionList() bool {
	for offset := 1; ; offset++ {
		t := r.peekAt(offset)
		switch {
		case t.kind == tokenIdent && r.peekAt(offset+1).text == "(":
			return true
		case t.kind == tokenPunct && (t.text == "{" || t.text == ","):
		default:
			return false
		}
	}
}

// readSymbols reads a list of keysyms into the key's group, ignoring it where
// ok is false or the group already has its keysyms.
func (r *keymapReader) readSymbols(key *readKey, group uint32, ok bool) error {
	if err := r.expect("["); err != nil {
		return err
	}
	var levels [][]Keysym
	for !r.accept("]") {
		if r.peek().kind == tokenEnd {
			return r.syntaxError("unterminated keysyms")
		}
		var level []Keysym
		switch {
		case r.accept("{"):
			for !r.accept("}") {
				if r.peek().kind == tokenEnd {
					return r.syntaxError("unterminated keysyms")
				}
				if keysym, found := r.readKeysym(); found {
					level = appendKeysyms(level, keysym)
				} else if r.peek().kind == tokenString {
					level = appendStringKeysyms(level, r.next().text)
				} else if !r.accept(",") {
					return r.syntaxError("expected a keysym")
				}
			}
		case r.peek().kind == tokenString:
			level = appendStringKeysyms(level, r.next().text)
		default:
			keysym, found := r.readKeysym()
			if !found {
				return r.syntaxError("expected a keysym")
			}
			level = appendKeysyms(level, keysym)
		}
		levels = append(levels, level)
		if !r.accept(",") && !r.isPunct("]") {
			return r.syntaxError("expected , or ]")
		}
	}
	if !ok || key.groups[group].defined&groupSymbols != 0 {
		return nil
	}
	for len(levels) > 0 && len(levels[len(levels)-1]) == 0 {
		levels = levels[:len(levels)-1]
	}
	g := &key.groups[group]
	g.defined |= groupSymbols
	g.levels = levels
	return nil
}

// appendKeysyms appends keysym to a level's keysyms, dropping NoSymbol.
func appendKeysyms(level []Keysym, keysym Keysym) []Keysym {
	if keysym == NoSymbol {
		return level
	}
	return append(level, keysym)
}

// appendStringKeysyms appends the keysyms of text's characters to a level's
// keysyms.
func appendStringKeysyms(level []Keysym, text string) []Keysym {
	for _, c := range text {
		level = appendKeysyms(level, runeKeysym(c))
	}
	return level
}

// readKeysym reads a keysym, as libxkbcommon's parser does: a name, Any or
// NoSymbol for none, None or VoidSymbol, a digit for its character, or a
// number for its value. A name it does not know is NoSymbol. It answers false
// at a token that is no keysym.
func (r *keymapReader) readKeysym() (Keysym, bool) {
	t := r.peek()
	switch t.kind {
	case tokenIdent:
		r.pos++
		switch {
		case strings.EqualFold(t.text, "any"), strings.EqualFold(t.text, "nosymbol"):
			return NoSymbol, true
		case strings.EqualFold(t.text, "none"), strings.EqualFold(t.text, "voidsymbol"):
			return keysymVoidSymbol, true
		}
		return keysymFromName(t.text), true
	case tokenNumber:
		r.pos++
		switch {
		case t.digit:
			return Keysym('0' + t.value), true
		case t.value < 0 || t.value > int64(keysymMax):
			return NoSymbol, true
		}
		return Keysym(t.value), true
	}
	return NoSymbol, false
}

// readModMap reads a modifier_map statement's modifier and keys.
func (r *keymapReader) readModMap() error {
	t := r.next()
	if t.kind != tokenIdent {
		return r.skipStatement()
	}
	modifier := noModifier
	if !strings.EqualFold(t.text, "none") {
		modifier = r.modifierIndex(t.text, modifiersReal)
		if modifier == noModifier {
			return r.skipStatement()
		}
	}
	if err := r.expect("{"); err != nil {
		return err
	}
	for !r.accept("}") {
		if r.peek().kind == tokenEnd {
			return r.syntaxError("unterminated modifier map")
		}
		if r.accept(",") {
			continue
		}
		if t := r.peek(); t.kind == tokenKeyName {
			r.pos++
			r.addModMap(readModMap{modifier: modifier, keyName: t.text})
		} else if keysym, ok := r.readKeysym(); ok {
			if keysym != NoSymbol {
				r.addModMap(readModMap{modifier: modifier, keysym: keysym, byKeysym: true})
			}
		} else {
			return r.syntaxError("expected a key or a keysym")
		}
	}
	return r.skipStatement()
}

// addModMap adds m, moving to its modifier a key, or a keysym, an earlier
// one names for another.
func (r *keymapReader) addModMap(m readModMap) {
	for i := range r.modMaps {
		old := &r.modMaps[i]
		if old.byKeysym == m.byKeysym && old.keyName == m.keyName && old.keysym == m.keysym {
			old.modifier = m.modifier
			return
		}
	}
	r.modMaps = append(r.modMaps, m)
}

// readVirtualModifiers reads a virtual_modifiers statement, declaring each
// modifier it names and the mapping it gives one.
func (r *keymapReader) readVirtualModifiers() error {
	r.pos++
	for {
		t := r.next()
		if t.kind != tokenIdent {
			return r.syntaxError("expected a virtual modifier")
		}
		index := r.modifierIndex(t.text, modifiersBoth)
		if index == noModifier && len(r.modifierNames) < 32 {
			index = len(r.modifierNames)
			r.modifierNames = append(r.modifierNames, t.text)
			r.mappings = append(r.mappings, 0)
		}
		if r.accept("=") {
			mask, ok, err := r.readMask(modifiersReal)
			if err != nil {
				return err
			}
			if ok && index >= 8 {
				r.mappings[index-8] = mask
			}
		}
		if !r.accept(",") {
			return r.skipStatement()
		}
	}
}

// modifierIndex answers the index of the modifier named name of the kinds
// kinds, noModifier for none.
func (r *keymapReader) modifierIndex(name string, kinds int) int {
	for i, n := range r.modifierNames {
		if n != name {
			continue
		}
		if i < 8 && kinds&modifiersReal != 0 || i >= 8 && kinds&modifiersVirtual != 0 {
			return i
		}
	}
	return noModifier
}

// readMask reads a mask of modifiers of the kinds kinds: names, all, none and
// numbers, joined by + and taken away by -. It answers false for a
// name it does not know, past the expression.
func (r *keymapReader) readMask(kinds int) (uint32, bool, error) {
	mask, ok, err := r.readMaskTerm(kinds)
	if err != nil {
		return 0, false, err
	}
	for r.isPunct("+") || r.isPunct("-") {
		remove := r.next().text == "-"
		term, termOK, err := r.readMaskTerm(kinds)
		if err != nil {
			return 0, false, err
		}
		if remove {
			mask &^= term
		} else {
			mask |= term
		}
		ok = ok && termOK
	}
	return mask, ok, nil
}

// readMaskTerm reads one term of a mask.
func (r *keymapReader) readMaskTerm(kinds int) (uint32, bool, error) {
	t := r.next()
	switch {
	case t.kind == tokenNumber:
		return uint32(t.value), t.value >= 0 && t.value <= 0xffffffff, nil
	case t.kind == tokenIdent && strings.EqualFold(t.text, "all"):
		return realModifiers, true, nil
	case t.kind == tokenIdent && strings.EqualFold(t.text, "none"):
		return 0, true, nil
	case t.kind == tokenIdent:
		index := r.modifierIndex(t.text, kinds)
		return 1 << max(index, 0), index != noModifier, nil
	case t.kind == tokenPunct && t.text == "(":
		mask, ok, err := r.readMask(kinds)
		if err != nil {
			return 0, false, err
		}
		return mask, ok, r.expect(")")
	}
	return 0, false, r.syntaxError("expected a modifier mask")
}

// readIndex reads a group's or a level's index from 1: a number, or the
// prefix and a number, such as Group2 or Level3, whatever its case.
func (r *keymapReader) readIndex(prefix string) (uint32, bool) {
	t := r.peek()
	switch t.kind {
	case tokenNumber:
		r.pos++
		return uint32(t.value), t.value >= 1 && t.value <= 0xffff
	case tokenIdent:
		if len(t.text) <= len(prefix) || !strings.EqualFold(t.text[:len(prefix)], prefix) {
			return 0, false
		}
		value, err := strconv.ParseUint(t.text[len(prefix):], 10, 16)
		if err != nil || value < 1 {
			return 0, false
		}
		r.pos++
		return uint32(value), true
	}
	return 0, false
}

// readBool reads a boolean: true, yes or on, or false, no or off, whatever
// their case.
func (r *keymapReader) readBool() (bool, bool) {
	t := r.peek()
	if t.kind != tokenIdent {
		return false, false
	}
	for _, word := range [...]string{"true", "yes", "on", "false", "no", "off"} {
		if strings.EqualFold(t.text, word) {
			r.pos++
			return word == "true" || word == "yes" || word == "on", true
		}
	}
	return false, false
}

// fieldGroup answers the group a field of the key's goes to: the group its
// index names, ok where the index is one, or with no index, the key's first
// group whose field is not yet given.
func (key *readKey) fieldGroup(field uint8, hasIndex bool, index uint32, ok bool) (uint32, bool) {
	if !hasIndex {
		return key.nextGroup(field)
	}
	if ok {
		key.growTo(index + 1)
	}
	return index, ok
}

// defineActions marks the key's group as given its actions, where ok.
func (key *readKey) defineActions(group uint32, ok bool) {
	if ok {
		key.groups[group].defined |= groupActions
	}
}

// nextGroup answers the key's first group whose field is not yet given,
// growing its groups for a new one, and false past the last group allowed.
func (key *readKey) nextGroup(field uint8) (uint32, bool) {
	for i := range key.groups {
		if key.groups[i].defined&field == 0 {
			return uint32(i), true
		}
	}
	if len(key.groups) >= maxGroups {
		return 0, false
	}
	key.growTo(uint32(len(key.groups)) + 1)
	return uint32(len(key.groups) - 1), true
}

// growTo grows the key's groups to count.
func (key *readKey) growTo(count uint32) {
	if key.groups == nil {
		key.groups = make([]readGroup, 0, maxGroups)
	}
	for uint32(len(key.groups)) < count {
		key.groups = append(key.groups, readGroup{})
	}
}

// setGroupsField sets what a layout past the key's groups picks by the
// boolean field groupsWrap or groupsClamp, or their other names.
func (key *readKey) setGroupsField(field string, set bool) {
	switch field {
	case "groupswrap", "wrapgroups":
		key.outOfRange = rangeClamp
		if set {
			key.outOfRange = rangeWrap
		}
	case "groupsclamp", "clampgroups":
		key.outOfRange = rangeWrap
		if set {
			key.outOfRange = rangeClamp
		}
	}
}
