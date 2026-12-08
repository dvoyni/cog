//go:build amd64 || arm64

package host

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

func TestAnEditIsItsBackspacesThenItsTypedText(t *testing.T) {
	windows, source, window := openAndroidWindow(t)

	recordTextEdit(2, []byte("hé😀"))
	windows.Pump(nil)
	changes := source.AppendChanges(nil)

	want := []input.Change{
		{Kind: input.ChangeKey, Window: window, Key: input.KeyBackspace, Pressed: true},
		{Kind: input.ChangeKey, Window: window, Key: input.KeyBackspace},
		{Kind: input.ChangeKey, Window: window, Key: input.KeyBackspace, Pressed: true},
		{Kind: input.ChangeKey, Window: window, Key: input.KeyBackspace},
		{Kind: input.ChangeText, Window: window, Char: 'h'},
		{Kind: input.ChangeText, Window: window, Char: 'é'},
		{Kind: input.ChangeText, Window: window, Char: '😀'},
	}
	if !slices.Equal(changes, want) {
		t.Errorf("an edit deleting 2 and inserting %q reported\n%+v\nwant\n%+v", "hé😀", changes, want)
	}
}

func TestTheCoveredAreaIsTheKeyboardsBandOfTheWindowOpen(t *testing.T) {
	windows, _, window := openAndroidWindow(t)
	var manager platform.WindowManager
	manager.Open(platform.WindowEntry{})
	other := manager.Open(platform.WindowEntry{})
	keyboard := androidOnScreenKeyboard{}

	receivedRecords.Push(androidRecord{kind: androidRecordResize, sizes: androidSizes{
		size:        platform.Size{Width: 400, Height: 800},
		framebuffer: platform.Size{Width: 800, Height: 1600},
		scale:       2,
	}})
	receivedRecords.Push(androidRecord{kind: androidRecordInsets, insets: androidInsets{keyboard: pixelInsets{bottom: 600}, width: 800, height: 1600}})
	windows.Pump(nil)

	want := platform.Rect{Y: 500, Width: 400, Height: 300}
	if area := keyboard.CoveredArea(window); area != want {
		t.Errorf("CoveredArea of the window open answered %+v, want %+v", area, want)
	}
	if area := keyboard.CoveredArea(other); area != (platform.Rect{}) {
		t.Errorf("CoveredArea of a window not open answered %+v, want the empty Rect", area)
	}

	receivedRecords.Push(androidRecord{kind: androidRecordInsets, insets: androidInsets{width: 800, height: 1600}})
	windows.Pump(nil)

	if area := keyboard.CoveredArea(window); area != (platform.Rect{}) {
		t.Errorf("CoveredArea once the keyboard went answered %+v, want the empty Rect", area)
	}
}

// TestShowAnswersWhetherAnActivityLives checks Show where an activity of
// host's Java class lives, as in the test binary cogship -test launches, and
// where none does, as in one run from adb's shell.
func TestShowAnswersWhetherAnActivityLives(t *testing.T) {
	_, _, window := openAndroidWindow(t)
	keyboard := androidOnScreenKeyboard{}
	endingProgram.mutex.Lock()
	alive := endingProgram.activity != nil
	endingProgram.mutex.Unlock()

	shown := keyboard.Show(window, platform.Rect{Width: 100, Height: 20})
	keyboard.Hide(window)

	if shown != alive {
		t.Errorf("Show with an activity alive %v answered %v, want %v", alive, shown, alive)
	}
}
