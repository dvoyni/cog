package androidtest

import (
	"archive/zip"
	"bufio"
	"bytes"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"runtime"
	"slices"
	"strconv"
	"strings"
	"sync"
	"testing"
)

// gameIdentifier is the test game's identifier, which its APK installs as.
const gameIdentifier = "com.dvoyni.cog.androidtest"

// gameActivity is the test game's activity, host's Java class, as am start
// names it.
const gameActivity = gameIdentifier + "/com.dvoyni.cog.HostActivity"

// device is the Android device adb sees, the test game installed on it.
type device struct {
	// adb is the path of adb.
	adb string
	// uid is the test game's user ID, which logcat's lines are filtered by.
	uid string
}

// connectDevice finds adb and the device it sees, builds cogship, ships the
// test game with it into an APK and installs it, answering why every check
// skips where there is no device.
func connectDevice() (*device, string, error) {
	adb, found := findADB()
	if !found {
		return nil, "androidtest: no adb, in ANDROID_HOME's platform-tools or on PATH, so no device to check host on", nil
	}
	if state, err := exec.Command(adb, "get-state").CombinedOutput(); err != nil || strings.TrimSpace(string(state)) != "device" {
		return nil, fmt.Sprintf("androidtest: adb sees no device to check host on: %s", strings.TrimSpace(string(state))), nil
	}
	folder, err := os.MkdirTemp("", "androidtest")
	if err != nil {
		return nil, "", err
	}
	defer os.RemoveAll(folder)
	cogship := filepath.Join(folder, "cogship"+executableSuffix())
	if output, err := exec.Command("go", "build", "-o", cogship, "github.com/dvoyni/cog/libs/plugin/cmd/cogship").CombinedOutput(); err != nil {
		return nil, "", fmt.Errorf("androidtest: building cogship: %w\n%s", err, output)
	}
	ship := exec.Command(cogship, "-o", folder, "-app", "androidtestgame", "-id", gameIdentifier, "./testdata/game")
	ship.Env = append(os.Environ(), "GOOS=android", "GOARCH=arm64")
	if output, err := ship.CombinedOutput(); err != nil {
		return nil, "", fmt.Errorf("androidtest: shipping the test game: %w\n%s", err, output)
	}
	d := &device{adb: adb}
	if _, err := d.runADB("install", "-r", filepath.Join(folder, "androidtestgame.apk")); err != nil {
		return nil, "", err
	}
	listed, err := d.runADB("shell", "pm", "list", "packages", "-U", gameIdentifier)
	if err != nil {
		return nil, "", err
	}
	for _, line := range strings.Split(listed, "\n") {
		if uid, found := strings.CutPrefix(strings.TrimSpace(line), "package:"+gameIdentifier+" uid:"); found {
			d.uid = uid
		}
	}
	if d.uid == "" {
		return nil, "", fmt.Errorf("androidtest: the device lists no package %s after its install, but %q", gameIdentifier, listed)
	}
	return d, "", nil
}

// run runs adb with arguments, failing t where it fails, and answers what it
// printed.
func (d *device) run(t *testing.T, arguments ...string) string {
	t.Helper()
	output, err := d.runADB(arguments...)
	if err != nil {
		t.Fatal(err)
	}
	return output
}

// readSetting answers the device's setting name of namespace, system or
// global, as settings get prints it: "null" where it is unset.
func (d *device) readSetting(t *testing.T, namespace, name string) string {
	t.Helper()
	return strings.TrimSpace(d.run(t, "shell", "settings", "get", namespace, name))
}

// putSettingUntilCleanup puts value in the device's setting name of
// namespace, and puts back what it held once t ends, deleting it where it
// was unset.
func (d *device) putSettingUntilCleanup(t *testing.T, namespace, name, value string) {
	t.Helper()
	held := d.readSetting(t, namespace, name)
	d.run(t, "shell", "settings", "put", namespace, name, value)
	t.Cleanup(func() {
		if held == "null" {
			d.run(t, "shell", "settings", "delete", namespace, name)
			return
		}
		d.run(t, "shell", "settings", "put", namespace, name, held)
	})
}

