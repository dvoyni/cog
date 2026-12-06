package platformtest

import (
	"os"
	"runtime"
	"testing"
)

// mainThreadWork takes the work RunMain runs on the process's main thread:
// nil unless the test binary's TestMain calls RunMain, which sets it before
// any test runs.
var mainThreadWork chan func()

// init keeps the main goroutine on the process's main thread, where package
// inits run, so RunMain, called from TestMain on it, runs there.
func init() { runtime.LockOSThread() }

// RunMain runs m's tests and exits with their code, as a TestMain does,
// keeping the process's main thread for the suite, where a window plugin is
// spawned, called and quit, as macOS requires. A test package running Run
// calls it from its TestMain:
//
//	func TestMain(m *testing.M) { platformtest.RunMain(m) }
//
// The tests run on a goroutine of their own, while the main thread runs what
// RunOnMainThread hands it. It is called once, and panics when called again.
func RunMain(m *testing.M) {
	if mainThreadWork != nil {
		panic("platformtest: RunMain called twice")
	}
	work := make(chan func())
	mainThreadWork = work
	exitCode := make(chan int)
	go func() { exitCode <- m.Run() }()
	for {
		select {
		case run := <-work:
			run()
		case code := <-exitCode:
			os.Exit(code)
		}
	}
}

// RunOnMainThread runs run on the process's main thread, which RunMain
// keeps, and waits for it, a panic of run panicking again on the caller's
// goroutine. run fails no test with Fatal or Skip, which would end the main
// thread's goroutine. A plugin's own tests beside the suite call it as the
// suite does. It panics unless TestMain called RunMain.
func RunOnMainThread(run func()) {
	if mainThreadWork == nil {
		panic("platformtest: RunOnMainThread called without RunMain: the test package's TestMain calls platformtest.RunMain")
	}
	var recovered any
	finished := make(chan struct{})
	mainThreadWork <- func() {
		defer close(finished)
		defer func() { recovered = recover() }()
		run()
	}
	<-finished
	if recovered != nil {
		panic(recovered)
	}
}
