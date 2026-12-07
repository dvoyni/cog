package xkb

import (
	"bufio"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"testing"
)

// recordedKeymaps are the keymaps testdata/keymap/record recorded
// libxkbcommon's answers about.
var recordedKeymaps = []string{
	"us", "us-ru-de", "fr-usintl-gr", "fr-usintl-gr-pretty", "deneo-il-th",
	"jp-ara-camultix", "czqwerty-hu-lt", "crafted",
}

// maxMismatches is how many mismatches a test reports of one keymap before
// it stops.
const maxMismatches = 20

// keymapAnswers are libxkbcommon's answers about a keymap, as recorded.
type keymapAnswers struct {
	layoutNames []string
	masks       []uint32
	capsLock    []bool
	numLock     []bool
	keys        map[uint32]*keyAnswers
}

// keyAnswers are libxkbcommon's answers about a key.
type keyAnswers struct {
	repeats bool
	// groups are each group's first keysym of each level, and labels each
	// group's level one keysym's code point.
	groups [][]Keysym
	labels []rune
	// layouts are, by layout, the key's group it picks and the level each
	// mask picks in it.
	layouts []layoutAnswers
}

// layoutAnswers are libxkbcommon's answers about a key in a layout.
type layoutAnswers struct {
	layout uint32
	group  uint32
	levels []uint32
}

func TestTheKeymapReaderAnswersAsLibxkbcommon(t *testing.T) {
	for _, name := range recordedKeymaps {
		t.Run(name, func(t *testing.T) {
			text, err := os.ReadFile(filepath.Join("testdata", "keymap", name+".xkb"))
			if err != nil {
				t.Fatal(err)
			}
			keymap, err := ReadKeymap(text)
			if err != nil {
				t.Fatal(err)
			}
			answers := readKeymapAnswers(t, filepath.Join("testdata", "keymap", name+".answers"))
			mismatches := 0
			mismatch := func(format string, args ...any) {
				t.Helper()
				mismatches++
				if mismatches <= maxMismatches {
					t.Errorf(format, args...)
				}
			}
			if keymap.Layouts() != uint32(len(answers.layoutNames)) {
				mismatch("Layouts() = %d, libxkbcommon %d", keymap.Layouts(), len(answers.layoutNames))
			}
			for layout, want := range answers.layoutNames {
				if got := keymap.LayoutName(uint32(layout)); got != want {
					mismatch("LayoutName(%d) = %q, libxkbcommon %q", layout, got, want)
				}
			}
			for i, mask := range answers.masks {
				if got := keymap.CapsLock(mask); got != answers.capsLock[i] {
					mismatch("CapsLock(%#x) = %t, libxkbcommon %t", mask, got, answers.capsLock[i])
				}
				if got := keymap.NumLock(mask); got != answers.numLock[i] {
					mismatch("NumLock(%#x) = %t, libxkbcommon %t", mask, got, answers.numLock[i])
				}
			}
			for keycode := range uint32(1024) {
				key, ok := answers.keys[keycode]
				if !ok {
					if key, _ := keymap.keyLayout(keycode, 0); key != nil || keymap.Repeats(keycode) || keymap.Keysym(keycode, 0, 0) != NoSymbol {
						mismatch("key %d is in the keymap, not in libxkbcommon's", keycode)
					}
					continue
				}
				if got := keymap.Repeats(keycode); got != key.repeats {
					mismatch("Repeats(%d) = %t, libxkbcommon %t", keycode, got, key.repeats)
				}
				keymapKey := keymap.key(keycode)
				for group, keysyms := range key.groups {
					if levels := keymap.keyLevels(keymapKey, uint32(group)); levels != uint32(len(keysyms)) {
						mismatch("key %d group %d has %d levels, libxkbcommon %d", keycode, group, levels, len(keysyms))
					}
					for level, want := range keysyms {
						if got := keymap.levelKeysym(keymapKey, uint32(group), uint32(level)); got != want {
							mismatch("key %d group %d level %d is %#x, libxkbcommon %#x", keycode, group, level, got, want)
						}
					}
				}
				for _, l := range key.layouts {
					found, group := keymap.keyLayout(keycode, l.layout)
					if found == nil || group != l.group {
						mismatch("key %d layout %d picks group %d (%t), libxkbcommon %d", keycode, l.layout, group, found != nil, l.group)
						continue
					}
					wantLabel := key.labels[group]
					if wantLabel < 0x20 || wantLabel >= 0x7f && wantLabel < 0xa0 {
						wantLabel = 0
					}
					if got := keymap.Label(keycode, l.layout); got != wantLabel {
						mismatch("Label(%d, %d) = %q, libxkbcommon %q", keycode, l.layout, got, wantLabel)
					}
					for i, mask := range answers.masks {
						if got := keymap.keyLevel(found, group, mask); got != l.levels[i] {
							mismatch("key %d layout %d mods %#x picks level %d, libxkbcommon %d", keycode, l.layout, mask, got, l.levels[i])
						}
						want := NoSymbol
						if keysyms := key.groups[group]; l.levels[i] < uint32(len(keysyms)) {
							want = keysyms[l.levels[i]]
						}
						if got := keymap.Keysym(keycode, l.layout, mask); got != want {
							mismatch("Keysym(%d, %d, %#x) = %#x, libxkbcommon %#x", keycode, l.layout, mask, got, want)
						}
					}
				}
			}
			if mismatches > maxMismatches {
				t.Errorf("and %d mismatches more", mismatches-maxMismatches)
			}
		})
	}
}

