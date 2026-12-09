//go:build amd64 || arm64

package host

import (
	"errors"
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
)

// recordingActivity is an activity as host calls it, in place of a Java one:
// it records each call made of it, and fails to open URLs where openFails is
// set.
type recordingActivity struct {
	calls     []string
	openFails bool
}

func (a *recordingActivity) finish() { a.calls = append(a.calls, "finish") }

func (a *recordingActivity) openURL(url string) error {
	a.calls = append(a.calls, "open "+url)
	if a.openFails {
		return errors.New("no app opens it")
	}
	return nil
}

func (a *recordingActivity) setKeyboardShown(shown bool) bool {
	if shown {
		a.calls = append(a.calls, "show keyboard")
	} else {
		a.calls = append(a.calls, "hide keyboard")
	}
	return true
}

func (a *recordingActivity) requestOrientations(screenOrientation int32) {
	switch screenOrientation {
	case screenOrientationUserLandscape:
		a.calls = append(a.calls, "userLandscape")
	case screenOrientationUserPortrait:
		a.calls = append(a.calls, "userPortrait")
	default:
		a.calls = append(a.calls, "fullUser")
	}
}

func (a *recordingActivity) setScreenKeptOn(keptOn bool) {
	if keptOn {
		a.calls = append(a.calls, "keep screen on")
	} else {
		a.calls = append(a.calls, "let screen sleep")
	}
}

func (a *recordingActivity) deleteReference() { a.calls = append(a.calls, "delete reference") }

// takeCalls answers the calls made of a since the last takeCalls, and
// forgets them.
func (a *recordingActivity) takeCalls() []string {
	calls := a.calls
	a.calls = nil
	return calls
}

// keepFirstActivity makes a recording activity the one alive, at id 1, as
// the first ANativeActivity_onCreate does, and answers it; the test's end
// forgets it, what it held and kept, and the records it left.
func keepFirstActivity(t *testing.T) *recordingActivity {
	t.Helper()
	activity := &recordingActivity{}
	currentActivity.keep(1, activity)
	t.Cleanup(func() {
		currentActivity = currentActivityState{}
		receivedRecords.Drain(nil)
	})
	return activity
}

// pushKeyboardInsets pushes the records Java's main thread pushes for a
// window of 800 by 1600 pixels at a scale of 2, the on-screen keyboard
// covering its bottom 600.
func pushKeyboardInsets() {
	receivedRecords.Push(androidRecord{kind: androidRecordResize, sizes: androidSizes{
		size:        platform.Size{Width: 400, Height: 800},
		framebuffer: platform.Size{Width: 800, Height: 1600},
		scale:       2,
	}})
	receivedRecords.Push(androidRecord{kind: androidRecordInsets, insets: androidInsets{keyboard: pixelInsets{bottom: 600}, width: 800, height: 1600}})
}

func TestAnActivityMadeAgainIsAskedAgainAndReportsNothing(t *testing.T) {
	windows, _, window := openAndroidWindow(t)
	activity := keepFirstActivity(t)
	keyboard := androidOnScreenKeyboard{}
	keyboard.Show(window, platform.Rect{})
	if err := windows.Change(window, platform.WindowEntry{}, platform.WindowEntry{Orientations: platform.OrientationFlagPortrait}); err != nil {
		t.Fatal(err)
	}
	pushKeyboardInsets()
	windows.Pump(nil)
	activity.takeCalls()

	receivedRecords.Push(androidRecord{kind: androidRecordActivityDestroyed})
	receivedRecords.Push(androidRecord{kind: androidRecordActivityCreated})
	changes := windows.Pump(nil)

	if len(changes) != 0 {
		t.Errorf("an activity destroyed and made again reported %+v, want nothing", changes)
	}
	if calls, want := activity.takeCalls(), []string{"show keyboard", "userPortrait"}; !slices.Equal(calls, want) {
		t.Errorf("the activity made again was asked %q, want %q", calls, want)
	}
	if area := keyboard.CoveredArea(window); area != (platform.Rect{}) {
		t.Errorf("CoveredArea after the activity's end answered %+v, want it empty until the next insets", area)
	}
}

func TestACallMadeWhileNoActivityLivesIsMadeOnTheNext(t *testing.T) {
	windows, _, window := openAndroidWindow(t)
	first := keepFirstActivity(t)
	windows.Pump(nil)
	currentActivity.end(1, false)
	first.takeCalls()

	shown := androidOnScreenKeyboard{}.Show(window, platform.Rect{})
	requestOrientations(platform.OrientationFlagLandscape)
	err := urlOpener{}.Open("https://example.com")
	currentActivity.finish()
	next := &recordingActivity{}
	currentActivity.keep(2, next)
	keptCalls := next.takeCalls()
	windows.Pump(nil)

	if !shown || err != nil {
		t.Errorf("while no activity lived Show answered %v and Open %v, want true and nil", shown, err)
	}
	if calls := first.takeCalls(); len(calls) != 0 {
		t.Errorf("the activity ended was asked %q, want nothing", calls)
	}
	if want := []string{"open https://example.com", "finish"}; !slices.Equal(keptCalls, want) {
		t.Errorf("the next activity was asked %q as it was made, want %q", keptCalls, want)
	}
	if calls, want := next.takeCalls(), []string{"show keyboard", "userLandscape"}; !slices.Equal(calls, want) {
		t.Errorf("the next activity was asked %q as the pump decoded it, want %q", calls, want)
	}
}

func TestAnEarlierActivitysLateEndLeavesTheNextAlive(t *testing.T) {
	_, _, window := openAndroidWindow(t)
	first := keepFirstActivity(t)
	next := &recordingActivity{}

	currentActivity.keep(2, next)
	currentActivity.end(1, false)
	androidOnScreenKeyboard{}.Show(window, platform.Rect{})

	if calls, want := first.takeCalls(), []string{"delete reference"}; !slices.Equal(calls, want) {
		t.Errorf("the activity replaced was asked %q, want %q", calls, want)
	}
	if calls, want := next.takeCalls(), []string{"show keyboard"}; !slices.Equal(calls, want) {
		t.Errorf("the next activity was asked %q, want %q", calls, want)
	}
}

func TestEveryActivityKeepsTheScreenOnWhileHostKeepsTheDeviceAwake(t *testing.T) {
	first := keepFirstActivity(t)
	firstCalls := first.takeCalls()
	androidDeviceSleep{}.SetDeviceSleepAllowed(false)
	awakeCalls := first.takeCalls()
	currentActivity.end(1, false)
	next := &recordingActivity{}
	currentActivity.keep(2, next)
	nextCalls := next.takeCalls()
	androidDeviceSleep{}.SetDeviceSleepAllowed(true)

	if len(firstCalls) != 0 {
		t.Errorf("the first activity was asked %q as it was made, before the device was kept awake, want nothing", firstCalls)
	}
	if want := []string{"keep screen on"}; !slices.Equal(awakeCalls, want) {
		t.Errorf("the activity alive was asked %q as the device was kept awake, want %q", awakeCalls, want)
	}
	if want := []string{"keep screen on"}; !slices.Equal(nextCalls, want) {
		t.Errorf("an activity made while the device is kept awake was asked %q, want %q", nextCalls, want)
	}
	if calls, want := next.takeCalls(), []string{"let screen sleep"}; !slices.Equal(calls, want) {
		t.Errorf("the activity alive was asked %q as the device's sleep was allowed, want %q", calls, want)
	}
}
