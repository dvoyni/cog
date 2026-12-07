package xkb

import (
	"os/exec"
	"path/filepath"
	"testing"

	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
	"github.com/dvoyni/cog/plugins/platformnative/internal/xvfb"
)

// serverKeymaps are the recorded keymaps xkbcomp loads into an X server
// alike. Left out are us, which it loads into no Xvfb, a key naming a type
// it does not send, the first layout of us-ru-de being the same; the
// pretty-printed dump, one of whose keys it compiles otherwise than
// libxkbcommon, where it compiles the plain dump of the same keymap alike;
// and crafted, written by hand for libxkbcommon, which it does not compile.
var serverKeymaps = []string{"us-ru-de", "fr-usintl-gr", "deneo-il-th", "jp-ara-camultix", "czqwerty-hu-lt"}

// TestAServerKeymapAnswersAsLibxkbcommon loads each of serverKeymaps with
// xkbcomp into a fresh X server of the test's own, since a server's keymap
// is every client's and what xkbcomp loads depends on the keymap it
// replaces, reads it back with XkbGetMap, and looks every key of it up in
// every layout with every mask of real modifiers libxkbcommon was asked
// about: each answers the keysym and the label libxkbcommon did. Which of a
// key's groups a layout picks is not compared: xkbcomp keeps a key's groups
// that are all alike as one, as Right Alt's in fr-usintl-gr, where
// libxkbcommon keeps each. It skips where Xvfb or xkbcomp is not installed.
func TestAServerKeymapAnswersAsLibxkbcommon(t *testing.T) {
	xkbcomp, err := exec.LookPath("xkbcomp")
	if err != nil {
		t.Skip("xkbcomp is not installed")
	}
	for _, name := range serverKeymaps {
		t.Run(name, func(t *testing.T) {
			display := xvfb.Start(t)
			conn, err := x11.Dial(display)
			if err != nil {
				t.Fatal(err)
			}
			defer conn.Close()
			path := filepath.Join("testdata", "keymap", name+".xkb")
			if output, err := exec.Command(xkbcomp, "-w", "0", path, display).CombinedOutput(); err != nil {
				t.Fatalf("xkbcomp does not load it: %v: %s", err, output)
			}
			var keymap Keymap
			var readErr error
			if err := conn.GetKeymap(func(_ uint64, reply []byte) {
				if reply[0] == x11.KindError {
					readErr = x11.ErrorOf(reply)
					return
				}
				readErr = keymap.ReadServerKeymap(reply)
			}, 0); err != nil {
				t.Fatal(err)
			}
			if err := conn.Sync(); err != nil {
				t.Fatal(err)
			}
			if readErr != nil {
				t.Fatal(readErr)
			}
			compareServerKeymap(t, &keymap, readKeymapAnswers(t, filepath.Join("testdata", "keymap", name+".answers")))
		})
	}
}

// compareServerKeymap fails t where keymap, read from an X server, answers
// another keysym or label than libxkbcommon did in answers, for the
// keycodes an X server has and the masks of real modifiers alone.
func compareServerKeymap(t *testing.T, keymap *Keymap, answers keymapAnswers) {
	t.Helper()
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
	for keycode := uint32(8); keycode < 256; keycode++ {
		key, ok := answers.keys[keycode]
		if !ok {
			continue
		}
		for _, l := range key.layouts {
			wantLabel := key.labels[l.group]
			if wantLabel < 0x20 || wantLabel >= 0x7f && wantLabel < 0xa0 {
				wantLabel = 0
			}
			if got := keymap.Label(keycode, l.layout); got != wantLabel {
				mismatch("Label(%d, %d) = %q, libxkbcommon %q", keycode, l.layout, got, wantLabel)
			}
			for i, mask := range answers.masks {
				if mask > realModifiers {
					continue
				}
				want := NoSymbol
				if keysyms := key.groups[l.group]; l.levels[i] < uint32(len(keysyms)) {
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
}