func TestKeysymNamesAndCharactersAreLibxkbcommons(t *testing.T) {
	file, err := os.Open(filepath.Join("testdata", "keymap", "keysyms.answers"))
	if err != nil {
		t.Fatal(err)
	}
	defer file.Close()
	scanner := bufio.NewScanner(file)
	for scanner.Scan() {
		fields := strings.Split(scanner.Text(), "\t")
		name, keysym, codepoint := fields[1], Keysym(parseRecorded(t, fields[2])), rune(parseRecorded(t, fields[3]))
		if got := keysymFromName(name); got != keysym {
			t.Errorf("keysymFromName(%q) = %#x, libxkbcommon %#x", name, got, keysym)
		}
		if got := KeysymRune(keysym); got != codepoint {
			t.Errorf("KeysymRune(%#x) = %#x, libxkbcommon %#x", keysym, got, codepoint)
		}
	}
	if err := scanner.Err(); err != nil {
		t.Fatal(err)
	}
}

func TestLookingAKeyUpAllocatesNothing(t *testing.T) {
	text, err := os.ReadFile(filepath.Join("testdata", "keymap", "us-ru-de.xkb"))
	if err != nil {
		t.Fatal(err)
	}
	keymap, err := ReadKeymap(text)
	if err != nil {
		t.Fatal(err)
	}
	var keysym Keysym
	var label rune
	var flags bool
	allocations := testing.AllocsPerRun(100, func() {
		for keycode := uint32(8); keycode < 256; keycode++ {
			for layout := range uint32(4) {
				keysym ^= keymap.Keysym(keycode, layout, 0x81)
				label ^= keymap.Label(keycode, layout)
			}
			flags = flags != (keymap.Repeats(keycode) || keymap.CapsLock(keycode) || keymap.NumLock(keycode) || keymap.RealModifiers(keycode) != 0)
		}
		label ^= KeysymRune(keysym)
	})
	if allocations != 0 {
		t.Errorf("a lookup allocates %v times", allocations)
	}
}

// TestTheRealModifiersOfAVirtualOneAreThoseItMapsTo reads the US keymap,
// whose virtual modifiers are NumLock, Alt, LevelThree and Super from bit 8,
// mapped to Mod2, Mod1, Mod5 and Mod4: a mask's real modifiers keep its
// real ones and take each virtual one's.
func TestTheRealModifiersOfAVirtualOneAreThoseItMapsTo(t *testing.T) {
	text, err := os.ReadFile(filepath.Join("testdata", "keymap", "us.xkb"))
	if err != nil {
		t.Fatal(err)
	}
	keymap, err := ReadKeymap(text)
	if err != nil {
		t.Fatal(err)
	}
	const shift, control, mod1, mod2, mod4, mod5 = 0x1, 0x4, 0x8, 0x10, 0x40, 0x80
	for _, test := range []struct{ mask, want uint32 }{
		{0, 0},
		{shift | control, shift | control},
		{1 << 8, mod2},
		{1 << 9, mod1},
		{1 << 10, mod5},
		{1 << 11, mod4},
		{shift | 1<<9 | 1<<11, shift | mod1 | mod4},
	} {
		if got := keymap.RealModifiers(test.mask); got != test.want {
			t.Errorf("RealModifiers(%#x) = %#x, want %#x", test.mask, got, test.want)
		}
	}
}

func BenchmarkReadingAKeymap(b *testing.B) {
	text, err := os.ReadFile(filepath.Join("testdata", "keymap", "us-ru-de.xkb"))
	if err != nil {
		b.Fatal(err)
	}
	b.ReportAllocs()
	for b.Loop() {
		if _, err := ReadKeymap(text); err != nil {
			b.Fatal(err)
		}
	}
}

