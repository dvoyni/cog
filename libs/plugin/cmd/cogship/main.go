// Command cogship builds a game with every plugin's redist tree laid beside
// its executable, where github.com/dvoyni/cog/libs/plugin finds each file in a
// build tagged cogship. A game takes it through go.mod's tool directive:
//
//	go get -tool github.com/dvoyni/cog/libs/plugin/cmd/cogship
//	go tool cogship -o dist ./mygame
//	go tool cogship -o dist -app "My Game" -id com.example.mygame ./mygame
//
// Usage:
//
//	cogship -o FOLDER [-app NAME -id IDENTIFIER [APP FLAGS] [MACOS FLAGS | ANDROID FLAGS] | WINDOWS FLAGS] PACKAGE [-- BUILD FLAGS]
//
// It builds PACKAGE, a command, with go build -tags cogship and the build
// flags after --, such as -trimpath, for the GOOS and GOARCH go build takes
// from the environment, into FOLDER. The same flags go to the go
// list that finds what it imports, and a -tags among them is kept beside
// cogship. Every package the command
// imports whose folder holds redist/ contributes its tree: the files of its
// all, <GOOS> and <GOOS>_<GOARCH> folders are copied into FOLDER, keeping
// their paths under their kind folder, those of bin at mode 0755 and every
// other at 0644. Two files for one place, a symbolic link, and two paths
// differing only in case are each an error naming the files, and then nothing
// is built or copied.
//
// Under GOOS windows, for GOARCH 386, amd64 or arm64, the executable holds an
// icon, which Explorer, the taskbar and host's windows show, and, with
// -version, a version resource, from a .syso cogship writes into the
// command's folder, cogship_windows_<GOARCH>.syso, for the build alone and
// removes after it. The icon's images are those of an .ico -icon gives, as
// they are, else ones of 16, 20, 24, 32, 40, 48, 64 and 256 px made from the
// PNGs -icon gives as an APK's launcher icons are, or from cog's icon, an
// .icns ignored. The version resource's FileVersion and ProductVersion are
// -version as it is given, and its fixed versions the numbers it begins
// with, up to four, the rest 0, each 65535 at most. A file in the .syso's
// place, and a .syso of an imported package holding resources, which Go's
// linker takes from one .syso alone, are each an error, and then nothing is
// built. The executable opens no console, -H=windowsgui joined before the
// linker flags of the last -ldflags after --, unless they give a -H of their
// own or -windows-show-console, the flag of a Windows executable alone,
// refused for any other GOOS, keeps the console, with the game's stdout and
// stderr in it.
//
// Under GOOS linux, it lays beside the executable a desktop entry,
// NAME.desktop, NAME being the executable's, which is its Name, Exec and
// Icon, its Categories from -category, one of the Desktop Menu
// Specification's main categories, Game by default, and with -version its
// X-Cog-Version; and the icon, icons/hicolor/<size>x<size>/apps/NAME.png at
// 16, 24, 32, 48, 64, 128, 256 and 512 px, made from the PNGs -icon gives as
// an APK's launcher icons are, or from cog's icon, which host gives every
// window. -name is refused for Linux, and a res file in the place of the
// entry or an icon is an error.
//
// With -app, for GOOS darwin and GOARCH arm64 alone, Apple silicon being the
// only Mac cog runs on, it builds FOLDER/NAME.app instead: the executable,
// named NAME, in its Contents/MacOS, beside a Contents/Info.plist naming it,
// giving IDENTIFIER as its bundle identifier and the build time in minutes
// as its CFBundleVersion, and the files of each tree's lib in
// Contents/Frameworks, of res in Contents/Resources and of bin in
// Contents/MacOS, with its icon, Contents/Resources/AppIcon.icns: the .icns
// -icon gives, as it is, else one cogship writes, with no iconutil, of ten
// PNG images, from 16 to 1024 px, made from the PNGs -icon gives as an APK's
// launcher icons are, or from cog's icon. -name gives CFBundleName and
// CFBundleDisplayName, -app's by default; -version CFBundleShortVersionString;
// -category LSApplicationCategoryType, one of Apple's categories without its
// public.app-category., games by default; and the flags of an .app alone,
// refused for anything else, -macos-min LSMinimumSystemVersion, 13.0 or
// later, 13.0 by default, and -macos-plist KEY=VALUE, repeated, any other
// key, its value a string, or a plist element where it begins with <. It
// signs nothing.
//
// Under GOOS android, for GOARCH arm64 alone, -app and -id are required, and
// it builds FOLDER/NAME.apk: the command built -buildmode=c-shared with cgo,
// as lib<command>.so with that soname, the NDK's clang its CC and CXX unless
// the environment sets them, stored in the APK's lib/arm64-v8a beside every
// .so at the top of each tree's lib folder; a manifest whose activity is the
// framework's NativeActivity loading it, linked by aapt2; aligned by
// zipalign -P 16 and signed by apksigner with the debug key,
// ~/.android/debug.keystore, made with keytool when missing. -name gives the
// manifest's label, -app's by default; -version its versionName; -category
// its appCategory, one of Android's, game by default; and -icon, repeated, a
// square PNG Android's five launcher icons, of 48, 72, 96, 144 and 192 px,
// are made from: each the file of its size, else scaled down from the
// smallest larger file with Catmull-Rom, else scaled up from the largest
// with a warning, an .icns or an .ico ignored, and cog's own icon when no PNG
// is given.
// The flags of an APK alone, refused for any other GOOS, are -android-sdk,
// -android-ndk and -jdk, where the toolchain is, else ANDROID_HOME,
// ANDROID_NDK_HOME (else the newest NDK under the SDK) and JAVA_HOME (else
// PATH); -android-min-sdk, 29 or more, and -android-target-sdk, the minimum
// or more; -android-orientation landscape, portrait or any; and -permission,
// repeated. A missing part of the toolchain is an error naming where cogship
// looked and the sdkmanager package that gives it. -name, -version,
// -category and -icon are refused for a folder, but -version and -icon for a
// Windows executable's, and -version, -category and -icon for a Linux
// executable's.
//
// With -test, under GOOS android, it builds PACKAGE's test binary in place
// of a command, go test -c -buildmode=c-shared, into an APK as it builds a
// game's, in a temporary folder unless -o names one, named PACKAGE.test and
// identified as com.dvoyni.cog.test.PACKAGE unless -app and -id name it,
// which host's activity runs, so the tests import host. It installs the APK
// on the device adb sees, adb the SDK's platform-tools', launches it with the
// test flags between PACKAGE and -- in the launch intent's cog.args,
// -test.timeout=10m first unless they give one, streams what the binary
// prints from logcat, and exits 0 when it prints PASS, 1 when it prints FAIL,
// and 2, showing logcat's tail since the launch, when its process ends with
// neither, as at a crash.
//
// -id, which -app requires and which is given only with it, is the game's
// identifier in reverse domain order, com.example.mygame: two or more words
// joined by dots, each an ASCII letter followed by ASCII letters and digits,
// the form macOS, iOS and Android each accept, since each names an app by
// one.
package main

