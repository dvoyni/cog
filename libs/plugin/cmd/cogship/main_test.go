package main

import (
	"bytes"
	"debug/pe"
	"errors"
	"fmt"
	"io/fs"
	"maps"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"runtime"
	"strconv"
	"strings"
	"testing"
	"time"
)

// shippedFile is a file cogship lays beside the test game: the file of a
// test plugin's tree it copies, and the mode it gives it.
type shippedFile struct {
	source string
	mode   fs.FileMode
}

func TestAGameIsBuiltForEachSystemWithEveryFileInItsPlaceAndMode(t *testing.T) {
	everySystem := map[string]shippedFile{
		"licenses/first.txt": {"firstplugin/redist/all/res/licenses/first.txt", 0o644},
		"secondtool":         {"secondplugin/redist/all/bin/secondtool", 0o755},
	}
	for _, target := range []struct {
		goos, goarch, executable, library string
		files                             map[string]shippedFile
	}{
		{"windows", "amd64", "game.exe", "first.dll", map[string]shippedFile{
			"first.dll":           {"firstplugin/redist/windows/lib/first.dll", 0o644},
			"second/platform.txt": {"secondplugin/redist/windows_amd64/res/second/platform.txt", 0o644},
		}},
		{"linux", "amd64", "game", "libfirst.so", map[string]shippedFile{
			"libfirst.so":         {"firstplugin/redist/linux/lib/libfirst.so", 0o644},
			"second/platform.txt": {"secondplugin/redist/linux_amd64/res/second/platform.txt", 0o644},
		}},
		{"darwin", "arm64", "game", "libfirst.dylib", map[string]shippedFile{
			"libfirst.dylib":      {"firstplugin/redist/darwin/lib/libfirst.dylib", 0o644},
			"second/platform.txt": {"secondplugin/redist/darwin_arm64/res/second/platform.txt", 0o644},
		}},
	} {
		t.Run(target.goos+"_"+target.goarch, func(t *testing.T) {
			t.Setenv("GOOS", target.goos)
			t.Setenv("GOARCH", target.goarch)
			output := t.TempDir()
			err := run([]string{"-o", output, "./testdata/game", "--", "-tags=extra", "-ldflags=-X main.linkedValue=linked"})
			if err != nil {
				t.Fatal(err)
			}
			want := maps.Clone(everySystem)
			maps.Copy(want, target.files)
			built := []string{target.executable}
			if target.goos == "linux" {
				built = append(built, "game.desktop")
				for _, size := range linuxIconSizes {
					built = append(built, fmt.Sprintf("icons/hicolor/%dx%d/apps/game.png", size, size))
				}
			}
			checkShippedFiles(t, output, built, want)
			if target.goos == "windows" {
				images, _, err := makeExeIcon(nil)
				if err != nil {
					t.Fatal(err)
				}
				checkExeResources(t, filepath.Join(output, target.executable), images, nil)
				checkNoResourceObjectLeft(t)
				checkSubsystem(t, filepath.Join(output, target.executable), pe.IMAGE_SUBSYSTEM_WINDOWS_GUI)
			}
			if target.goos == runtime.GOOS && target.goarch == runtime.GOARCH {
				checkGamePrints(t, filepath.Join(output, target.executable), output,
					[]string{"licenses/first.txt", target.library, "secondtool", "second/platform.txt"})
			}
		})
	}
}