func BenchmarkLookingAKeyUp(b *testing.B) {
	text, err := os.ReadFile(filepath.Join("testdata", "keymap", "us-ru-de.xkb"))
	if err != nil {
		b.Fatal(err)
	}
	keymap, err := ReadKeymap(text)
	if err != nil {
		b.Fatal(err)
	}
	var keysym Keysym
	b.ReportAllocs()
	for i := uint32(0); b.Loop(); i++ {
		keysym ^= keymap.Keysym(38+i%20, i%3, 0x81)
	}
	_ = keysym
}

func TestReadingAKeymapThatIsNoneFails(t *testing.T) {
	for _, text := range []string{
		`xkb_keymap {`,
		`xkb_keymap { xkb_symbols { key <A> { [ a ] }; };`,
		`xkb_keymap { xkb_symbols { name[1] = "unterminated; }; };`,
		`xkb_keymap { xkb_keycodes { <A = 9; }; };`,
		`xkb_keymap { xkb_keycodes { <A> = 9 @ }; };`,
		`{`,
	} {
		if _, err := ReadKeymap([]byte(text)); err == nil {
			t.Errorf("ReadKeymap(%q) succeeds", text)
		}
	}
}

func TestAKeymapIsReadUpToItsNULByte(t *testing.T) {
	text := []byte("xkb_keymap { xkb_keycodes { <A> = 9; }; xkb_symbols { key <A> { [ a ] }; }; };\x00garbage {")
	keymap, err := ReadKeymap(text)
	if err != nil {
		t.Fatal(err)
	}
	if got := keymap.Keysym(9, 0, 0); got != 'a' {
		t.Errorf("Keysym(9, 0, 0) = %#x, want a", got)
	}
}

// readKeymapAnswers reads the answers recorded at path.
func readKeymapAnswers(t *testing.T, path string) keymapAnswers {
	t.Helper()
	file, err := os.Open(path)
	if err != nil {
		t.Fatal(err)
	}
	defer file.Close()
	answers := keymapAnswers{keys: map[uint32]*keyAnswers{}}
	scanner := bufio.NewScanner(file)
	for scanner.Scan() {
		fields := strings.Split(scanner.Text(), "\t")
		switch fields[0] {
		case "layouts":
			answers.layoutNames = fields[2:]
		case "mods":
			answers.masks = append(answers.masks, uint32(parseRecorded(t, fields[1])))
			answers.capsLock = append(answers.capsLock, fields[2] == "1")
			answers.numLock = append(answers.numLock, fields[3] == "1")
		case "key":
			answers.keys[uint32(parseRecorded(t, fields[1]))] = &keyAnswers{repeats: fields[2] == "1"}
		case "group":
			key := answers.keys[uint32(parseRecorded(t, fields[1]))]
			var keysyms []Keysym
			for _, field := range fields[3 : len(fields)-1] {
				keysyms = append(keysyms, Keysym(parseRecorded(t, field)))
			}
			key.groups = append(key.groups, keysyms)
			key.labels = append(key.labels, rune(parseRecorded(t, fields[len(fields)-1])))
		case "layout":
			key := answers.keys[uint32(parseRecorded(t, fields[1]))]
			l := layoutAnswers{layout: uint32(parseRecorded(t, fields[2])), group: uint32(parseRecorded(t, fields[3]))}
			for _, digit := range fields[4] {
				l.levels = append(l.levels, uint32(digit-'0'))
			}
			key.layouts = append(key.layouts, l)
		default:
			t.Fatalf("%s: unknown line %q", path, scanner.Text())
		}
	}
	if err := scanner.Err(); err != nil {
		t.Fatal(err)
	}
	return answers
}

// parseRecorded parses a recorded number, decimal or 0x hexadecimal.
func parseRecorded(t *testing.T, field string) uint64 {
	t.Helper()
	value, err := strconv.ParseUint(field, 0, 64)
	if err != nil {
		t.Fatal(err)
	}
	return value
}

// keyLevels answers how many levels the key's group has.
func (k *Keymap) keyLevels(key *keymapKey, group uint32) uint32 {
	return k.types[k.groups[key.firstGroup+group].keyType].levels
}

func TestStatementsTheReaderCannotUseAreSkipped(t *testing.T) {
	text := []byte(`xkb_keymap {
		xkb_keycodes { <A> = 9; <B> = 10; unknown statement = [ 1 ]; };
		xkb_geometry "pc" { shape "NORM" { { [ 18, 18 ] } }; };
		xkb_symbols { ) ; key <A> { [ a ], overlay1 = <B> }; ] ; key <B> { [ b ] }; };
	};`)
	keymap, err := ReadKeymap(text)
	if err != nil {
		t.Fatal(err)
	}
	if a, b := keymap.Keysym(9, 0, 0), keymap.Keysym(10, 0, 0); a != 'a' || b != 'b' {
		t.Errorf("keys 9 and 10 type %#x and %#x, want a and b", a, b)
	}
}
