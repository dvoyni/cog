package main

import (
	"testing"
)

func TestACogLogLineIsReadForItsProcessAndItsMessageAsPrinted(t *testing.T) {
	for _, test := range []struct {
		line        string
		wantPID     string
		wantMessage string
		wantOK      bool
	}{
		{"12-08 16:36:02.680  5056  5115 I CogLog  : === RUN   TestA", "5056", "=== RUN   TestA", true},
		{"12-08 16:36:02.680  5056  5115 W CogLog  :     input.go:12: a: b", "5056", "    input.go:12: a: b", true},
		{"12-08 16:36:02.680 15056 15115 I CogLog  : PASS", "15056", "PASS", true},
		{"12-08 16:36:02.680  5056  5115 I CogLog  :", "5056", "", true},
		{"--------- beginning of main", "", "", false},
		{"12-08 16:36:02.680  5056  5115 I Typeface: CogLog", "", "", false},
	} {
		pid, message, ok := readCogLogLine(test.line)
		if pid != test.wantPID || message != test.wantMessage || ok != test.wantOK {
			t.Errorf("%q is read as %q, %q, %v, want %q, %q, %v", test.line, pid, message, ok, test.wantPID, test.wantMessage, test.wantOK)
		}
	}
}

func TestAProcesssExitIsFoundByItsIDAmongThoseRecorded(t *testing.T) {
	const printed = `ACTIVITY MANAGER PROCESS EXIT INFO (dumpsys activity exit-info)
  package: com.example.game
    Historical Process Exit for uid=10279
        ApplicationExitInfo #0:
          timestamp=2026-12-08 16:38:50.341 pid=5534 realUid=10279 packageUid=10279 definingUid=10279 user=0
          process=com.example.game reason=1 (EXIT_SELF) subreason=0 (UNKNOWN) status=1
          importance=100 pss=0.00 rss=0.00 description=null state=empty trace=null
        ApplicationExitInfo #1:
          timestamp=2026-12-08 16:36:04.982 pid=553 realUid=10279 packageUid=10279 definingUid=10279 user=0
          process=com.example.game reason=5 (CRASH_NATIVE) subreason=0 (UNKNOWN) status=11
`
	for _, test := range []struct {
		pid                    string
		wantReason, wantStatus int
		wantFound              bool
	}{
		{"5534", 1, 1, true},
		{"553", 5, 11, true},
		{"55", 0, 0, false},
	} {
		reason, status, found := findExit(printed, test.pid)
		if reason != test.wantReason || status != test.wantStatus || found != test.wantFound {
			t.Errorf("pid %s's exit is %d, %d, %v, want %d, %d, %v", test.pid, reason, status, found, test.wantReason, test.wantStatus, test.wantFound)
		}
	}
}

func TestAPackagesUIDIsFoundByItsWholeIdentifier(t *testing.T) {
	const listed = "package:com.example.gamekit uid:10280\r\npackage:com.example.game uid:10279\r\n"
	if uid, found := findPackageUID(listed, "com.example.game"); uid != "10279" || !found {
		t.Errorf("com.example.game's uid is %q, %v, want 10279", uid, found)
	}
	if uid, found := findPackageUID(listed, "com.example"); found {
		t.Errorf("com.example's uid is %q, want none found", uid)
	}
}

func TestATestsIdentifierWordIsItsPackagesLettersAndDigits(t *testing.T) {
	for name, want := range map[string]string{"host": "host", "platform_test": "platformtest", "3d": "p3d", "_": "p"} {
		if got := makeIdentifierWord(name); got != want || !isIdentifier("com.dvoyni.cog.test."+got) {
			t.Errorf("%q makes %q, want %q, an identifier's word", name, got, want)
		}
	}
}

func TestTestFlagsGoAfterThePackageWithTestAloneAndTestIsAndroids(t *testing.T) {
	t.Setenv("GOOS", "windows")
	t.Setenv("GOARCH", "amd64")
	checkRunFailsNaming(t, []string{"./testdata/game", "-test.v"}, "usage")
	checkRunFailsNaming(t, []string{"-test", "./testdata/game", "-test.v", "--", "-tags=extra"}, "-test", "windows")
}
