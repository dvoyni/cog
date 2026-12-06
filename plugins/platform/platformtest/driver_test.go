package platformtest

import (
	"errors"
	"testing"
)

func TestMain(m *testing.M) { RunMain(m) }

// TestADriversAnswerSkipsTheTestWhenUnsupportedAndFailsItOnAnotherError
// checks what a test does with what a driver's method answers: it goes on
// after nil, skips saying the reason after Unsupported's error, and fails
// after another error.
func TestADriversAnswerSkipsTheTestWhenUnsupportedAndFailsItOnAnotherError(t *testing.T) {
	for _, test := range []struct {
		name                string
		answer              error
		skipped, failed, on bool
	}{
		{"nil", nil, false, false, true},
		{"unsupported", Unsupported("no such event here"), true, false, false},
		{"another error", errors.New("refused"), false, true, false},
	} {
		t.Run(test.name, func(t *testing.T) {
			// The inner test, a T of no test run, so that its failure is not
			// t's, runs on a goroutine of its own, which its Skip or Fatal
			// ends.
			inner := &testing.T{}
			wentOn := false
			finished := make(chan struct{})
			go func() {
				defer close(finished)
				h := &harness{t: inner}
				h.call(func() error { return test.answer })
				wentOn = true
			}()
			<-finished
			if skipped, failed := inner.Skipped(), inner.Failed(); skipped != test.skipped || failed != test.failed || wentOn != test.on {
				t.Errorf("after the answer %v the test skipped %v, failed %v and went on %v, want %v, %v and %v", test.answer, skipped, failed, wentOn, test.skipped, test.failed, test.on)
			}
		})
	}
}
