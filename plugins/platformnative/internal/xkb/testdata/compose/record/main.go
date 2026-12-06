// Command record writes answers.txt, libxkbcommon's answers for the Compose
// files beside it, which the Compose reader's tests compare with. Run it from
// the xkb package's folder, on macOS with Homebrew's libxkbcommon or on Linux
// with the system's, as
//
//	go run ./testdata/compose/record
//
// It reads each file through xkb_compose_table_new_from_buffer, in
// testdata/compose, where the edge files' includes are read from, and writes:
//
//   - "table NAME" and every sequence of its table as libxkbcommon's table
//     iterator gives them, "entry KEYSYMS : KEYSYM TEXT", or "table NAME
//     failed" for a file libxkbcommon refuses;
//   - for each sequence, a feed: the sequence as is, or with a modifier put
//     in, a keysym changed, keysyms added or the sequence cut short and another
//     after it, chosen by a seeded generator, and libxkbcommon's answer at each
//     keysym, "feed KEYSYMS : STEPS";
//   - "name NAME KEYSYM", xkb_keysym_from_name's answers for names that test
//     its notations.
//
// A step is I for a keysym passed over, N, C or X for nothing, composing and
// cancelled, and D:KEYSYM:TEXT for composed, TEXT what
// xkb_compose_state_get_utf8 answers. Texts are quoted as Go quotes them, a
// space as \x20, so that no field holds a space.
//
// It also checks that libxkbcommon answers every name of xkbcommon-keysyms.h
// as the header defines it, the names testdata/keysym/generate generates
// the readers' table from, and stops if one differs.
package main

import (
	"bufio"
	"fmt"
	"log"
	"math/rand/v2"
	"os"
	"regexp"
	"runtime"
	"strconv"
	"strings"
	"unsafe"

	"github.com/ebitengine/purego"
)

// files are the Compose files recorded, relative to testdata/compose.
var files = []string{
	"en_US.UTF-8/Compose",
	"edge/Compose",
	"edge/TenErrors",
	"edge/TooManyErrors",
	"edge/BadInclude",
	"edge/IncludeLoop",
	"edge/Utf16",
	"edge/ByteOrderMark",
}

// names test xkb_keysym_from_name's notations.
var names = []string{
	"a", "A", "eacute", "Eacute", "EACUTE", "NoSymbol", "VoidSymbol", "Multi_key", "dead_acute",
	"U", "U0", "U8", "U9", "UA", "Ub", "UD", "U1b", "U1f", "U20", "U41", "U7e", "U7f", "U80", "U9f", "Ua0",
	"Ue9", "U00e9", "U00E9", "U0000e9", "U000000e9", "U100", "U20ac", "U20AC", "u20ac", "Ud800",
	"U10ffff", "U110000", "U1F600", "U+20AC", "U20acx", "Ufffffffff",
	"0x", "0x0", "0x41", "0X41", "0x20ac", "0x1008ff01", "0x1fffffff", "0x20000000", "0xffffffff",
	"0x123456789", "0x41g",
	"XF86AudioMute", "XF86_AudioMute", "XF86_Switch_VT_1", "XF86Switch_VT_1", "XF86_", "XF86_Nothing",
	"", "Shift", "Shift_L", "include", "None",
}

const library = "libxkbcommon"

func libraryPaths() []string {
	if runtime.GOOS == "darwin" {
		return []string{"/opt/homebrew/lib/libxkbcommon.dylib", "/usr/local/lib/libxkbcommon.dylib"}
	}
	return []string{"libxkbcommon.so.0"}
}

