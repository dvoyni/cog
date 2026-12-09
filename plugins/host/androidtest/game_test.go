package androidtest

import (
	"bufio"
	"fmt"
	"os/exec"
	"regexp"
	"slices"
	"strconv"
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/platform"
)

// lineWait is how long a check waits for each line it expects the game to
// log, and for its process to end.
const lineWait = 10 * time.Second

// launchPatterns are the lines a launch waits for: the game started, its
// window's first size, in pixels with its scale, and the focus.
var launchPatterns = []string{
	`^game started$`,
	`^event platform\.ResizeEvent .*FramebufferSize:\{Width:(\d+) Height:(\d+)\} Scale:([\d.]+)\}$`,
	`^event platform\.FocusEvent .*Focused:true\}$`,
}

// suspendPatterns are the lines of the game going to the background: its
// window resized to 0x0, its native handle emptied and the suspend.
var suspendPatterns = []string{
	`^event platform\.ResizeEvent .*Size:\{Width:0 Height:0\}`,
	`^event platform\.NativeHandleEvent .*Window:0\}\}$`,
	`^event platform\.ApplicationSuspendedEvent \{\}$`,
}

// resumePatterns are the lines of the game coming back from the background:
// the resume, a native handle and the window's size, which is the one it
// left with unless the phone turned meanwhile.
var resumePatterns = []string{
	`^event platform\.ApplicationResumedEvent \{\}$`,
	fmt.Sprintf(`^event platform\.NativeHandleEvent .*Native:\{System:%d Display:0 Window:[1-9]\d*\}\}$`, platform.WindowSystemAndroid),
	`^event platform\.ResizeEvent .*FramebufferSize:\{Width:[1-9]\d* Height:[1-9]\d*\}`,
}

// game is the test game as launched on the device: what its processes log
// under CogLog from the launch on.
type game struct {
	device *device
	// lines is each line the game logged, in order.
	lines <-chan logLine
	// pid is the process the game was launched in.
	pid string
	// framebuffer is the window's size in pixels as it opened.
	framebuffer platform.Size
	// scale is the window's scale as it opened.
	scale float64
}

// launchGame launches the test game afresh on the device, stopped first,
// and answers it once it has its window's size and the focus; it is stopped
// again as t ends. It skips t where adb sees no device.
func launchGame(t *testing.T) *game {
	t.Helper()
	d := requireDevice(t)
	launchTime := strings.TrimSpace(d.run(t, "shell", "am force-stop "+gameIdentifier+" && date +%s.%N"))
	logcat := exec.Command(d.adb, "logcat", "-T", launchTime, "--uid="+d.uid, "-v", "threadtime", "CogLog:V", "*:S")
	logged, err := logcat.StdoutPipe()
	if err != nil {
		t.Fatal(err)
	}
	if err := logcat.Start(); err != nil {
		t.Fatal(err)
	}
	lines := make(chan logLine, 1024)
	go func() {
		defer close(lines)
		scanner := bufio.NewScanner(logged)
		for scanner.Scan() {
			if line, ok := readLogLine(strings.TrimRight(scanner.Text(), "\r")); ok {
				lines <- line
			}
		}
	}()
	t.Cleanup(func() {
		d.run(t, "shell", "am", "force-stop", gameIdentifier)
		logcat.Process.Kill()
		logcat.Wait()
	})
	g := &game{device: d, lines: lines}
	d.run(t, "shell", "am", "start", "-W", "-n", gameActivity)
	_, matches := g.expect(t, launchPatterns...)
	g.pid = matches[0].pid
	g.framebuffer.Width, _ = strconv.Atoi(matches[1].submatches[1])
	g.framebuffer.Height, _ = strconv.Atoi(matches[1].submatches[2])
	g.scale, _ = strconv.ParseFloat(matches[1].submatches[3], 32)
	return g
}

