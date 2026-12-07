// Command record writes the keymaps the keymap reader is tested on, and
// libxkbcommon's answers about them, through purego with no cgo.
//
// Each keymap is the research's (cog#1259): compiled from its layouts,
// variants and options under the evdev rules and the pc105 model with
// xkb_keymap_new_from_names, and dumped with xkb_keymap_get_as_string at
// format version 1, as a Wayland compositor sends it, into <name>.xkb. One is
// dumped pretty, with every type and interpretation kept, for keysyms by
// name. crafted.xkb, written by hand, holds what the dumps seldom do. Each
// keymap's answers, from its text compiled with
// xkb_keymap_new_from_string as a client compiles it, go into
// <name>.answers, as tab-separated lines:
//
//	layouts <count> <name of each layout>...
//	mods <mask> <Caps Lock active> <Num Lock active>
//	key <keycode> <repeats> <group count>
//	group <keycode> <group> <the first keysym of each level>... <its level one keysym's code point>
//	layout <keycode> <layout> <the key's group> <the level of each mask, a digit each, in the mods lines' order>
//
// Every keycode with a group is recorded, and every layout from 0 to one past
// the last. Keysyms and masks are hexadecimal, levels and flags decimal.
// keysyms.answers holds, for each keysym name xkbcommon-keysyms.h defines and
// a few more, its keysym and code point:
//
//	keysym <name> <keysym> <code point>
//
// It runs on a system with libxkbcommon and xkeyboard-config installed, such
// as macOS with Homebrew's, from the package's directory:
//
//	go run ./testdata/keymap/record -library /opt/homebrew/lib/libxkbcommon.dylib -header /opt/homebrew/include/xkbcommon/xkbcommon-keysyms.h
package main

import (
	"bufio"
	"flag"
	"fmt"
	"log"
	"os"
	"path/filepath"
	"regexp"
	"runtime"
	"strings"

	"github.com/ebitengine/purego"
)

// keymap is one keymap recorded: its file's name and how it is compiled.
type keymap struct {
	name    string
	layout  string
	variant string
	options string
	pretty  bool
}

// keymaps are the research's keymaps: Weston's default, and the five
// multi-layout keymaps it compared, one of them dumped pretty too.
var keymaps = []keymap{
	{name: "us", layout: "us"},
	{name: "us-ru-de", layout: "us,ru,de"},
	{name: "fr-usintl-gr", layout: "fr,us,gr", variant: ",intl,", options: "lv3:ralt_switch,caps:shiftlock"},
	{name: "fr-usintl-gr-pretty", layout: "fr,us,gr", variant: ",intl,", options: "lv3:ralt_switch,caps:shiftlock", pretty: true},
	{name: "deneo-il-th", layout: "de,il,th", variant: "neo,,"},
	{name: "jp-ara-camultix", layout: "jp,ara,ca", variant: ",,multix"},
	{name: "czqwerty-hu-lt", layout: "cz,hu,lt", variant: "qwerty,,", options: "numpad:mac"},
}

// handwritten are the keymaps written by hand, whose answers alone the
// recorder writes.
var handwritten = []string{"crafted"}

// masks are the modifier masks each key's level is recorded for: none, each
// real modifier, Level3, Level5 and Num Lock with and without Shift and Caps
// Lock, every modifier, and virtual modifiers' own bits.
var masks = []uint32{
	0x0, 0x1, 0x2, 0x3, 0x4, 0x8, 0x10, 0x11, 0x12, 0x13, 0x20, 0x21,
	0x40, 0x80, 0x81, 0x82, 0x83, 0x90, 0xa0, 0xa1, 0xff,
	0x100, 0x101, 0x400, 0x4000, 0x8000,
}

// extraNames are keysym names beside the header's: code points, values and
// XF86_ names, and ones that name none.
var extraNames = []string{
	"U0041", "U00e9", "U00E9", "U0100", "U20ac", "U1F600", "U10ffff", "U110000", "U0008", "U007f", "U0000", "U",
	"0x61", "0x1008ff01", "0x20000000", "0x", "XF86_AudioMute", "XF86_Nothing", "Nothing", "a b",
}