// findAlwaysFinishTransaction answers the code of IActivityManager's
// setAlwaysFinish, what the developer option "Don't keep activities" calls,
// which the device's activity manager takes from service call, where
// settings put of always_finish_activities does not reach it: the value of
// TRANSACTION_setAlwaysFinish in the device's framework, read with the
// newest dexdump of ANDROID_HOME's build-tools. It answers why it found none
// otherwise.
func (d *device) findAlwaysFinishTransaction(t *testing.T) (int, string) {
	t.Helper()
	buildTools, _ := filepath.Glob(filepath.Join(os.Getenv("ANDROID_HOME"), "build-tools", "*", "dexdump"+executableSuffix()))
	if len(buildTools) == 0 {
		return 0, "no dexdump in ANDROID_HOME's build-tools to read the framework with"
	}
	dexdump := slices.MaxFunc(buildTools, compareVersionedPaths)
	folder := t.TempDir()
	framework := filepath.Join(folder, "framework.jar")
	d.run(t, "pull", "/system/framework/framework.jar", framework)
	archive, err := zip.OpenReader(framework)
	if err != nil {
		t.Fatal(err)
	}
	defer archive.Close()
	for _, entry := range archive.File {
		if !strings.HasPrefix(entry.Name, "classes") || !strings.HasSuffix(entry.Name, ".dex") {
			continue
		}
		data, err := readZipEntry(entry)
		if err != nil {
			t.Fatal(err)
		}
		if !bytes.Contains(data, []byte("TRANSACTION_setAlwaysFinish")) {
			continue
		}
		dex := filepath.Join(folder, entry.Name)
		if err := os.WriteFile(dex, data, 0o644); err != nil {
			t.Fatal(err)
		}
		if code, found := readAlwaysFinishTransaction(t, dexdump, dex); found {
			return code, ""
		}
	}
	return 0, "the device's framework holds no TRANSACTION_setAlwaysFinish"
}

// runADB runs adb with arguments and answers what it printed, or an error
// naming the command and what it printed where it fails.
func (d *device) runADB(arguments ...string) (string, error) {
	output, err := exec.Command(d.adb, arguments...).CombinedOutput()
	if err != nil {
		return "", fmt.Errorf("androidtest: adb %s: %w\n%s", strings.Join(arguments, " "), err, output)
	}
	return string(output), nil
}

// connectOnce finds the device once, for every check.
var connectOnce sync.Once

// connectedDevice is the device connectDevice found and installed the test
// game on, nil until it has.
var connectedDevice *device

// skipReason says why every check skips, empty where a device was found.
var skipReason string

// connectErr is why the device was found but the test game could not be
// installed on it.
var connectErr error

// requireDevice answers the device the test game is installed on, shipping
// and installing it at the first call, and skips t where adb sees no device.
func requireDevice(t *testing.T) *device {
	t.Helper()
	connectOnce.Do(func() { connectedDevice, skipReason, connectErr = connectDevice() })
	if skipReason != "" {
		t.Skip(skipReason)
	}
	if connectErr != nil {
		t.Fatal(connectErr)
	}
	return connectedDevice
}

// findADB answers adb in ANDROID_HOME's platform-tools, else on PATH, or
// false where neither has it.
func findADB() (string, bool) {
	if sdk := os.Getenv("ANDROID_HOME"); sdk != "" {
		adb := filepath.Join(sdk, "platform-tools", "adb"+executableSuffix())
		if _, err := os.Stat(adb); err == nil {
			return adb, true
		}
	}
	adb, err := exec.LookPath("adb")
	return adb, err == nil
}

// executableSuffix answers what an executable's name ends with on the PC.
func executableSuffix() string {
	if runtime.GOOS == "windows" {
		return ".exe"
	}
	return ""
}

// readAlwaysFinishTransaction answers the value of
// TRANSACTION_setAlwaysFinish as dexdump prints the dex file dex, or false
// where it prints none.
func readAlwaysFinishTransaction(t *testing.T, dexdump, dex string) (int, bool) {
	t.Helper()
	dump := exec.Command(dexdump, dex)
	dumped, err := dump.StdoutPipe()
	if err != nil {
		t.Fatal(err)
	}
	if err := dump.Start(); err != nil {
		t.Fatal(err)
	}
	defer dump.Wait()
	defer dump.Process.Kill()
	valuePattern := regexp.MustCompile(`^\s*value\s*:\s*(\d+)`)
	named := false
	scanner := bufio.NewScanner(dumped)
	for scanner.Scan() {
		line := scanner.Text()
		if strings.Contains(line, "'TRANSACTION_setAlwaysFinish'") {
			named = true
		} else if match := valuePattern.FindStringSubmatch(line); named && match != nil {
			code, _ := strconv.Atoi(match[1])
			return code, true
		}
	}
	return 0, false
}

// readZipEntry answers the bytes of entry.
func readZipEntry(entry *zip.File) ([]byte, error) {
	reader, err := entry.Open()
	if err != nil {
		return nil, err
	}
	defer reader.Close()
	return io.ReadAll(reader)
}

// compareVersionedPaths orders two paths of dexdump by their build-tools'
// version, the folder holding each, number by number.
func compareVersionedPaths(first, second string) int {
	firstNumbers := strings.Split(filepath.Base(filepath.Dir(first)), ".")
	secondNumbers := strings.Split(filepath.Base(filepath.Dir(second)), ".")
	for index := range min(len(firstNumbers), len(secondNumbers)) {
		firstNumber, _ := strconv.Atoi(firstNumbers[index])
		secondNumber, _ := strconv.Atoi(secondNumbers[index])
		if firstNumber != secondNumber {
			return firstNumber - secondNumber
		}
	}
	return len(firstNumbers) - len(secondNumbers)
}
