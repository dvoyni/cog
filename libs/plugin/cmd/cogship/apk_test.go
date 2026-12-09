package main

import (
	"archive/zip"
	"bytes"
	"errors"
	"io/fs"
	"os"
	"os/exec"
	"path/filepath"
	"slices"
	"strings"
	"testing"
)

func TestAnAPKIsBuiltWithTheGamesAndEveryPluginsLibraryAndResFileStoredAlignedAndSigned(t *testing.T) {
	sdk := os.Getenv("ANDROID_HOME")
	if sdk == "" {
		t.Skip("no Android SDK: ANDROID_HOME names none")
	}
	t.Setenv("GOOS", "android")
	t.Setenv("GOARCH", "arm64")
	home := t.TempDir()
	t.Setenv("HOME", home)
	t.Setenv("USERPROFILE", home)
	output := t.TempDir()
	err := run([]string{"-o", output, "-app", "Game & Co", "-id", "com.example.gameandco",
		"-version", `@1.2'3 "beta" \ x`, "-name", "Game & Co: Deluxe", "-category", "audio", "-permission", "android.permission.INTERNET", "-android-orientation", "landscape",
		"./testdata/game", "--", "-tags=extra", "-ldflags=-X main.linkedValue=linked"})
	if err != nil {
		t.Fatal(err)
	}
	entries, err := os.ReadDir(output)
	if err != nil {
		t.Fatal(err)
	}
	if len(entries) != 1 || entries[0].Name() != "Game & Co.apk" {
		t.Fatalf("%s holds %v, want Game & Co.apk alone", output, entries)
	}
	apk := filepath.Join(output, "Game & Co.apk")
	if _, err := os.Stat(filepath.Join(home, ".android", "debug.keystore")); err != nil {
		t.Errorf("no debug key made: %v", err)
	}
	reader, err := zip.OpenReader(apk)
	if err != nil {
		t.Fatal(err)
	}
	defer reader.Close()
	var names []string
	for _, file := range reader.File {
		if !strings.HasPrefix(file.Name, "META-INF/") {
			names = append(names, file.Name)
		}
		if file.Name == "assets/licenses/first.txt" && file.Method != zip.Store {
			t.Errorf("%s is stored by method %d, want stored", file.Name, file.Method)
		}
		if !strings.HasPrefix(file.Name, "lib/") {
			continue
		}
		offset, err := file.DataOffset()
		if err != nil {
			t.Fatal(err)
		}
		if file.Method != zip.Store || offset%16384 != 0 {
			t.Errorf("%s is stored by method %d at offset %d, want stored at a 16 KiB page", file.Name, file.Method, offset)
		}
	}
	slices.Sort(names)
	want := []string{"AndroidManifest.xml", "assets/licenses/first.txt", "lib/arm64-v8a/libfirst.so", "lib/arm64-v8a/libgame.so", "resources.arsc"}
	cogIcons, _, err := makeLauncherIcons(nil)
	if err != nil {
		t.Fatal(err)
	}
	for _, icon := range cogIcons {
		name := "res/mipmap-" + icon.density + "-v4/ic_launcher.png"
		want = append(want, name)
		if packed, err := fs.ReadFile(reader, name); err == nil {
			checkLauncherIcons(t, []launcherIcon{{icon.density, icon.size, packed}}, []launcherIcon{icon})
		}
	}
	slices.Sort(want)
	if !slices.Equal(names, want) {
		t.Errorf("the APK holds %v beside its signature, want %v", names, want)
	}
	firstLibrary, err := fs.ReadFile(reader, "lib/arm64-v8a/libfirst.so")
	if err != nil {
		t.Fatal(err)
	}
	if source, err := os.ReadFile(filepath.FromSlash("testdata/firstplugin/redist/android/lib/libfirst.so")); err != nil || !bytes.Equal(firstLibrary, source) {
		t.Errorf("libfirst.so holds %q, want a copy of firstplugin's android library (%v)", firstLibrary, err)
	}
	firstLicense, err := fs.ReadFile(reader, "assets/licenses/first.txt")
	if err != nil {
		t.Fatal(err)
	}
	if source, err := os.ReadFile(filepath.FromSlash("testdata/firstplugin/redist/all/res/licenses/first.txt")); err != nil || !bytes.Equal(firstLicense, source) {
		t.Errorf("assets/licenses/first.txt holds %q, want a copy of firstplugin's res file (%v)", firstLicense, err)
	}
	toolchain, err := findAndroidToolchain(apkOptions{targetLevel: 35}, os.Getenv, exec.LookPath)
	if err != nil {
		t.Fatal(err)
	}
	printed, err := exec.Command(toolchain.aapt2, "dump", "xmltree", "--file", "AndroidManifest.xml", apk).CombinedOutput()
	if err != nil {
		t.Fatalf("aapt2 dump xmltree: %v\n%s", err, printed)
	}
	for _, want := range []string{
		`package="com.example.gameandco"`,
		`label(0x01010001)="Game & Co: Deluxe"`,
		`appCategory(0x01010545)=1`, // audio
		`icon(0x01010002)=@`,
		`versionName(0x0101021c)="@1.2'3 "beta" \ x"`, // aapt2 prints it unescaped
		`minSdkVersion(0x0101020c)=29`,
		`targetSdkVersion(0x01010270)=35`,
		`name(0x01010003)="android.permission.INTERNET"`,
		`hasCode(0x0101000c)=false`,
		`extractNativeLibs(0x010104ea)=false`,
		`name(0x01010003)="android.app.NativeActivity"`,
		`screenOrientation(0x0101001e)=11`, // userLandscape
		`value(0x01010024)="game"`,
	} {
		if !strings.Contains(string(printed), want) {
			t.Errorf("the manifest holds no %s:\n%s", want, printed)
		}
	}
	if printed, err := exec.Command(toolchain.java, "-jar", toolchain.apksigner, "verify", apk).CombinedOutput(); err != nil {
		t.Errorf("apksigner verify: %v\n%s", err, printed)
	}
}

