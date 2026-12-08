//go:build amd64 || arm64

package host

import (
	"bufio"
	"fmt"
	"os"
	"os/exec"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/host/internal/appkit"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
)

// TestCommandQAsksEveryWindowOpenToCloseAndTheProcessStays drives the
// window socket as platform does, with a window shown and one hidden, posts
// ⌘Q as the user's keyboard makes it, and pumps: the application's menu
// takes it, the delegate cancels the quit, and the pump reports an unforced
// close request of each window, which stay open, the process running.
// platform publishes each as a CloseRequestedEvent, which a game may cancel. The suite has no quit to make:
// macOS alone asks one of the game.
func TestCommandQAsksEveryWindowOpenToCloseAndTheProcessStays(t *testing.T) {
	if err := appkit.Load(); err != nil {
		t.Fatal(err)
	}
	p := NewPlugin()
	windows := appKitWindows{unbuiltWindows: newUnbuiltWindows("macOS"), plugin: p}
	var manager platform.WindowManager
	shown := platform.WindowEntry{Title: "host quit", Size: platform.Size{Width: 320, Height: 200}}
	hidden := shown
	hidden.Hidden = true
	first, second := manager.Open(shown), manager.Open(hidden)
	var requested []platform.WindowChange
	var stillShown bool
	var errs []error
	platformtest.RunOnMainThread(func() {
		if err := startSystem(p); err != nil {
			errs = append(errs, err)
			return
		}
		defer stopSystem(p)
		errs = append(errs, windows.Open(first, shown), windows.Open(second, hidden))
		changes := windows.Pump(nil)
		collect := func() {
			for _, change := range windows.Pump(changes[:0]) {
				if change.Kind == platform.WindowChangeCloseRequested {
					requested = append(requested, change)
				}
			}
		}
		errs = append(errs, appkit.PostCommandQ())
		for deadline := time.Now().Add(2 * time.Second); len(requested) < 2 && time.Now().Before(deadline); time.Sleep(time.Millisecond) {
			collect()
		}
		// A later pump reports no more requests.
		collect()
		if index := p.native.find(first); index >= 0 {
			stillShown = p.native.windows[index].native.Visible()
		}
	})

	for _, err := range errs {
		if err != nil {
			t.Fatal(err)
		}
	}
	want := []platform.WindowChange{
		{Kind: platform.WindowChangeCloseRequested, Window: first},
		{Kind: platform.WindowChangeCloseRequested, Window: second},
	}
	if !slices.Equal(requested, want) {
		t.Errorf("⌘Q reported %v, want an unforced close request of each window open, %v", requested, want)
	}
	if !stillShown {
		t.Error("the window shown is gone after ⌘Q, want it open and shown until the game closes it")
	}
}

// sessionEndVariable names the variable telling this test binary, run again
// by TestASessionEndIsHeldUntilEveryWindowClosesOrTheTimeoutPasses, to be the
// game whose session ends, and how it answers the close requests:
// sessionEndClosing or sessionEndIgnoring.
const sessionEndVariable = "HOST_SESSION_END"

const (
	sessionEndClosing  = "closing"
	sessionEndIgnoring = "ignoring"
)

// The lines the game prints, in order.
const (
	gameReady          = "ready"
	gameCloseRequested = "forced close requested"
	gameClosing        = "closing its windows"
	gameStillRunning   = "still running"
)

// closingDelay is how long the game closing its windows waits after their
// close requests, so the hold shows.
const closingDelay = 300 * time.Millisecond

// gameSessionEndTimeout is the game's Config.SessionEndTimeout.
var gameSessionEndTimeout = map[string]time.Duration{sessionEndClosing: 10 * time.Second, sessionEndIgnoring: time.Second}