var (
	contextNew          func(flags int32) uintptr
	tableNewFromBuffer  func(context uintptr, buffer *byte, length uintptr, locale string, format, flags int32) uintptr
	tableUnref          func(table uintptr)
	iteratorNew         func(table uintptr) uintptr
	iteratorNext        func(iterator uintptr) uintptr
	iteratorFree        func(iterator uintptr)
	entrySequence       func(entry uintptr, length *uintptr) uintptr
	entryKeysym         func(entry uintptr) uint32
	entryUTF8           func(entry uintptr) string
	stateNew            func(table uintptr, flags int32) uintptr
	stateUnref          func(state uintptr)
	stateReset          func(state uintptr)
	stateFeed           func(state uintptr, keysym uint32) int32
	stateGetStatus      func(state uintptr) int32
	stateGetUTF8        func(state uintptr, buffer *byte, size uintptr) int32
	stateGetOneSym      func(state uintptr) uint32
	keysymFromName      func(name string, flags int32) uint32
	keysymsHeaderDefine = regexp.MustCompile(`^#define XKB_KEY_([A-Za-z0-9_]+)\s+0x([0-9a-fA-F]+)`)
)

type entry struct {
	sequence []uint32
	keysym   uint32
	text     string
}

func main() {
	var handle uintptr
	var err error
	for _, path := range libraryPaths() {
		if handle, err = purego.Dlopen(path, purego.RTLD_NOW|purego.RTLD_GLOBAL); err == nil {
			break
		}
	}
	if err != nil {
		log.Fatalf("no %s: %v", library, err)
	}
	for name, function := range map[string]any{
		"xkb_context_new":                   &contextNew,
		"xkb_compose_table_new_from_buffer": &tableNewFromBuffer,
		"xkb_compose_table_unref":           &tableUnref,
		"xkb_compose_table_iterator_new":    &iteratorNew,
		"xkb_compose_table_iterator_next":   &iteratorNext,
		"xkb_compose_table_iterator_free":   &iteratorFree,
		"xkb_compose_table_entry_sequence":  &entrySequence,
		"xkb_compose_table_entry_keysym":    &entryKeysym,
		"xkb_compose_table_entry_utf8":      &entryUTF8,
		"xkb_compose_state_new":             &stateNew,
		"xkb_compose_state_unref":           &stateUnref,
		"xkb_compose_state_reset":           &stateReset,
		"xkb_compose_state_feed":            &stateFeed,
		"xkb_compose_state_get_status":      &stateGetStatus,
		"xkb_compose_state_get_utf8":        &stateGetUTF8,
		"xkb_compose_state_get_one_sym":     &stateGetOneSym,
		"xkb_keysym_from_name":              &keysymFromName,
	} {
		purego.RegisterLibFunc(function, handle, name)
	}

	checkHeader()
	if err := os.Chdir("testdata/compose"); err != nil {
		log.Fatal(err)
	}
	context := contextNew(0)
	out, err := os.Create("answers.txt")
	if err != nil {
		log.Fatal(err)
	}
	w := bufio.NewWriter(out)
	fmt.Fprintln(w, "# libxkbcommon's answers for the Compose files here, written by ./record; do not edit.")
	random := rand.New(rand.NewPCG(1301, 1258))
	for _, name := range files {
		recordTable(w, context, name, random)
	}
	for _, name := range names {
		fmt.Fprintf(w, "name %s %#x\n", quote(name), keysymFromName(name, 0))
	}
	if err := w.Flush(); err != nil {
		log.Fatal(err)
	}
	if err := out.Close(); err != nil {
		log.Fatal(err)
	}
}

// checkHeader stops if libxkbcommon answers a name of xkbcommon-keysyms.h
// other than the header defines it.
func checkHeader() {
	for _, path := range []string{
		"/usr/include/xkbcommon/xkbcommon-keysyms.h",
		"/opt/homebrew/include/xkbcommon/xkbcommon-keysyms.h",
		"/usr/local/include/xkbcommon/xkbcommon-keysyms.h",
	} {
		header, err := os.ReadFile(path)
		if err != nil {
			continue
		}
		count := 0
		for line := range strings.SplitSeq(string(header), "\n") {
			match := keysymsHeaderDefine.FindStringSubmatch(line)
			if match == nil {
				continue
			}
			want, _ := strconv.ParseUint(match[2], 16, 32)
			if got := keysymFromName(match[1], 0); uint64(got) != want {
				log.Fatalf("%s: libxkbcommon answers %#x, the header %#x", match[1], got, want)
			}
			count++
		}
		log.Printf("libxkbcommon answers all %d names of %s as it defines them", count, path)
		return
	}
	log.Fatal("no xkbcommon-keysyms.h to check")
}

