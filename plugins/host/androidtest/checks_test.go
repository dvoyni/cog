package androidtest

import (
	"fmt"
	"math"
	"os"
	"regexp"
	"strconv"
	"strings"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// TestMain runs the checks and uninstalls the test game where one installed
// it.
func TestMain(m *testing.M) {
	code := m.Run()
	if connectedDevice != nil {
		if _, err := connectedDevice.runADB("uninstall", gameIdentifier); err != nil {
			fmt.Fprintln(os.Stderr, err)
		}
	}
	os.Exit(code)
}

// TestTap checks a tap at the window's middle: the first finger enters the
// pointer as touch, presses and releases KeyMouseLeft where it touched, and
// leaves.
func TestTap(t *testing.T) {
	g := launchGame(t)
	x := g.framebuffer.Width / 2
	y := g.framebuffer.Height / 2
	g.device.run(t, "shell", "input", "tap", strconv.Itoa(x), strconv.Itoa(y))
	touch := fmt.Sprintf("PointerKind:%d", input.PointerKindTouch)
	_, matches := g.expect(t,
		`^event input\.PointerEnterEvent .*`+touch+`\}$`,
		`^event input\.KeyEvent .*Key:KeyMouseLeft Pressed:true .*Position:\{X:([\d.]+) Y:([\d.]+)\} `+touch+` `,
		`^event input\.KeyEvent .*Key:KeyMouseLeft Pressed:false .*`+touch+` `,
		`^event input\.PointerLeaveEvent `,
	)
	pressedX, _ := strconv.ParseFloat(matches[1].submatches[1], 64)
	pressedY, _ := strconv.ParseFloat(matches[1].submatches[2], 64)
	tappedX := float64(x) / g.scale
	tappedY := float64(y) / g.scale
	if math.Abs(pressedX-tappedX) > 1 || math.Abs(pressedY-tappedY) > 1 {
		t.Errorf("the tap at %d, %d px pressed at %v, %v, not at %v, %v in window space", x, y, pressedX, pressedY, tappedX, tappedY)
	}
}

// TestBack checks back: KeyBrowserBack pressed and released, the game kept
// in front, as a key pressed after it shows.
func TestBack(t *testing.T) {
	g := launchGame(t)
	g.press(t, "KEYCODE_BACK", "KEYCODE_A")
	readLines, _ := g.expect(t,
		`^event input\.KeyEvent .*Key:KeyBrowserBack Pressed:true `,
		`^event input\.KeyEvent .*Key:KeyBrowserBack Pressed:false `,
		`^event input\.KeyEvent .*Key:KeyA Pressed:true `,
	)
	left := regexp.MustCompile(`^event platform\.(ApplicationSuspendedEvent|CloseRequestedEvent|WindowClosedEvent) `)
	for _, line := range readLines {
		if left.MatchString(line.message) {
			t.Errorf("back left the game: %s", line.message)
		}
	}
}

// TestHomeAndReturn checks going home and coming back: the window resized to
// 0x0, its native handle emptied and the suspend, then the resume, a native
// handle and the window's size.
func TestHomeAndReturn(t *testing.T) {
	g := launchGame(t)
	g.goHome(t)
	g.device.run(t, "shell", "am", "start", "-W", "-n", gameActivity)
	g.expect(t, resumePatterns...)
}

// TestTrimMemory checks a trim of memory at TRIM_MEMORY_BACKGROUND, which
// Android sends only to an app in the background, publishing
// LowMemoryEvent.
func TestTrimMemory(t *testing.T) {
	g := launchGame(t)
	g.goHome(t)
	g.device.run(t, "shell", "am", "send-trim-memory", gameIdentifier, "BACKGROUND")
	g.expect(t, `^event platform\.LowMemoryEvent \{\}$`)
}

// TestTypedText checks input text, with the on-screen keyboard the game
// shows on KeyE: the text reaches the game as typed characters through the
// hidden field the keyboard types into.
func TestTypedText(t *testing.T) {
	g := launchGame(t)
	g.press(t, "KEYCODE_E")
	g.expect(t, `^game keyboard shown true$`)
	waitFor(t, "the on-screen keyboard shown", func() bool {
		return strings.Contains(g.device.run(t, "shell", "dumpsys", "input_method"), "mInputShown=true")
	})
	g.device.run(t, "shell", "input", "text", "hello")
	var patterns []string
	for _, character := range "hello" {
		patterns = append(patterns, fmt.Sprintf(`^event input\.TextEvent .*Char:%d\}$`, character))
	}
	g.expect(t, patterns...)
}

// TestKeysWithNoScanCode checks keys input keyevent sends, which carry no
// scan code, placed by their key codes at their US places, and the volume
// keys left to the phone, reporting nothing: the music volume they change
// is put back.
func TestKeysWithNoScanCode(t *testing.T) {
	g := launchGame(t)
	volumePattern := regexp.MustCompile(`volume is (\d+) in range`)
	volume := volumePattern.FindStringSubmatch(g.device.run(t, "shell", "cmd", "media_session", "volume", "--stream", "3", "--get"))
	if volume == nil {
		t.Fatal("cmd media_session printed no music volume")
	}
	t.Cleanup(func() {
		g.device.run(t, "shell", "cmd", "media_session", "volume", "--stream", "3", "--set", volume[1])
	})
	g.press(t, "KEYCODE_VOLUME_DOWN", "KEYCODE_VOLUME_UP", "KEYCODE_A", "KEYCODE_1", "KEYCODE_ENTER", "KEYCODE_DPAD_LEFT")
	var patterns []string
	sentKeys := map[string]bool{}
	for _, key := range []input.Key{input.KeyA, input.Key1, input.KeyEnter, input.KeyLeft} {
		sentKeys[key.String()] = true
		patterns = append(patterns,
			fmt.Sprintf(`^event input\.KeyEvent .*Key:%v Pressed:true `, key),
			fmt.Sprintf(`^event input\.KeyEvent .*Key:%v Pressed:false `, key))
	}
	readLines, _ := g.expect(t, patterns...)
	keyLine := regexp.MustCompile(`^event input\.KeyEvent .*Key:(\w+) `)
	for _, line := range readLines {
		if key := keyLine.FindStringSubmatch(line.message); key != nil && !sentKeys[key[1]] {
			t.Errorf("a key no key code sent was reported, as the volume keys may be: %s", line.message)
		}
	}
}

// TestTurn checks a quarter turn and a half turn through user_rotation, with
// auto-rotate off, so that the setting turns the display: landscape, the
// sizes swapped and a new safe area, then reversed landscape, with a new
// safe area and no resize. The rotation settings are put back.
func TestTurn(t *testing.T) {
	d := requireDevice(t)
	d.putSettingUntilCleanup(t, "system", "accelerometer_rotation", "0")
	d.putSettingUntilCleanup(t, "system", "user_rotation", "0")
	g := launchGame(t)
	if g.framebuffer.Width > g.framebuffer.Height {
		t.Skipf("the display is landscape at ROTATION_0, %v, not a phone's portrait", g.framebuffer)
	}
	d.run(t, "shell", "settings", "put", "system", "user_rotation", "1")
	g.expect(t,
		fmt.Sprintf(`^event platform\.OrientationEvent .*Orientation:%d Reversed:false\}$`, platform.OrientationFlagLandscape),
		fmt.Sprintf(`^event platform\.ResizeEvent .*FramebufferSize:\{Width:%d Height:%d\}`, g.framebuffer.Height, g.framebuffer.Width),
		`^event platform\.SafeAreaEvent `,
	)
	d.run(t, "shell", "settings", "put", "system", "user_rotation", "3")
	readLines, _ := g.expect(t,
		fmt.Sprintf(`^event platform\.OrientationEvent .*Orientation:%d Reversed:true\}$`, platform.OrientationFlagLandscape),
		`^event platform\.SafeAreaEvent `,
	)
	for _, line := range readLines {
		if strings.HasPrefix(line.message, "event platform.ResizeEvent ") {
			t.Errorf("a half turn resized the window: %s", line.message)
		}
	}
}

// TestURL checks opening URLs: one of a scheme no app takes answers an
// error, and an https one opens, an app coming over the game.
func TestURL(t *testing.T) {
	g := launchGame(t)
	g.press(t, "KEYCODE_N")
	_, matches := g.expect(t, `^game url \S+ opened: (.*)$`)
	if matches[0].submatches[1] == "<nil>" {
		t.Error("a URL no app takes opened")
	}
	g.press(t, "KEYCODE_U")
	g.expect(t, `^game url \S+ opened: <nil>$`, `^event platform\.ApplicationSuspendedEvent `)
}

// TestRecreatedActivity checks an activity Android makes again while the
// process lives, with "Don't keep activities" on: going home and back is an
// ordinary trip, the game not started again. It skips where the device made
// no activity again. The developer option is put back.
func TestRecreatedActivity(t *testing.T) {
	d := requireDevice(t)
	code, missing := d.findAlwaysFinishTransaction(t)
	if missing != "" {
		t.Skipf("no way to turn on \"Don't keep activities\": %s", missing)
	}
	alwaysFinish := d.readSetting(t, "global", "always_finish_activities")
	t.Cleanup(func() {
		restored := "0"
		if alwaysFinish == "1" {
			restored = "1"
		}
		d.run(t, "shell", "service", "call", "activity", strconv.Itoa(code), "i32", restored)
		if alwaysFinish == "null" {
			d.run(t, "shell", "settings", "delete", "global", "always_finish_activities")
		}
	})
	g := launchGame(t)
	d.run(t, "shell", "service", "call", "activity", strconv.Itoa(code), "i32", "1")
	g.goHome(t)
	launch := d.run(t, "shell", "am", "start", "-W", "-n", gameActivity)
	if !strings.Contains(launch, "LaunchState: WARM") {
		t.Skipf("the device made no activity again, launching it so:\n%s", launch)
	}
	readLines, matches := g.expect(t, resumePatterns...)
	for _, line := range readLines {
		if line.message == "game started" {
			t.Error("the game started again in the activity made again")
		}
	}
	if matches[0].pid != g.pid {
		t.Errorf("the activity made again resumed the game in process %s, not %s", matches[0].pid, g.pid)
	}
}

// TestRemovedTask checks the game's task removed, as a swipe from the recent
// apps does: a forced close request, the game's end and its process gone.
func TestRemovedTask(t *testing.T) {
	g := launchGame(t)
	listed := g.device.run(t, "shell", "cmd", "activity", "stack", "list")
	rootTaskPattern := regexp.MustCompile(`RootTask id=(\d+)`)
	var rootTask string
	for _, line := range strings.Split(listed, "\n") {
		if match := rootTaskPattern.FindStringSubmatch(line); match != nil {
			rootTask = match[1]
		} else if strings.Contains(line, "taskId=") && strings.Contains(line, gameActivity) {
			break
		}
	}
	if rootTask == "" {
		t.Fatalf("cmd activity stack list lists no task of %s:\n%s", gameActivity, listed)
	}
	g.device.run(t, "shell", "cmd", "activity", "stack", "remove", rootTask)
	g.expect(t, `^event platform\.CloseRequestedEvent .*Forced:true\}$`, `^game ended$`)
	g.waitGone(t)
}

// TestGameEnd checks the game ending on its own, as it closes its window
// and terminates on KeyQ: its process ends, and a launch starts it in a new
// one.
func TestGameEnd(t *testing.T) {
	g := launchGame(t)
	g.press(t, "KEYCODE_Q")
	g.expect(t, `^game window closed and terminated$`, `^game ended$`)
	g.waitGone(t)
	g.device.run(t, "shell", "am", "start", "-W", "-n", gameActivity)
	_, matches := g.expect(t, launchPatterns...)
	if matches[0].pid == g.pid {
		t.Errorf("the game started again in its old process %s", g.pid)
	}
}