func TestAnAPKWithItsLevelsOutOfRangeACategoryOfNoNameOrForAnotherArchitectureFailsWithNothingBuilt(t *testing.T) {
	for _, test := range []struct {
		name      string
		goarch    string
		flags     []string
		wantNamed string
	}{
		{"a minimum below 29", "arm64", []string{"-android-min-sdk", "28"}, "-android-min-sdk 28"},
		{"a target below the minimum", "arm64", []string{"-android-min-sdk", "33", "-android-target-sdk", "32"}, "-android-target-sdk 32"},
		{"an orientation of no name", "arm64", []string{"-android-orientation", "sideways"}, "sideways"},
		{"a category of macOS's", "arm64", []string{"-category", "puzzle-games"}, `-category "puzzle-games"`},
		{"amd64", "amd64", nil, "amd64"},
	} {
		t.Run(test.name, func(t *testing.T) {
			t.Setenv("GOOS", "android")
			t.Setenv("GOARCH", test.goarch)
			t.Setenv("ANDROID_HOME", filepath.Join(t.TempDir(), "no sdk"))
			checkRunFailsNaming(t, append(append([]string{"-app", "Game", "-id", "com.example.game"}, test.flags...), "./testdata/game"), test.wantNamed)
		})
	}
}

func TestAndroidFlagsForAnotherSystemAndAnAndroidGameWithoutAnAppFailWithNothingBuilt(t *testing.T) {
	for _, test := range []struct {
		goos      string
		flags     []string
		wantNamed string
	}{
		{"windows", []string{"-category", "game"}, "-category"},
		{"linux", []string{"-permission", "android.permission.INTERNET"}, "-permission"},
		{"darwin", []string{"-app", "Game", "-id", "com.example.game", "-android-min-sdk", "30"}, "-android-min-sdk"},
		{"windows", []string{"-jdk", "jdk", "-android-sdk", "sdk"}, "-android-sdk, -jdk"},
		{"darwin", []string{"-icon", "icon.png"}, "-icon"},
		{"android", nil, "-app"},
	} {
		t.Run(test.goos+" "+strings.Join(test.flags, " "), func(t *testing.T) {
			t.Setenv("GOOS", test.goos)
			t.Setenv("GOARCH", "arm64")
			checkRunFailsNaming(t, append(test.flags, "./testdata/game"), test.wantNamed)
		})
	}
}

