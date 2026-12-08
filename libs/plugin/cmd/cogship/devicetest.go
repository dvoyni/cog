package main

import (
	"bufio"
	"fmt"
	"os"
	"os/exec"
	"slices"
	"strconv"
	"strings"
	"time"
)

// testTimeoutArgument is the test binary's timeout runDeviceTest gives it
// unless its arguments give one, go test's own default, so that a test that
// hangs ends with a panic naming it.
const testTimeoutArgument = "-test.timeout=10m"

// launchWait is how long runDeviceTest waits for the test's process to show
// before it reads a process it never saw as one that ended.
const launchWait = 20 * time.Second

// flushWait is how long runDeviceTest reads logcat on after the test's
// process ended, for its last lines, which logcat may tell late.
const flushWait = time.Second

// logcatTailLength is how many of logcat's lines since the launch
// runDeviceTest shows when the test's process ended with no result.
const logcatTailLength = 60

// exitSelfReason is ApplicationExitInfo's REASON_EXIT_SELF, a process's own
// exit, whose status is its exit code.
const exitSelfReason = 1

// runDeviceTest installs the test APK apk, identified by identifier, on the
// device adb sees through adb, launches host's activity in it with arguments,
// after testTimeoutArgument unless they give a timeout, in the launch
// intent's cog.args, streams to cogship's output every line its process logs
// under CogLog from the launch on, as host logs what the test binary prints,
// and answers once that process ended, stopping the package then, as Android
// may start the activity again: nil when the binary printed PASS,
// errTestsFailed when it printed FAIL, and errNoTestResult otherwise, as at
// a crash, having shown logcat's tail since the launch on cogship's error
// output. A binary that ended by its own exit with 0 or 1 printed PASS or
// FAIL, as go test's does, though logcat may lack the lines it printed last,
// which the process ended before host sent: its exit status, as Android
// records it, answers for them.
func runDeviceTest(adb, apk, identifier string, arguments []string) error {
	if _, err := runProgram(adb, nil, "install", "-r", apk); err != nil {
		return err
	}
	listed, err := runProgram(adb, nil, "shell", "pm", "list", "packages", "-U", identifier)
	if err != nil {
		return err
	}
	uid, found := findPackageUID(string(listed), identifier)
	if !found {
		return fmt.Errorf("cogship: the device lists no package %s after its install, but %q", identifier, listed)
	}
	printedTime, err := runProgram(adb, nil, "shell", "date", "+%s.%N")
	if err != nil {
		return err
	}
	launchTime := strings.TrimSpace(string(printedTime))
	logcat := exec.Command(adb, "logcat", "-T", launchTime, "--uid="+uid, "-v", "threadtime", "CogLog:V", "*:S")
	logged, err := logcat.StdoutPipe()
	if err != nil {
		return fmt.Errorf("cogship: %w", err)
	}
	if err := logcat.Start(); err != nil {
		return fmt.Errorf("cogship: adb logcat: %w", err)
	}
	defer func() {
		logcat.Process.Kill()
		logcat.Wait()
	}()
	lines := make(chan string)
	go func() {
		defer close(lines)
		scanner := bufio.NewScanner(logged)
		for scanner.Scan() {
			lines <- strings.TrimRight(scanner.Text(), "\r")
		}
	}()
	if !slices.ContainsFunc(arguments, func(argument string) bool {
		name, _, _ := strings.Cut(strings.TrimLeft(argument, "-"), "=")
		return name == "test.timeout"
	}) {
		arguments = append([]string{testTimeoutArgument}, arguments...)
	}
	escaped := make([]string, len(arguments))
	for index, argument := range arguments {
		escaped[index] = strings.ReplaceAll(argument, ",", `\,`)
	}
	// adb shell hands its arguments to the device's shell joined, so the
	// array is quoted as one word for it.
	quotedArray := "'" + strings.ReplaceAll(strings.Join(escaped, ","), "'", `'\''`) + "'"
	if _, err := runProgram(adb, nil, "shell", "am", "start", "-n", identifier+"/"+hostActivityName, "--esa", "cog.args", quotedArray); err != nil {
		return err
	}
	pid, result := readTestResult(adb, identifier, lines)
	if _, err := runProgram(adb, nil, "shell", "am", "force-stop", identifier); err != nil {
		return err
	}
	if result == errNoTestResult && pid != "" {
		result = readExitResult(adb, identifier, pid)
	}
	if result == errNoTestResult {
		tail, err := runProgram(adb, nil, "logcat", "-t", launchTime, "-v", "threadtime")
		if err != nil {
			return err
		}
		tailLines := strings.Split(strings.TrimRight(string(tail), "\r\n"), "\n")
		fmt.Fprintf(os.Stderr, "cogship: logcat's last %d lines since the launch:\n", min(len(tailLines), logcatTailLength))
		fmt.Fprintln(os.Stderr, strings.Join(tailLines[max(0, len(tailLines)-logcatTailLength):], "\n"))
	}
	return result
}