// The libxkbcommon functions the recorder calls.
var (
	contextNew          func(flags int32) uintptr
	keymapNewFromNames  func(context uintptr, names *ruleNames, flags int32) uintptr
	keymapNewFromString func(context uintptr, text string, format, flags int32) uintptr
	keymapGetAsString2  func(keymap uintptr, format, flags int32) string
	keymapMinKeycode    func(keymap uintptr) uint32
	keymapMaxKeycode    func(keymap uintptr) uint32
	keymapNumLayouts    func(keymap uintptr) uint32
	keymapLayoutName    func(keymap uintptr, layout uint32) string
	keymapLayoutsForKey func(keymap uintptr, keycode uint32) uint32
	keymapLevelsForKey  func(keymap uintptr, keycode, layout uint32) uint32
	keymapSymsByLevel   func(keymap uintptr, keycode, layout, level uint32, syms **uint32) int32
	keymapKeyRepeats    func(keymap uintptr, keycode uint32) int32
	keymapModIndex      func(keymap uintptr, name string) uint32
	stateNew            func(keymap uintptr) uintptr
	stateUpdateMask     func(state uintptr, depressed, latched, locked, depressedLayout, latchedLayout, lockedLayout uint32) int32
	stateKeyLayout      func(state uintptr, keycode uint32) uint32
	stateKeyLevel       func(state uintptr, keycode, layout uint32) uint32
	stateModIsActive    func(state uintptr, index uint32, component int32) int32
	keysymToUTF32       func(keysym uint32) uint32
	keysymFromName      func(name string, flags int32) uint32
)

// ruleNames is libxkbcommon's struct xkb_rule_names.
type ruleNames struct {
	rules, model, layout, variant, options *byte
}

// libxkbcommon's constants the recorder passes.
const (
	formatTextV1        = 1
	serializePretty     = 1 << 0
	serializeKeepUnused = 1 << 1
	modsEffective       = 1 << 3
	modInvalid          = 0xffffffff
)

// nameLine matches a keysym's name in xkbcommon-keysyms.h.
var nameLine = regexp.MustCompile(`(?m)^#define XKB_KEY_(\w+)\s+0x`)

func main() {
	library := flag.String("library", "/opt/homebrew/lib/libxkbcommon.dylib", "libxkbcommon's shared library")
	header := flag.String("header", "/opt/homebrew/include/xkbcommon/xkbcommon-keysyms.h", "libxkbcommon's xkbcommon-keysyms.h")
	output := flag.String("output", "testdata/keymap", "the directory to write into")
	flag.Parse()
	handle, err := purego.Dlopen(*library, purego.RTLD_NOW|purego.RTLD_GLOBAL)
	if err != nil {
		log.Fatal(err)
	}
	for name, fn := range map[string]any{
		"xkb_context_new":                  &contextNew,
		"xkb_keymap_new_from_names":        &keymapNewFromNames,
		"xkb_keymap_new_from_string":       &keymapNewFromString,
		"xkb_keymap_get_as_string2":        &keymapGetAsString2,
		"xkb_keymap_min_keycode":           &keymapMinKeycode,
		"xkb_keymap_max_keycode":           &keymapMaxKeycode,
		"xkb_keymap_num_layouts":           &keymapNumLayouts,
		"xkb_keymap_layout_get_name":       &keymapLayoutName,
		"xkb_keymap_num_layouts_for_key":   &keymapLayoutsForKey,
		"xkb_keymap_num_levels_for_key":    &keymapLevelsForKey,
		"xkb_keymap_key_get_syms_by_level": &keymapSymsByLevel,
		"xkb_keymap_key_repeats":           &keymapKeyRepeats,
		"xkb_keymap_mod_get_index":         &keymapModIndex,
		"xkb_state_new":                    &stateNew,
		"xkb_state_update_mask":            &stateUpdateMask,
		"xkb_state_key_get_layout":         &stateKeyLayout,
		"xkb_state_key_get_level":          &stateKeyLevel,
		"xkb_state_mod_index_is_active":    &stateModIsActive,
		"xkb_keysym_to_utf32":              &keysymToUTF32,
		"xkb_keysym_from_name":             &keysymFromName,
	} {
		purego.RegisterLibFunc(fn, handle, name)
	}
	context := contextNew(0)
	if context == 0 {
		log.Fatal("record: no xkb_context")
	}
	for _, k := range keymaps {
		text := compile(context, k)
		if err := os.WriteFile(filepath.Join(*output, k.name+".xkb"), []byte(text), 0o644); err != nil {
			log.Fatal(err)
		}
		record(context, text, filepath.Join(*output, k.name+".answers"))
	}
	for _, name := range handwritten {
		text, err := os.ReadFile(filepath.Join(*output, name+".xkb"))
		if err != nil {
			log.Fatal(err)
		}
		record(context, string(text), filepath.Join(*output, name+".answers"))
	}
	recordKeysyms(*header, filepath.Join(*output, "keysyms.answers"))
}