func recordTable(w *bufio.Writer, context uintptr, name string, random *rand.Rand) {
	source, err := os.ReadFile(name)
	if err != nil {
		log.Fatal(err)
	}
	source = append(source, 0) // a pointer to the first byte even when empty
	table := tableNewFromBuffer(context, &source[0], uintptr(len(source)-1), "en_US.UTF-8", 1, 0)
	runtime.KeepAlive(source)
	if table == 0 {
		fmt.Fprintf(w, "table %s failed\n", name)
		return
	}
	defer tableUnref(table)
	fmt.Fprintf(w, "table %s\n", name)

	var entries []entry
	iterator := iteratorNew(table)
	for e := iteratorNext(iterator); e != 0; e = iteratorNext(iterator) {
		var length uintptr
		pointer := entrySequence(e, &length)
		sequence := append([]uint32(nil), unsafe.Slice((*uint32)(unsafe.Pointer(pointer)), length)...)
		entries = append(entries, entry{sequence, entryKeysym(e), entryUTF8(e)})
	}
	iteratorFree(iterator)
	for _, e := range entries {
		fmt.Fprintf(w, "entry %s : %#x %s\n", keysyms(e.sequence), e.keysym, quote(e.text))
	}

	pool := keysymPool(entries)
	state := stateNew(table, 0)
	defer stateUnref(state)
	for _, e := range entries {
		feed := mutate(e.sequence, entries, pool, random)
		stateReset(state)
		var steps []string
		for _, keysym := range feed {
			steps = append(steps, step(state, keysym))
		}
		fmt.Fprintf(w, "feed %s : %s\n", keysyms(feed), strings.Join(steps, " "))
	}
}

// modifiers are put into feeds, which libxkbcommon passes over.
var modifiers = []uint32{0xffe1, 0xffe4, 0xfe03, 0xff7f, 0xff7e, 0xffeb}

// keysymPool are the keysyms of every sequence and some that are in none.
func keysymPool(entries []entry) []uint32 {
	seen := map[uint32]bool{}
	var pool []uint32
	for _, e := range entries {
		for _, keysym := range e.sequence {
			if !seen[keysym] {
				seen[keysym] = true
				pool = append(pool, keysym)
			}
		}
	}
	return append(pool, 0x41, 0xff0d, 0x10020ac, 0x1fffffff)
}

func mutate(sequence []uint32, entries []entry, pool []uint32, random *rand.Rand) []uint32 {
	feed := append([]uint32(nil), sequence...)
	switch r := random.IntN(100); {
	case r < 40:
	case r < 55:
		at := random.IntN(len(feed) + 1)
		feed = append(feed[:at], append([]uint32{modifiers[random.IntN(len(modifiers))]}, feed[at:]...)...)
	case r < 75:
		feed[random.IntN(len(feed))] = pool[random.IntN(len(pool))]
	case r < 90:
		for range 1 + random.IntN(3) {
			feed = append(feed, pool[random.IntN(len(pool))])
		}
	default:
		feed = feed[:random.IntN(len(feed))]
		feed = append(feed, entries[random.IntN(len(entries))].sequence...)
	}
	return feed
}

func step(state uintptr, keysym uint32) string {
	if stateFeed(state, keysym) == 0 {
		return "I"
	}
	switch status := stateGetStatus(state); status {
	case 0:
		return "N"
	case 1:
		return "C"
	case 3:
		return "X"
	case 2:
		var buffer [256]byte
		n := stateGetUTF8(state, &buffer[0], uintptr(len(buffer)))
		return fmt.Sprintf("D:%#x:%s", stateGetOneSym(state), quote(string(buffer[:n])))
	default:
		log.Fatalf("status %d", status)
		return ""
	}
}

func keysyms(sequence []uint32) string {
	var b strings.Builder
	for i, keysym := range sequence {
		if i > 0 {
			b.WriteByte(' ')
		}
		fmt.Fprintf(&b, "%#x", keysym)
	}
	return b.String()
}

func quote(text string) string {
	return strings.ReplaceAll(strconv.Quote(text), " ", `\x20`)
}