func TestAnAppIsBuiltWithEveryFileInTheFolderOfItsKindAndMode(t *testing.T) {
	t.Setenv("GOOS", "darwin")
	t.Setenv("GOARCH", "arm64")
	output := t.TempDir()
	err := run([]string{"-o", output, "-app", "Game & Co", "-id", "com.example.gameandco", "./testdata/game", "--", "-tags=extra", "-ldflags=-X main.linkedValue=linked"})
	if err != nil {
		t.Fatal(err)
	}
	const contents = "Game & Co.app/Contents/"
	checkShippedFiles(t, output, []string{contents + "MacOS/Game & Co", contents + "Info.plist", contents + "Resources/AppIcon.icns"}, map[string]shippedFile{
		contents + "Frameworks/libfirst.dylib":     {"firstplugin/redist/darwin/lib/libfirst.dylib", 0o644},
		contents + "Resources/licenses/first.txt":  {"firstplugin/redist/all/res/licenses/first.txt", 0o644},
		contents + "Resources/second/platform.txt": {"secondplugin/redist/darwin_arm64/res/second/platform.txt", 0o644},
		contents + "MacOS/secondtool":              {"secondplugin/redist/all/bin/secondtool", 0o755},
	})
	infoPlist := filepath.Join(output, filepath.FromSlash(contents+"Info.plist"))
	written, err := os.ReadFile(infoPlist)
	if err != nil {
		t.Fatal(err)
	}
	wantInfoPlist, err := makeInfoPlist(infoPlistOptions{executable: "Game & Co", identifier: "com.example.gameandco", displayName: "Game & Co", buildVersion: readBuildVersion(t, written)})
	if err != nil {
		t.Fatal(err)
	}
	if !bytes.Equal(written, wantInfoPlist) {
		t.Errorf("Info.plist holds\n%s\nwant\n%s", written, wantInfoPlist)
	}
	icon, err := os.ReadFile(filepath.Join(output, filepath.FromSlash(contents+"Resources/AppIcon.icns")))
	if err != nil {
		t.Fatal(err)
	}
	if cogIcon, _, _, err := makeAppIcon(nil); err != nil || !bytes.Equal(icon, cogIcon) {
		t.Errorf("AppIcon.icns is not cog's icon (%v)", err)
	}
	if runtime.GOOS != "darwin" || runtime.GOARCH != "arm64" {
		return
	}
	if printed, err := exec.Command("plutil", "-lint", infoPlist).CombinedOutput(); err != nil {
		t.Errorf("plutil -lint: %v\n%s", err, printed)
	}
	checkGamePrints(t, filepath.Join(output, filepath.FromSlash(contents+"MacOS/Game & Co")), output, []string{
		contents + "Resources/licenses/first.txt",
		contents + "Frameworks/libfirst.dylib",
		contents + "MacOS/secondtool",
		contents + "Resources/second/platform.txt",
	})
}

func TestAnAppTakesItsIconVersionNameCategoryMinimumAndEntriesFromItsFlags(t *testing.T) {
	t.Setenv("GOOS", "darwin")
	t.Setenv("GOARCH", "arm64")
	output := t.TempDir()
	icon := writeIcon(t, t.TempDir(), "icon.png", 1024, 1024)
	before := time.Now().Unix() / 60
	err := run([]string{"-o", output, "-app", "Game", "-id", "com.example.game", "-icon", icon, "-version", "1.2.3", "-name", "Game & Co",
		"-category", "puzzle-games", "-macos-min", "14.0", "-macos-plist", "NSHumanReadableCopyright=© Me", "-macos-plist", "Flags=<array/>", "./testdata/game"})
	if err != nil {
		t.Fatal(err)
	}
	written, err := os.ReadFile(filepath.Join(output, "Game.app", "Contents", "Info.plist"))
	if err != nil {
		t.Fatal(err)
	}
	buildVersion := readBuildVersion(t, written)
	if after := time.Now().Unix() / 60; buildVersion < before || buildVersion > after {
		t.Errorf("CFBundleVersion is %d, want the build time in minutes, %d to %d", buildVersion, before, after)
	}
	want, err := makeInfoPlist(infoPlistOptions{executable: "Game", identifier: "com.example.game", displayName: "Game & Co", version: "1.2.3", buildVersion: buildVersion,
		category: "puzzle-games", minimumSystem: "14.0", entries: []plistEntry{{key: "NSHumanReadableCopyright", value: "© Me"}, {key: "Flags", value: "<array/>"}}})
	if err != nil {
		t.Fatal(err)
	}
	if !bytes.Equal(written, want) {
		t.Errorf("Info.plist holds\n%s\nwant\n%s", written, want)
	}
	shipped, err := os.ReadFile(filepath.Join(output, "Game.app", "Contents", "Resources", "AppIcon.icns"))
	if err != nil {
		t.Fatal(err)
	}
	if made, _, _, err := makeAppIcon([]string{icon}); err != nil || !bytes.Equal(shipped, made) {
		t.Errorf("AppIcon.icns is not the icon made from %s (%v)", icon, err)
	}
}