import (
	"bytes"
	"cmp"
	"errors"
	"flag"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"slices"
	"strings"
)

// usage is the lines errUsage and -h print.
const usage = "usage: cogship -o FOLDER [-app NAME -id IDENTIFIER [APP FLAGS] [MACOS FLAGS | ANDROID FLAGS] | WINDOWS FLAGS] PACKAGE [-- BUILD FLAGS]\n" +
	"       cogship -test [-o FOLDER] [-app NAME -id IDENTIFIER] [APP FLAGS] [ANDROID FLAGS] PACKAGE [TEST FLAGS] [-- BUILD FLAGS]"

func main() {
	err := run(os.Args[1:])
	switch {
	case err == nil, errors.Is(err, flag.ErrHelp):
		return
	case errors.Is(err, errTestsFailed):
		os.Exit(1)
	}
	fmt.Fprintln(os.Stderr, err)
	if errors.Is(err, errNoTestResult) {
		os.Exit(2)
	}
	os.Exit(1)
}

// run parses cogship's arguments, without the command's name, and ships the
// game they name.
func run(arguments []string) error {
	flags := flag.NewFlagSet("cogship", flag.ContinueOnError)
	flags.Usage = func() {
		fmt.Fprintln(flags.Output(), usage)
		flags.PrintDefaults()
	}
	output := flags.String("o", "", "the folder to build the game into, with every plugin's files beside it")
	appName := flags.String("app", "", "the name of a macOS .app or an Android .apk to build the game into, in the folder -o names")
	identifier := flags.String("id", "", "the game's identifier in reverse domain order, com.example.mygame, which -app requires")
	var packaging packagingOptions
	var app appOptions
	var apk apkOptions
	var exe exeOptions
	// givenFlagsOf is the givenFlags of the options each flag recorded sets.
	givenFlagsOf := map[string]*[]string{}
	record := func(givenFlags *[]string, name string) string {
		givenFlagsOf[name] = givenFlags
		return name
	}
	flags.StringVar(&packaging.displayName, record(&packaging.bundleFlags, "name"), "", "the game's name as players see it, else -app's")
	flags.StringVar(&packaging.version, record(&packaging.executableFlags, "version"), "", "the game's version, an .app's CFBundleShortVersionString, an APK's versionName, a Windows executable's version resource or a Linux desktop entry's X-Cog-Version")
	flags.StringVar(&packaging.category, record(&packaging.bundleFlags, "category"), "", "the game's category: one of Apple's public.app-category. suffixes for an .app, games by default, one of Android's appCategory values for an APK, game by default, or one of the Desktop Menu Specification's main categories for a Linux executable, Game by default")
	flags.Func(record(&packaging.executableFlags, "icon"), "a square PNG the icons are made from, repeated for each size, or an .icns an .app or an .ico a Windows executable takes as it is; cog's icon when none", func(icon string) error {
		packaging.icons = append(packaging.icons, icon)
		return nil
	})
	flags.StringVar(&app.minimumSystem, record(&app.givenFlags, "macos-min"), minMacOSVersion, "the lowest macOS the .app runs on, "+minMacOSVersion+" or later")
	flags.Func(record(&app.givenFlags, "macos-plist"), "KEY=VALUE, another key of the .app's Info.plist, its value a string, or a plist element where it begins with <; repeated for each", func(entry string) error {
		key, value, _ := strings.Cut(entry, "=")
		app.plistEntries = append(app.plistEntries, plistEntry{key: key, value: value})
		return nil
	})
	flags.StringVar(&apk.sdk, record(&apk.givenFlags, "android-sdk"), "", "the Android SDK's folder, else ANDROID_HOME's")
	flags.StringVar(&apk.ndk, record(&apk.givenFlags, "android-ndk"), "", "the Android NDK's folder, else ANDROID_NDK_HOME's, else the newest under the SDK's ndk")
	flags.StringVar(&apk.jdk, record(&apk.givenFlags, "jdk"), "", "the JDK's folder, else JAVA_HOME's, else java and keytool on PATH")
	flags.IntVar(&apk.minLevel, record(&apk.givenFlags, "android-min-sdk"), minAndroidLevel, "the lowest Android API level the APK installs on, 29 or more")
	flags.IntVar(&apk.targetLevel, record(&apk.givenFlags, "android-target-sdk"), 35, "the Android API level the APK targets, the minimum or more")
	flags.StringVar(&apk.orientation, record(&apk.givenFlags, "android-orientation"), "any", "the orientations the game launches in: landscape, portrait or any")
	flags.Func(record(&apk.givenFlags, "permission"), "an Android permission the APK asks for, android.permission.INTERNET; repeated for each", func(permission string) error {
		apk.permissions = append(apk.permissions, permission)
		return nil
	})
	flags.BoolVar(&exe.showConsole, record(&exe.givenFlags, "windows-show-console"), false, "build a Windows executable that opens a console beside the game, with its stdout and stderr in it, not one that opens none")
	flags.BoolVar(&apk.test, record(&apk.givenFlags, "test"), false, "build PACKAGE's tests into an APK and run them on the Android device adb sees, with the test flags after PACKAGE, exiting 0 when they pass, 1 when they fail and 2 when the process ends with neither")
	if err := flags.Parse(arguments); err != nil {
		return err
	}
	flags.Visit(func(given *flag.Flag) {
		if givenFlags := givenFlagsOf[given.Name]; givenFlags != nil {
			*givenFlags = append(*givenFlags, "-"+given.Name)
		}
	})
	afterFlags := flags.Args()
	if len(afterFlags) == 0 || *output == "" && !apk.test {
		return errUsage
	}
	apk.testArguments = afterFlags[1:]
	var buildFlags []string
	if separator := slices.Index(apk.testArguments, "--"); separator >= 0 {
		buildFlags = apk.testArguments[separator+1:]
		apk.testArguments = apk.testArguments[:separator]
	}
	if len(apk.testArguments) > 0 && !apk.test {
		return errUsage
	}
	return ship(*output, *appName, *identifier, afterFlags[0], buildFlags, packaging, app, apk, exe)
}

