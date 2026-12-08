package main

import (
	"cmp"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"runtime"
	"slices"
	"strconv"
	"strings"
)

// suggestedNDKPackage is the sdkmanager package of the NDK cog builds
// Android with, named where no NDK is found.
const suggestedNDKPackage = "ndk;29.0.14206865"

// androidToolchain is every program and file cogship builds, packs and signs
// an APK with: the NDK's compilers, the SDK's build-tools and android.jar,
// and the JDK's java and keytool.
type androidToolchain struct {
	clang      string
	clangPlus  string
	aapt2      string
	zipalign   string
	apksigner  string // apksigner.jar, run by java, not its .bat
	androidJar string // of the target SDK
	java       string
	keytool    string
	adb        string // the SDK's platform-tools', found for -test alone
}

// findAndroidToolchain finds the toolchain in the folders options give, else
// through the variables getenv answers, ANDROID_HOME, ANDROID_NDK_HOME and
// JAVA_HOME, else, for the NDK, the newest under the SDK's ndk folder, and,
// for the JDK, java and keytool on PATH through lookPath; the newest
// build-tools under the SDK, android.jar of options' target SDK, and, where
// options.test is set, the SDK's adb. A missing part is an error naming where
// it looked and the sdkmanager package that gives it.
func findAndroidToolchain(options apkOptions, getenv func(string) string, lookPath func(string) (string, error)) (androidToolchain, error) {
	sdk := cmp.Or(options.sdk, getenv("ANDROID_HOME"))
	if sdk == "" {
		return androidToolchain{}, errors.New("cogship: no Android SDK: neither -android-sdk nor ANDROID_HOME names one; Android Studio or the command-line tools' sdkmanager installs one")
	}
	if info, err := os.Stat(sdk); err != nil || !info.IsDir() {
		return androidToolchain{}, fmt.Errorf("cogship: the Android SDK %s, which -android-sdk or ANDROID_HOME names, is no folder", sdk)
	}
	var toolchain androidToolchain
	var problems []error
	if err := toolchain.findNDK(sdk, options.ndk, getenv); err != nil {
		problems = append(problems, err)
	}
	if err := toolchain.findBuildTools(sdk, options.targetLevel); err != nil {
		problems = append(problems, err)
	}
	if options.test {
		toolchain.adb = filepath.Join(sdk, "platform-tools", "adb"+executableSuffix())
		if missing, ok := findMissingFile(toolchain.adb); ok {
			problems = append(problems, fmt.Errorf("cogship: no adb at %s, which -test runs the tests through; sdkmanager %q installs it", missing, "platform-tools"))
		}
	}
	toolchain.androidJar = filepath.Join(sdk, "platforms", "android-"+strconv.Itoa(options.targetLevel), "android.jar")
	if missing, ok := findMissingFile(toolchain.androidJar); ok {
		problems = append(problems, fmt.Errorf("cogship: no android.jar of the target SDK %d at %s; sdkmanager %q installs it", options.targetLevel, missing, "platforms;android-"+strconv.Itoa(options.targetLevel)))
	}
	if err := toolchain.findJDK(options.jdk, getenv, lookPath); err != nil {
		problems = append(problems, err)
	}
	if len(problems) > 0 {
		return androidToolchain{}, errors.Join(problems...)
	}
	return toolchain, nil
}

// newestVersionFolder answers the folder under parent whose name is the
// highest version, its dot-separated numbers compared in order, or false
// when parent holds no folder.
func newestVersionFolder(parent string) (string, bool) {
	entries, err := os.ReadDir(parent)
	if err != nil {
		return "", false
	}
	var versions []string
	for _, entry := range entries {
		if entry.IsDir() {
			versions = append(versions, entry.Name())
		}
	}
	if len(versions) == 0 {
		return "", false
	}
	newest := slices.MaxFunc(versions, func(a, b string) int {
		aParts := strings.Split(a, ".")
		bParts := strings.Split(b, ".")
		for index := range min(len(aParts), len(bParts)) {
			order := strings.Compare(aParts[index], bParts[index])
			aNumber, aErr := strconv.Atoi(aParts[index])
			bNumber, bErr := strconv.Atoi(bParts[index])
			if aErr == nil && bErr == nil {
				order = cmp.Compare(aNumber, bNumber)
			}
			if order != 0 {
				return order
			}
		}
		return cmp.Compare(len(aParts), len(bParts))
	})
	return filepath.Join(parent, newest), true
}

// ndkBin answers the folder of the NDK's prebuilt programs for this machine,
// windows-x86_64, darwin-x86_64 or linux-x86_64, the NDK shipping macOS's for
// both architectures under the one name.
func ndkBin(ndk string) string {
	return filepath.Join(ndk, "toolchains", "llvm", "prebuilt", runtime.GOOS+"-x86_64", "bin")
}

// executableSuffix answers the suffix of the machine's executables, .exe on
// Windows.
func executableSuffix() string {
	if runtime.GOOS == "windows" {
		return ".exe"
	}
	return ""
}