func TestAnIconInThePlaceOfAResFileFailsNamingBoth(t *testing.T) {
	contents := filepath.Join(t.TempDir(), "Game.app", "Contents")
	given := filepath.Join(t.TempDir(), "game.icns")
	writeFile(t, given, string(makeTestIcns("ic07", "image")))
	resFile := fileCopy{source: "plugin/redist/all/res/appicon.icns", folder: filepath.Join(contents, "Resources"), path: "appicon.icns", mode: 0o644}
	for _, test := range []struct {
		icons     []string
		iconNamed string
	}{
		{nil, madeIconSource},
		{[]string{given}, given},
	} {
		_, err := planAppFiles(filepath.Join(contents, "MacOS"), "Game", "com.example.game", packagingOptions{icons: test.icons}, appOptions{}, []fileCopy{resFile})
		for _, named := range []string{resFile.source, test.iconNamed, "AppIcon.icns", "differ only in case"} {
			if err == nil || !strings.Contains(err.Error(), named) {
				t.Errorf("%q answered %v, want an error naming %s", test.icons, err, named)
			}
		}
	}
}

func TestFlagsOfAnAppOrAPackageWhereTheyDoNotApplyFailWithNothingBuilt(t *testing.T) {
	for _, test := range []struct {
		goos      string
		flags     []string
		wantNamed []string
	}{
		{"windows", []string{"-macos-min", "14.0"}, []string{"-macos-min"}},
		{"darwin", []string{"-macos-plist", "Key=value"}, []string{"-macos-plist"}},
		{"android", []string{"-app", "Game", "-id", "com.example.game", "-macos-min", "14.0", "-macos-plist", "Key=value"}, []string{"-macos-min, -macos-plist"}},
		{"linux", []string{"-name", "Game", "-category", "Game"}, []string{"-name are for"}},
		{"linux", []string{"-category", "games", "-icon", "missing.png"}, []string{`-category "games"`, "missing.png"}},
		{"linux", []string{"-windows-show-console"}, []string{"-windows-show-console", "linux"}},
		{"darwin", []string{"-app", "Game", "-id", "com.example.game", "-windows-show-console"}, []string{"-windows-show-console", "darwin"}},
		{"darwin", []string{"-version", "1.0"}, []string{"not a folder"}},
		{"darwin", []string{"-app", "Game", "-id", "com.example.game", "-category", "game"}, []string{`-category "game"`}},
		{"darwin", []string{"-app", "Game", "-id", "com.example.game", "-macos-min", "12.0", "-icon", "missing.png"}, []string{"-macos-min 12.0", "missing.png"}},
	} {
		t.Run(test.goos+" "+strings.Join(test.flags, " "), func(t *testing.T) {
			t.Setenv("GOOS", test.goos)
			t.Setenv("GOARCH", "arm64")
			checkRunFailsNaming(t, append(test.flags, "./testdata/game"), test.wantNamed...)
		})
	}
}

func TestAnAppForAnotherSystemOrArchitectureNamedByNoFileNameOrWithoutAnIdentifierFailsWithNothingBuilt(t *testing.T) {
	for _, test := range []struct{ goos, goarch, app, identifier, wantNamed string }{
		{"windows", "amd64", "Game", "com.example.game", "windows"},
		{"darwin", "amd64", "Game", "com.example.game", "arm64"},
		{"darwin", "arm64", "Games/Game", "com.example.game", "Games/Game"},
		{"darwin", "arm64", "..", "com.example.game", ".."},
		{"darwin", "arm64", "Game", "", "-id"},
		{"darwin", "arm64", "", "com.example.game", "-app"},
		{"darwin", "arm64", "Game", "game", `"game"`},
		{"darwin", "arm64", "Game", "com.example.game-co", "game-co"},
		{"darwin", "arm64", "Game", "com.example.game_co", "game_co"},
		{"darwin", "arm64", "Game", "com.example.2game", "2game"},
		{"darwin", "arm64", "Game", "com..game", "com..game"},
	} {
		t.Run(test.goos+" "+test.goarch+" "+test.app+" "+test.identifier, func(t *testing.T) {
			t.Setenv("GOOS", test.goos)
			t.Setenv("GOARCH", test.goarch)
			output := filepath.Join(t.TempDir(), "dist")
			err := run([]string{"-o", output, "-app", test.app, "-id", test.identifier, "./testdata/game"})
			if err == nil || !strings.Contains(err.Error(), test.wantNamed) {
				t.Errorf("answered %v, want an error naming %s", err, test.wantNamed)
			}
			if _, statErr := os.Stat(output); !errors.Is(statErr, fs.ErrNotExist) {
				t.Errorf("the output folder %s was made (%v), want nothing built", output, statErr)
			}
		})
	}
}