// readTestResult prints the message of each of lines, logcat's in its
// threadtime format, that the test's process logged, the process of the
// first line, or else the first adb finds of identifier, until that process
// has ended and flushWait has passed, or lines close. It answers the
// process's ID, "" where it never showed, and nil where the binary printed
// PASS, errTestsFailed where it printed FAIL, and errNoTestResult where it
// printed neither. A process not seen within launchWait of the call is read
// as one that ended.
func readTestResult(adb, identifier string, lines <-chan string) (string, error) {
	result := errNoTestResult
	var pid string
	started := time.Now()
	seen := false
	poll := time.NewTicker(500 * time.Millisecond)
	defer poll.Stop()
	var flushed <-chan time.Time
	for {
		select {
		case line, open := <-lines:
			if !open {
				return pid, result
			}
			linePID, message, ok := readCogLogLine(line)
			if !ok {
				continue
			}
			if pid == "" {
				pid = linePID
			}
			if linePID != pid {
				continue
			}
			fmt.Println(message)
			switch message {
			case "PASS":
				result = nil
			case "FAIL":
				result = errTestsFailed
			}
		case <-poll.C:
			if flushed != nil {
				continue
			}
			printed, _ := runProgram(adb, nil, "shell", "pidof", identifier)
			running := strings.Fields(string(printed))
			if pid == "" && len(running) > 0 {
				pid = running[0]
			}
			if pid != "" && slices.Contains(running, pid) {
				seen = true
			} else if seen || result != errNoTestResult || time.Since(started) > launchWait {
				flushed = time.After(flushWait)
			}
		case <-flushed:
			return pid, result
		}
	}
}

// readCogLogLine answers the process ID and the message of line, a line
// logcat prints in its threadtime format, its date, time, process ID,
// thread ID, priority and tag before the message, or false where line holds
// no message of the tag CogLog.
func readCogLogLine(line string) (pid, message string, ok bool) {
	fields := strings.Fields(line)
	_, afterTag, found := strings.Cut(line, " CogLog")
	if len(fields) < 6 || !found {
		return "", "", false
	}
	message, found = strings.CutPrefix(strings.TrimLeft(afterTag, " "), ":")
	if !found {
		return "", "", false
	}
	return fields[2], strings.TrimPrefix(message, " "), true
}

// readExitResult answers, from the exit Android recorded of identifier's
// process pid, as dumpsys activity exit-info prints it, nil where it exited
// by itself with 0, errTestsFailed with 1, and errNoTestResult otherwise,
// or where it recorded none, saying on cogship's error output which exit it
// read.
func readExitResult(adb, identifier, pid string) error {
	printed, err := runProgram(adb, nil, "shell", "dumpsys", "activity", "exit-info", identifier)
	if err != nil {
		return errNoTestResult
	}
	reason, status, found := findExit(string(printed), pid)
	if !found || reason != exitSelfReason || status > 1 {
		return errNoTestResult
	}
	fmt.Fprintf(os.Stderr, "cogship: the test binary's last lines did not reach logcat; it exited by itself with %d\n", status)
	if status == 1 {
		return errTestsFailed
	}
	return nil
}

// findExit answers the reason and the status of the exit of the process pid
// in printed, what dumpsys activity exit-info printed: a line naming
// pid=<pid> followed by one giving reason=<number> and status=<number>, or
// false where printed holds none.
func findExit(printed, pid string) (reason, status int, found bool) {
	lines := strings.Split(printed, "\n")
	for index := 0; index+1 < len(lines); index++ {
		if !slices.Contains(strings.Fields(lines[index]), "pid="+pid) {
			continue
		}
		numbers := map[string]int{}
		for _, field := range strings.Fields(lines[index+1]) {
			name, value, _ := strings.Cut(field, "=")
			if number, err := strconv.Atoi(value); err == nil {
				numbers[name] = number
			}
		}
		reason, hasReason := numbers["reason"]
		status, hasStatus := numbers["status"]
		return reason, status, hasReason && hasStatus
	}
	return 0, 0, false
}

// findPackageUID answers the user ID pm list packages -U lists for the
// package identifier in listed, what it printed, or false where it lists
// none.
func findPackageUID(listed, identifier string) (string, bool) {
	for _, line := range strings.Split(listed, "\n") {
		fields := strings.Fields(line)
		if len(fields) == 2 && fields[0] == "package:"+identifier && strings.HasPrefix(fields[1], "uid:") {
			return strings.TrimPrefix(fields[1], "uid:"), true
		}
	}
	return "", false
}