// expect reads the game's lines until each of patterns, in order, has
// matched one, each within lineWait of the one before, and answers every
// line it read and each pattern's match. It fails t, showing the lines read,
// where one does not come.
func (g *game) expect(t *testing.T, patterns ...string) ([]logLine, []expectedLine) {
	t.Helper()
	var readLines []logLine
	matches := make([]expectedLine, 0, len(patterns))
	for _, pattern := range patterns {
		expression := regexp.MustCompile(pattern)
		timeout := time.After(lineWait)
		for matched := false; !matched; {
			select {
			case line, open := <-g.lines:
				if !open {
					t.Fatalf("logcat ended before the game logged %q; it logged:\n%s", pattern, formatLines(readLines))
				}
				readLines = append(readLines, line)
				if submatches := expression.FindStringSubmatch(line.message); submatches != nil {
					matches = append(matches, expectedLine{pid: line.pid, submatches: submatches})
					matched = true
				}
			case <-timeout:
				t.Fatalf("the game logged no %q within %v; it logged:\n%s", pattern, lineWait, formatLines(readLines))
			}
		}
	}
	return readLines, matches
}

// press sends each key code, Android's KEYCODE_ name, to the device, which
// sends it, with no scan code, to the app in front.
func (g *game) press(t *testing.T, keyCodes ...string) {
	t.Helper()
	g.device.run(t, append([]string{"shell", "input", "keyevent"}, keyCodes...)...)
}

// goHome presses home and waits for the game to go to the background.
func (g *game) goHome(t *testing.T) {
	t.Helper()
	g.press(t, "KEYCODE_HOME")
	g.expect(t, suspendPatterns...)
}

// waitScreenKeptOn waits, at most lineWait, for the game's window to keep
// the screen on, FLAG_KEEP_SCREEN_ON among the flags dumpsys window lists
// for it, the window named for the activity alone, failing t where it does
// not.
func (g *game) waitScreenKeptOn(t *testing.T) {
	t.Helper()
	waitFor(t, "the game's window keeping the screen on", func() bool {
		gameWindow := g.device.run(t, "shell", "dumpsys", "window", gameActivity)
		for _, line := range strings.Split(gameWindow, "\n") {
			if flags, isFlags := strings.CutPrefix(strings.TrimSpace(line), "fl="); isFlags {
				return slices.Contains(strings.Fields(flags), "KEEP_SCREEN_ON")
			}
		}
		return false
	})
}

// waitGone waits, at most lineWait, for the process the game was launched in
// to end, failing t where it does not.
func (g *game) waitGone(t *testing.T) {
	t.Helper()
	waitFor(t, "the game's process "+g.pid+" gone", func() bool {
		running, _ := g.device.runADB("shell", "pidof", gameIdentifier)
		return !slices.Contains(strings.Fields(running), g.pid)
	})
}

// waitFor polls done until it answers true, failing t, naming what it waited
// for, where it has not within lineWait.
func waitFor(t *testing.T, waited string, done func() bool) {
	t.Helper()
	for deadline := time.Now().Add(lineWait); !done(); time.Sleep(200 * time.Millisecond) {
		if time.Now().After(deadline) {
			t.Fatalf("waited %v for %s", lineWait, waited)
		}
	}
}

// logLine is a line the game logged.
type logLine struct {
	pid     string
	message string
}

// expectedLine is a line expect matched: its process and the submatches of
// the pattern it matched.
type expectedLine struct {
	pid        string
	submatches []string
}

// readLogLine answers the process and the message of line, as logcat prints
// it in its threadtime format, its date, time, process, thread, priority and
// tag before the message, or false where it holds no message of the tag
// CogLog.
func readLogLine(line string) (logLine, bool) {
	fields := strings.Fields(line)
	_, afterTag, found := strings.Cut(line, " CogLog")
	if len(fields) < 6 || !found {
		return logLine{}, false
	}
	message, found := strings.CutPrefix(strings.TrimLeft(afterTag, " "), ":")
	if !found {
		return logLine{}, false
	}
	return logLine{pid: fields[2], message: strings.TrimPrefix(message, " ")}, true
}

// formatLines answers lines, one per line, each after its process.
func formatLines(lines []logLine) string {
	var formatted strings.Builder
	for _, line := range lines {
		fmt.Fprintf(&formatted, "\t%s: %s\n", line.pid, line.message)
	}
	return formatted.String()
}