func TestWithoutAFolderOrAPackageItAnswersItsUsage(t *testing.T) {
	for _, arguments := range [][]string{
		{"./testdata/game"},
		{"-o", t.TempDir()},
		{"-o", t.TempDir(), "./testdata/game", "-trimpath"},
	} {
		if err := run(arguments); err == nil || !strings.Contains(err.Error(), usage) {
			t.Errorf("%q answered %v, want the usage", arguments, err)
		}
	}
}

// readBuildVersion answers the CFBundleVersion infoPlist holds.
func readBuildVersion(t *testing.T, infoPlist []byte) int64 {
	t.Helper()
	match := regexp.MustCompile(`<key>CFBundleVersion</key>\s*<string>([0-9]+)</string>`).FindSubmatch(infoPlist)
	if match == nil {
		t.Fatalf("Info.plist holds no CFBundleVersion:\n%s", infoPlist)
	}
	buildVersion, err := strconv.ParseInt(string(match[1]), 10, 64)
	if err != nil {
		t.Fatal(err)
	}
	return buildVersion
}

// checkShippedFiles checks that output holds builtFiles, the files cogship
// writes itself, and the files of want alone, each a copy of its source under
// testdata, at its mode where this system shows modes. Each path is
// slash-separated, under output.
func checkShippedFiles(t *testing.T, output string, builtFiles []string, want map[string]shippedFile) {
	t.Helper()
	got := map[string]fs.FileMode{}
	err := filepath.WalkDir(output, func(file string, entry fs.DirEntry, err error) error {
		if err != nil || entry.IsDir() {
			return err
		}
		info, err := entry.Info()
		if err != nil {
			return err
		}
		relative, err := filepath.Rel(output, file)
		got[filepath.ToSlash(relative)] = info.Mode()
		return err
	})
	if err != nil {
		t.Fatal(err)
	}
	for _, built := range builtFiles {
		if _, ok := got[built]; !ok {
			t.Errorf("no %s in %s", built, output)
		}
		delete(got, built)
	}
	for path, file := range want {
		mode, ok := got[path]
		if !ok {
			t.Errorf("no %s in %s", path, output)
			continue
		}
		delete(got, path)
		copied, err := os.ReadFile(filepath.Join(output, filepath.FromSlash(path)))
		if err != nil {
			t.Fatal(err)
		}
		source, err := os.ReadFile(filepath.Join("testdata", filepath.FromSlash(file.source)))
		if err != nil {
			t.Fatal(err)
		}
		if !bytes.Equal(copied, source) {
			t.Errorf("%s holds %q, want a copy of %s, %q", path, copied, file.source, source)
		}
		// Windows shows only whether a file is read-only, not its mode.
		if runtime.GOOS != "windows" && mode.Perm() != file.mode {
			t.Errorf("%s has mode %v, want %v", path, mode.Perm(), file.mode)
		}
	}
	for path := range got {
		t.Errorf("%s in %s, which the build takes from no tree", path, output)
	}
}

// checkGamePrints runs the test game's executable and checks that it printed
// the files of want, slash-separated paths under output, as plugin found
// them, then the tag extra and the linked value.
func checkGamePrints(t *testing.T, executable, output string, want []string) {
	t.Helper()
	printed, err := exec.Command(executable).Output()
	if err != nil {
		t.Fatalf("running the game: %v", err)
	}
	folder, err := filepath.EvalSymlinks(output)
	if err != nil {
		t.Fatal(err)
	}
	var wantLines []string
	for _, path := range want {
		wantLines = append(wantLines, filepath.Join(folder, filepath.FromSlash(path)))
	}
	wantPrinted := strings.Join(append(wantLines, "true", "linked"), "\n")
	if got := strings.TrimSpace(strings.ReplaceAll(string(printed), "\r\n", "\n")); got != wantPrinted {
		t.Errorf("the game printed\n%s\nwant\n%s", got, wantPrinted)
	}
}