// packagingOptions is what the flags of an .app and an APK alike give, and,
// -version and -icon, a Windows executable's.
type packagingOptions struct {
	displayName string // empty for -app's
	version     string // empty for none
	category    string // empty for the system's default
	icons       []string
	// bundleFlags names each of -name and -category given, which a folder
	// refuses but -category for a Linux executable, and executableFlags each
	// of -version and -icon, which a folder refuses but for a Windows or a
	// Linux executable.
	bundleFlags     []string
	executableFlags []string
}

// checkCategory answers an error unless category is one of categories, the
// categories of system.
func checkCategory(category string, categories []string, system string) error {
	if !slices.Contains(categories, category) {
		return fmt.Errorf("cogship: -category %q is none of %s's: %s", category, system, strings.Join(categories, ", "))
	}
	return nil
}

// ship builds the command pattern names, with buildFlags and the tag cogship,
// into output, or into the .app or .apk named appName and identified by
// identifier in output when appName is not empty, and copies every tree of
// the packages it imports beside it, or in the .app's folders, with the
// Info.plist and icon packaging and app say, or packs their libraries and
// res files into the APK as packaging and apk say; a Windows executable
// holds the icon and version packaging says, and opens no console unless
// exe says to. It checks appName,
// identifier, the options and the trees first, and builds and copies
// nothing when they fail.
func ship(output, appName, identifier, pattern string, buildFlags []string, packaging packagingOptions, app appOptions, apk apkOptions, exe exeOptions) error {
	printedTarget, err := runProgram("go", nil, "env", "GOOS", "GOARCH")
	if err != nil {
		return err
	}
	target := strings.Fields(string(printedTarget))
	if len(target) != 2 {
		return fmt.Errorf("cogship: go env GOOS GOARCH printed %q, not a GOOS and a GOARCH", printedTarget)
	}
	if strings.ContainsAny(appName, `/\`) || appName == "." || appName == ".." {
		return fmt.Errorf("cogship: -app %q is no file name, which an .app and its executable are named by", appName)
	}
	// bundleFlags are the bundle's flags given that a folder refuses: a Linux
	// executable's desktop entry takes -category.
	bundleFlags := packaging.bundleFlags
	if target[0] == "linux" {
		bundleFlags = slices.DeleteFunc(slices.Clone(bundleFlags), func(given string) bool { return given == "-category" })
	}
	switch {
	case target[0] != "windows" && len(exe.givenFlags) > 0:
		return fmt.Errorf("cogship: %s are for a Windows executable, for GOOS windows, not %s", strings.Join(exe.givenFlags, ", "), target[0])
	case target[0] != "android" && len(apk.givenFlags) > 0:
		return fmt.Errorf("cogship: %s are for an Android APK, for GOOS android, not %s", strings.Join(apk.givenFlags, ", "), target[0])
	case len(app.givenFlags) > 0 && (target[0] != "darwin" || appName == ""):
		return fmt.Errorf("cogship: %s are for a macOS .app, built with -app for darwin/arm64", strings.Join(app.givenFlags, ", "))
	case target[0] == "android" && appName == "" && !apk.test:
		return errors.New("cogship: -app and -id are required for GOOS android, whose game ships in an APK alone")
	case len(bundleFlags) > 0 && appName == "" && !apk.test:
		return fmt.Errorf("cogship: %s are for a macOS .app or an Android APK, built with -app, not a folder", strings.Join(bundleFlags, ", "))
	case len(packaging.executableFlags) > 0 && target[0] != "windows" && target[0] != "linux" && appName == "" && !apk.test:
		return fmt.Errorf("cogship: %s are for a macOS .app, an Android APK or a Windows or Linux executable, not a folder", strings.Join(packaging.executableFlags, ", "))
	case appName != "" && target[0] == "darwin" && target[1] != "arm64":
		return fmt.Errorf("cogship: -app builds a macOS .app for Apple silicon, darwin/arm64, not %s/%s", target[0], target[1])
	case appName != "" && target[0] != "darwin" && target[0] != "android":
		return fmt.Errorf("cogship: -app builds a macOS .app, for darwin/arm64, or an Android APK, for GOOS android, not %s", target[0])
	case (appName == "") != (identifier == ""):
		return errors.New("cogship: -app and -id are given together, an .app being known by its identifier")
	case appName != "" && !isIdentifier(identifier):
		return fmt.Errorf("cogship: -id %q is no identifier: two or more words joined by dots, each an ASCII letter followed by ASCII letters and digits", identifier)
	}
	buildFlags = addCogshipTag(buildFlags)
	if target[0] == "android" {
		return shipAPK(output, appName, identifier, pattern, buildFlags, target[1], packaging, apk)
	}
	commandPath, packages, err := listPackages(nil, pattern, buildFlags, false)
	if err != nil {
		return err
	}
	executableFolder, err := filepath.Abs(output)
	if err != nil {
		return fmt.Errorf("cogship: %w", err)
	}
	buildOutput := executableFolder + string(filepath.Separator)
	if appName != "" {
		executableFolder = filepath.Join(executableFolder, appName+".app", "Contents", "MacOS")
		buildOutput = filepath.Join(executableFolder, appName)
	}
	copies, err := planCopies(packages, target[0], target[1], executableFolder)
	if err != nil {
		return err
	}
	if appName != "" {
		appFiles, err := planAppFiles(executableFolder, appName, identifier, packaging, app, copies)
		if err != nil {
			return err
		}
		copies = append(copies, appFiles...)
	}
	var resourcePath string
	var resourceObject []byte
	if target[0] == "windows" {
		if resourcePath, resourceObject, err = planExeResources(commandPath, packages, target[1], packaging); err != nil {
			return err
		}
		if !exe.showConsole {
			buildFlags = addGUISubsystem(buildFlags)
		}
	}
	if target[0] == "linux" {
		linuxFiles, err := planLinuxFiles(executableFolder, nameExecutable(commandPath), packaging, copies)
		if err != nil {
			return err
		}
		copies = append(copies, linuxFiles...)
	}
	if err := os.MkdirAll(executableFolder, 0o755); err != nil {
		return fmt.Errorf("cogship: %w", err)
	}
	buildArguments := append([]string{"build"}, buildFlags...)
	if err := buildWithResourceObject(append(buildArguments, "-o", buildOutput, pattern), resourcePath, resourceObject); err != nil {
		return err
	}
	return copyFiles(copies)
}

// addCogshipTag answers buildFlags with every -tags among them joined into
// one, the tag cogship added, so that a game's own tags are kept beside it.
func addCogshipTag(buildFlags []string) []string {
	kept, values := takeFlag(buildFlags, "tags")
	tags := []string{"cogship"}
	for _, value := range values {
		tags = append(tags, strings.FieldsFunc(value, func(r rune) bool { return r == ',' || r == ' ' })...)
	}
	return append(kept, "-tags="+strings.Join(tags, ","))
}

// takeFlag answers buildFlags without the flag name, given as -name=value,
// --name=value, -name value or --name value, and the value of each it took,
// in order.
func takeFlag(buildFlags []string, name string) (kept, values []string) {
	for index := 0; index < len(buildFlags); index++ {
		flagName, value, hasValue := strings.Cut(buildFlags[index], "=")
		if flagName != "-"+name && flagName != "--"+name {
			kept = append(kept, buildFlags[index])
			continue
		}
		if !hasValue && index+1 < len(buildFlags) {
			index++
			value = buildFlags[index]
		}
		values = append(values, value)
	}
	return kept, values
}

// isIdentifier reports whether identifier is two or more words joined by
// dots, each an ASCII letter followed by ASCII letters and digits.
func isIdentifier(identifier string) bool {
	words := strings.Split(identifier, ".")
	if len(words) < 2 {
		return false
	}
	for _, word := range words {
		if word == "" {
			return false
		}
		for index, character := range word {
			letter := 'a' <= character && character <= 'z' || 'A' <= character && character <= 'Z'
			digit := '0' <= character && character <= '9'
			if !letter && (index == 0 || !digit) {
				return false
			}
		}
	}
	return true
}

// runProgram runs program with arguments, environment added to cogship's,
// and answers what it printed, or an error holding what it printed as an
// error, or else what it printed.
func runProgram(program string, environment []string, arguments ...string) ([]byte, error) {
	command := exec.Command(program, arguments...)
	command.Env = append(os.Environ(), environment...)
	var errorOutput bytes.Buffer
	command.Stderr = &errorOutput
	output, err := command.Output()
	if err != nil {
		printed := cmp.Or(strings.TrimSpace(errorOutput.String()), strings.TrimSpace(string(output)))
		return nil, fmt.Errorf("cogship: %s %s: %w\n%s", filepath.Base(program), strings.Join(arguments, " "), err, printed)
	}
	return output, nil
}