// findMissingFile answers the first of files that is no file, or false when
// each is one.
func findMissingFile(files ...string) (string, bool) {
	for _, file := range files {
		if info, err := os.Stat(file); err != nil || info.IsDir() {
			return file, true
		}
	}
	return "", false
}

// prepareDebugKeystore answers the debug key's keystore,
// ~/.android/debug.keystore, holding the key androiddebugkey, its passwords
// android, made with keytool when missing, as Android Studio makes it.
func (toolchain androidToolchain) prepareDebugKeystore() (string, error) {
	home, err := os.UserHomeDir()
	if err != nil {
		return "", fmt.Errorf("cogship: no home folder to keep the debug key in: %w", err)
	}
	keystore := filepath.Join(home, ".android", "debug.keystore")
	if _, missing := findMissingFile(keystore); !missing {
		return keystore, nil
	}
	if err := os.MkdirAll(filepath.Dir(keystore), 0o755); err != nil {
		return "", fmt.Errorf("cogship: %w", err)
	}
	_, err = runProgram(toolchain.keytool, nil, "-genkeypair", "-keystore", keystore, "-storepass", "android", "-keypass", "android",
		"-alias", "androiddebugkey", "-keyalg", "RSA", "-keysize", "2048", "-validity", "10950", "-dname", "CN=Android Debug,O=Android,C=US")
	return keystore, err
}

// findNDK sets the NDK's clang and clang++ from the folder given, else
// ANDROID_NDK_HOME's, else the newest under the ndk folder of sdk.
func (toolchain *androidToolchain) findNDK(sdk, given string, getenv func(string) string) error {
	ndk := cmp.Or(given, getenv("ANDROID_NDK_HOME"))
	if ndk == "" {
		var ok bool
		if ndk, ok = newestVersionFolder(filepath.Join(sdk, "ndk")); !ok {
			return fmt.Errorf("cogship: no Android NDK: neither -android-ndk nor ANDROID_NDK_HOME names one, and %s holds none; sdkmanager %q installs one", filepath.Join(sdk, "ndk"), suggestedNDKPackage)
		}
	}
	toolchain.clang = filepath.Join(ndkBin(ndk), "clang"+executableSuffix())
	toolchain.clangPlus = filepath.Join(ndkBin(ndk), "clang++"+executableSuffix())
	if missing, ok := findMissingFile(toolchain.clang, toolchain.clangPlus); ok {
		return fmt.Errorf("cogship: the Android NDK %s holds no %s; sdkmanager %q installs one", ndk, missing, suggestedNDKPackage)
	}
	return nil
}

// findBuildTools sets aapt2, zipalign and apksigner.jar from the newest
// build-tools under sdk, naming those of targetLevel where they are missing.
func (toolchain *androidToolchain) findBuildTools(sdk string, targetLevel int) error {
	buildToolsPackage := fmt.Sprintf("build-tools;%d.0.0", targetLevel)
	allBuildTools := filepath.Join(sdk, "build-tools")
	newest, ok := newestVersionFolder(allBuildTools)
	if !ok {
		return fmt.Errorf("cogship: no Android build-tools in %s; sdkmanager %q installs them", allBuildTools, buildToolsPackage)
	}
	toolchain.aapt2 = filepath.Join(newest, "aapt2"+executableSuffix())
	toolchain.zipalign = filepath.Join(newest, "zipalign"+executableSuffix())
	toolchain.apksigner = filepath.Join(newest, "lib", "apksigner.jar")
	if missing, ok := findMissingFile(toolchain.aapt2, toolchain.zipalign, toolchain.apksigner); ok {
		return fmt.Errorf("cogship: the Android build-tools %s hold no %s; sdkmanager %q installs them", newest, missing, buildToolsPackage)
	}
	return nil
}

// findJDK sets java and keytool from the JDK folder given, else JAVA_HOME's,
// else from PATH.
func (toolchain *androidToolchain) findJDK(given string, getenv func(string) string, lookPath func(string) (string, error)) error {
	jdk := cmp.Or(given, getenv("JAVA_HOME"))
	if jdk == "" {
		java, javaErr := lookPath("java")
		keytool, keytoolErr := lookPath("keytool")
		if javaErr != nil || keytoolErr != nil {
			return errors.New("cogship: no JDK: neither -jdk nor JAVA_HOME names one, and PATH holds no java and keytool; sdkmanager installs none, so install a JDK of version 17 or later")
		}
		toolchain.java = java
		toolchain.keytool = keytool
		return nil
	}
	toolchain.java = filepath.Join(jdk, "bin", "java"+executableSuffix())
	toolchain.keytool = filepath.Join(jdk, "bin", "keytool"+executableSuffix())
	if missing, ok := findMissingFile(toolchain.java, toolchain.keytool); ok {
		return fmt.Errorf("cogship: the JDK %s holds no %s; sdkmanager installs none, so install a JDK of version 17 or later", jdk, missing)
	}
	return nil
}