// TestASessionEndIsHeldUntilEveryWindowClosesOrTheTimeoutPasses runs this
// test binary again as a game of two windows, a shown one and a hidden one,
// and sends it the quit Apple event of a logout, as loginwindow does, from
// this process. The game receives a forced close request of each window,
// and the reply waits until it has closed both, or, where it ignores them,
// until its SessionEndTimeout passes; then the game's process ends, as
// AppKit terminates it.
func TestASessionEndIsHeldUntilEveryWindowClosesOrTheTimeoutPasses(t *testing.T) {
	if os.Getenv(sessionEndVariable) != "" {
		t.Skip("this process is the game whose session ends")
	}
	for _, test := range []struct {
		answer      string
		heldAtLeast time.Duration
		lines       []string
	}{
		{sessionEndClosing, closingDelay, []string{gameReady, gameCloseRequested, gameCloseRequested, gameClosing}},
		{sessionEndIgnoring, gameSessionEndTimeout[sessionEndIgnoring], []string{gameReady, gameCloseRequested, gameCloseRequested}},
	} {
		t.Run(test.answer, func(t *testing.T) {
			game := exec.Command(os.Args[0], "-test.run=^TestAGameWhoseSessionEnds$", "-test.count=1")
			game.Env = append(os.Environ(), sessionEndVariable+"="+test.answer)
			game.Stderr = os.Stderr
			output, err := game.StdoutPipe()
			if err != nil {
				t.Fatal(err)
			}
			if err := game.Start(); err != nil {
				t.Fatal(err)
			}
			lines := make(chan string)
			go func() {
				defer close(lines)
				for scanner := bufio.NewScanner(output); scanner.Scan(); {
					lines <- scanner.Text()
				}
			}()
			var printed []string
			select {
			case line := <-lines:
				printed = append(printed, line)
			case <-time.After(10 * time.Second):
				_ = game.Process.Kill()
				t.Fatal("the game was not ready in 10s")
			}

			var replyError int32
			var held time.Duration
			platformtest.RunOnMainThread(func() {
				sent := time.Now()
				replyError, err = appkit.SendSessionEnd(game.Process.Pid, 30*time.Second)
				held = time.Since(sent)
			})
			for line := range lines {
				printed = append(printed, line)
			}
			waited := game.Wait()

			if err != nil {
				t.Fatal(err)
			}
			if replyError != 0 {
				t.Errorf("the reply carries error %d, want none, the session proceeding", replyError)
			}
			if held < test.heldAtLeast || held > 5*time.Second {
				t.Errorf("the reply came after %v, want it held at least %v and under 5s", held, test.heldAtLeast)
			}
			if !slices.Equal(printed, test.lines) {
				t.Errorf("the game printed %q, want %q", printed, test.lines)
			}
			if waited != nil {
				t.Errorf("the game ended with %v, want it terminated by AppKit, exiting 0", waited)
			}
		})
	}
}

// TestAGameWhoseSessionEnds is the game
// TestASessionEndIsHeldUntilEveryWindowClosesOrTheTimeoutPasses runs: it
// drives the window socket as platform does, with a window shown and one
// hidden, prints each forced close request, and closes both windows after
// closingDelay or ignores them, as sessionEndVariable tells. AppKit ends
// the process once the session end proceeds; where it does not, the game
// prints so and fails.
func TestAGameWhoseSessionEnds(t *testing.T) {
	answer := os.Getenv(sessionEndVariable)
	if answer == "" {
		t.Skip("run by TestASessionEndIsHeldUntilEveryWindowClosesOrTheTimeoutPasses")
	}
	if err := appkit.Load(); err != nil {
		t.Fatal(err)
	}
	p := NewPlugin()
	p.native.sessionEnd = sessionEnd{timeout: gameSessionEndTimeout[answer]}
	windows := appKitWindows{unbuiltWindows: newUnbuiltWindows("macOS"), plugin: p}
	var manager platform.WindowManager
	shown := platform.WindowEntry{Title: "host session end", Size: platform.Size{Width: 320, Height: 200}}
	hidden := shown
	hidden.Hidden = true
	first, second := manager.Open(shown), manager.Open(hidden)
	platformtest.RunOnMainThread(func() {
		if err := startSystem(p); err != nil {
			t.Error(err)
			return
		}
		defer stopSystem(p)
		for _, err := range []error{windows.Open(first, shown), windows.Open(second, hidden)} {
			if err != nil {
				t.Error(err)
				return
			}
		}
		changes := windows.Pump(nil)
		fmt.Println(gameReady)
		requested := 0
		var closeAt time.Time
		for deadline := time.Now().Add(15 * time.Second); time.Now().Before(deadline); time.Sleep(time.Millisecond) {
			changes = windows.Pump(changes[:0])
			for _, change := range changes {
				if change.Kind == platform.WindowChangeCloseRequested && change.Forced {
					fmt.Println(gameCloseRequested)
					if requested++; requested == 2 && answer == sessionEndClosing {
						closeAt = time.Now().Add(closingDelay)
					}
				}
			}
			if !closeAt.IsZero() && time.Now().After(closeAt) {
				fmt.Println(gameClosing)
				closeAt = time.Time{}
				for _, window := range []platform.Window{first, second} {
					if err := windows.Close(window); err != nil {
						t.Error(err)
					}
				}
			}
		}
		fmt.Println(gameStillRunning)
		t.Error("the game still runs 15s after it was ready, want its session ended")
	})
}