// compile answers k's keymap dumped as a compositor sends it.
func compile(context uintptr, k keymap) string {
	var pinner runtime.Pinner
	defer pinner.Unpin()
	cString := func(s string) *byte {
		b := append([]byte(s), 0)
		pinner.Pin(&b[0])
		return &b[0]
	}
	names := ruleNames{cString("evdev"), cString("pc105"), cString(k.layout), cString(k.variant), cString(k.options)}
	compiled := keymapNewFromNames(context, &names, 0)
	if compiled == 0 {
		log.Fatalf("record: %s does not compile", k.name)
	}
	var flags int32
	if k.pretty {
		flags = serializePretty | serializeKeepUnused
	}
	return keymapGetAsString2(compiled, formatTextV1, flags)
}

// record writes libxkbcommon's answers about text to path.
func record(context uintptr, text, path string) {
	compiled := keymapNewFromString(context, text, formatTextV1, 0)
	if compiled == 0 {
		log.Fatalf("record: %s's dump does not compile", path)
	}
	state := stateNew(compiled)
	file, err := os.Create(path)
	if err != nil {
		log.Fatal(err)
	}
	w := bufio.NewWriter(file)
	layouts := keymapNumLayouts(compiled)
	fmt.Fprintf(w, "layouts\t%d", layouts)
	for layout := range layouts {
		fmt.Fprintf(w, "\t%s", keymapLayoutName(compiled, layout))
	}
	fmt.Fprintln(w)
	numLock := keymapModIndex(compiled, "NumLock")
	for _, mask := range masks {
		stateUpdateMask(state, mask, 0, 0, 0, 0, 0)
		num := int32(0)
		if numLock != modInvalid {
			num = stateModIsActive(state, numLock, modsEffective)
		}
		fmt.Fprintf(w, "mods\t%#x\t%d\t%d\n", mask, stateModIsActive(state, 1, modsEffective), num)
	}
	for keycode := keymapMinKeycode(compiled); keycode <= keymapMaxKeycode(compiled); keycode++ {
		groups := keymapLayoutsForKey(compiled, keycode)
		repeats := keymapKeyRepeats(compiled, keycode)
		if groups == 0 && repeats == 0 {
			continue
		}
		fmt.Fprintf(w, "key\t%d\t%d\t%d\n", keycode, repeats, groups)
		for group := range groups {
			fmt.Fprintf(w, "group\t%d\t%d", keycode, group)
			var label uint32
			for level := range keymapLevelsForKey(compiled, keycode, group) {
				var syms *uint32
				first := uint32(0)
				if keymapSymsByLevel(compiled, keycode, group, level, &syms) > 0 {
					first = *syms
				}
				if level == 0 {
					label = keysymToUTF32(first)
				}
				fmt.Fprintf(w, "\t%#x", first)
			}
			fmt.Fprintf(w, "\t%#x\n", label)
		}
		if groups == 0 {
			continue
		}
		for layout := range layouts + 1 {
			stateUpdateMask(state, 0, 0, 0, 0, 0, layout)
			group := stateKeyLayout(state, keycode)
			var levels strings.Builder
			for _, mask := range masks {
				stateUpdateMask(state, mask, 0, 0, 0, 0, layout)
				fmt.Fprintf(&levels, "%d", stateKeyLevel(state, keycode, group))
			}
			fmt.Fprintf(w, "layout\t%d\t%d\t%d\t%s\n", keycode, layout, group, levels.String())
		}
	}
	if err := w.Flush(); err != nil {
		log.Fatal(err)
	}
	if err := file.Close(); err != nil {
		log.Fatal(err)
	}
}

// recordKeysyms writes each keysym name's keysym and code point to path.
func recordKeysyms(header, path string) {
	contents, err := os.ReadFile(header)
	if err != nil {
		log.Fatal(err)
	}
	var names []string
	for _, match := range nameLine.FindAllStringSubmatch(string(contents), -1) {
		names = append(names, match[1])
	}
	file, err := os.Create(path)
	if err != nil {
		log.Fatal(err)
	}
	w := bufio.NewWriter(file)
	for _, name := range append(names, extraNames...) {
		keysym := keysymFromName(name, 0)
		fmt.Fprintf(w, "keysym\t%s\t%#x\t%#x\n", name, keysym, keysymToUTF32(keysym))
	}
	if err := w.Flush(); err != nil {
		log.Fatal(err)
	}
	if err := file.Close(); err != nil {
		log.Fatal(err)
	}
}