func TestAnAPKTakesEveryTopLibraryAndDexOfLibAndEveryResFileInItsAssets(t *testing.T) {
	module := t.TempDir()
	writeFile(t, filepath.Join(module, "first", "redist", "android", "lib", "libfirst.so"), "first")
	writeFile(t, filepath.Join(module, "first", "redist", "android", "lib", "classes.dex"), "dex")
	writeFile(t, filepath.Join(module, "first", "redist", "android", "lib", "First.java"), "source")
	writeFile(t, filepath.Join(module, "first", "redist", "all", "res", "notice.txt"), "notice")
	writeFile(t, filepath.Join(module, "first", "redist", "all", "res", "pictures", "icons", "close.png"), "close")
	writeFile(t, filepath.Join(module, "second", "redist", "android_arm64", "lib", "libsecond.so"), "second")
	writeFile(t, filepath.Join(module, "second", "redist", "android", "lib", "second.dex"), "dex")
	writeFile(t, filepath.Join(module, "second", "redist", "android", "res", "sounds", "click.ogg"), "click")
	writeFile(t, filepath.Join(module, "second", "redist", "all", "bin", "tool"), "tool")
	writeFile(t, filepath.Join(module, "second", "redist", "linux", "lib", "liblinux.so"), "linux")
	writeFile(t, filepath.Join(module, "second", "redist", "linux", "res", "linux.txt"), "linux")
	packages := []listedPackage{{ImportPath: "first", Dir: filepath.Join(module, "first")}, {ImportPath: "second", Dir: filepath.Join(module, "second")}}
	files, err := planAPKFiles(packages, "arm64", gameLibrary)
	if err != nil {
		t.Fatal(err)
	}
	want := []fileCopy{
		{filepath.Join(module, "first", "redist", "android", "lib", "classes.dex"), "", "classes.dex", 0o644, ""},
		{filepath.Join(module, "first", "redist", "android", "lib", "libfirst.so"), "lib/arm64-v8a", "libfirst.so", 0o644, ""},
		{filepath.Join(module, "first", "redist", "all", "res", "notice.txt"), "assets", "notice.txt", 0o644, ""},
		{filepath.Join(module, "first", "redist", "all", "res", "pictures", "icons", "close.png"), "assets", "pictures/icons/close.png", 0o644, ""},
		{filepath.Join(module, "second", "redist", "android_arm64", "lib", "libsecond.so"), "lib/arm64-v8a", "libsecond.so", 0o644, ""},
		{filepath.Join(module, "second", "redist", "android", "lib", "second.dex"), "", "classes2.dex", 0o644, ""},
		{filepath.Join(module, "second", "redist", "android", "res", "sounds", "click.ogg"), "assets", "sounds/click.ogg", 0o644, ""},
	}
	if !slices.Equal(files, want) {
		t.Errorf("planned %v, want %v", files, want)
	}
}

func TestALibraryOrDexInAFolderOrALibraryNamedAsTheGamesFailsNamingIt(t *testing.T) {
	for _, file := range []string{"first/redist/android/lib/arm/libfirst.so", "first/redist/android/lib/java/classes.dex", "first/redist/all/lib/LibGame.so"} {
		t.Run(file, func(t *testing.T) {
			module := t.TempDir()
			writeFile(t, filepath.Join(module, filepath.FromSlash(file)), "library")
			_, err := planAPKFiles([]listedPackage{{ImportPath: "first", Dir: filepath.Join(module, "first")}}, "arm64", gameLibrary)
			if path := filepath.Join(module, filepath.FromSlash(file)); err == nil || !strings.Contains(err.Error(), path) {
				t.Errorf("answered %v, want an error naming %s", err, path)
			}
		})
	}
}

func TestTheSonameIsAddedToTheLastLinkerFlags(t *testing.T) {
	for _, test := range []struct {
		flags []string
		want  []string
	}{
		{nil, []string{"-ldflags=-extldflags=-Wl,-soname,libgame.so"}},
		{[]string{"-tags=cogship", "-ldflags=-s -w"}, []string{"-tags=cogship", "-ldflags=-s -w -extldflags=-Wl,-soname,libgame.so"}},
		{[]string{"-ldflags", "-s", "--ldflags=-X main.value=v", "-trimpath"}, []string{"-trimpath", "-ldflags=-X main.value=v -extldflags=-Wl,-soname,libgame.so"}},
	} {
		got, err := addSoname(test.flags, "libgame.so")
		if err != nil || !slices.Equal(got, test.want) {
			t.Errorf("%q gives %q (%v), want %q", test.flags, got, err, test.want)
		}
	}
	if _, err := addSoname([]string{"-ldflags=-extldflags=-static"}, "libgame.so"); err == nil || !strings.Contains(err.Error(), "-extldflags") {
		t.Errorf("linker flags setting -extldflags answered %v, want an error naming it", err)
	}
}

// gameLibrary is the test game's library in an APK.
var gameLibrary = fileCopy{folder: "lib/arm64-v8a", path: "libgame.so"}

// checkRunFailsNaming checks that running cogship with arguments and an
// output folder fails with an error naming each of wantNamed, and leaves the
// folder unmade.
func checkRunFailsNaming(t *testing.T, arguments []string, wantNamed ...string) {
	t.Helper()
	output := filepath.Join(t.TempDir(), "dist")
	err := run(append([]string{"-o", output}, arguments...))
	if err == nil {
		t.Fatal("answered no error")
	}
	for _, named := range wantNamed {
		if !strings.Contains(err.Error(), named) {
			t.Errorf("%q does not name %s", err, named)
		}
	}
	if _, statErr := os.Stat(output); !errors.Is(statErr, fs.ErrNotExist) {
		t.Errorf("the output folder %s was made (%v), want nothing built", output, statErr)
	}
}
