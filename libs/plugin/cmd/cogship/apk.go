package main

import (
	"archive/zip"
	"cmp"
	"errors"
	"fmt"
	"hash/crc32"
	"io"
	"os"
	"os/exec"
	"path"
	"path/filepath"
	"regexp"
	"slices"
	"strings"
	"time"

	"github.com/dvoyni/cog/libs/plugin/internal/redisttree"
)

// minAndroidLevel is the lowest Android API level cog runs on, and
// -android-min-sdk's default.
const minAndroidLevel = 29

// majorVersionPattern matches the last element of a module's major version
// path, v2 and on, which go build skips to name an executable.
var majorVersionPattern = regexp.MustCompile(`^v[2-9][0-9]*$`)

// zipEpoch is the earliest time a zip entry holds, which every entry cogship
// adds to an APK is dated, as aapt2 dates its own, so that the time of a
// build changes no byte of the entries of its libraries and assets.
var zipEpoch = time.Date(1980, time.January, 1, 0, 0, 0, 0, time.UTC)

// apkOptions is what cogship's Android flags give.
type apkOptions struct {
	sdk         string
	ndk         string
	jdk         string
	minLevel    int
	targetLevel int
	orientation string
	permissions []string
	// test builds the package's test binary in place of a command and runs
	// it on the device, with testArguments, the flags it is given.
	test          bool
	testArguments []string
	// givenFlags names each Android flag given, which another system
	// refuses.
	givenFlags []string
}

// shipAPK builds the command pattern names, with buildFlags, as a c-shared
// library for android on goarch, and packs it, with every library and res
// file of the trees of the packages it imports, into output/appName.apk,
// identified by identifier and signed with the debug key, as packaging and
// options say.
// Where options.test is set it builds the package's test binary instead,
// into a temporary folder where output is empty, named and identified after
// the package where appName is empty, and runs it on the device as
// runDeviceTest does. It checks options, the toolchain and the trees first,
// and builds nothing when they fail.
func shipAPK(output, appName, identifier, pattern string, buildFlags []string, goarch string, packaging packagingOptions, options apkOptions) error {
	if goarch != "arm64" {
		return fmt.Errorf("cogship: an Android APK is built for GOARCH arm64 alone, not %s", goarch)
	}
	if options.minLevel < minAndroidLevel {
		return fmt.Errorf("cogship: -android-min-sdk %d is below %d, the lowest Android API level cog runs on", options.minLevel, minAndroidLevel)
	}
	if options.targetLevel < options.minLevel {
		return fmt.Errorf("cogship: -android-target-sdk %d is below -android-min-sdk %d", options.targetLevel, options.minLevel)
	}
	if _, ok := androidScreenOrientations[options.orientation]; !ok {
		return fmt.Errorf("cogship: -android-orientation %q is none of landscape, portrait and any", options.orientation)
	}
	category := cmp.Or(packaging.category, defaultAndroidCategory)
	if err := checkCategory(category, androidCategories, "Android"); err != nil {
		return err
	}
	icons, warnings, err := makeLauncherIcons(packaging.icons)
	if err != nil {
		return err
	}
	for _, warning := range warnings {
		fmt.Fprintln(os.Stderr, warning)
	}
	toolchain, err := findAndroidToolchain(options, os.Getenv, exec.LookPath)
	if err != nil {
		return err
	}
	environment := []string{"CGO_ENABLED=1"}
	compilerTarget := fmt.Sprintf("--target=aarch64-linux-android%d", options.minLevel)
	if os.Getenv("CC") == "" {
		environment = append(environment, fmt.Sprintf("CC='%s' %s", toolchain.clang, compilerTarget))
	}
	if os.Getenv("CXX") == "" {
		environment = append(environment, fmt.Sprintf("CXX='%s' %s", toolchain.clangPlus, compilerTarget))
	}
	command, packages, err := listPackages(environment, pattern, buildFlags, options.test)
	if err != nil {
		return err
	}
	command = strings.TrimSuffix(command, ".test")
	libraryName := path.Base(command)
	if parent := path.Dir(command); majorVersionPattern.MatchString(libraryName) && parent != "." {
		libraryName = path.Base(parent)
	}
	library := fileCopy{folder: redisttree.AndroidLibraryFolder, path: "lib" + libraryName + ".so"}
	treeFiles, err := planAPKFiles(packages, goarch, library)
	if err != nil {
		return err
	}
	hasCode := slices.ContainsFunc(treeFiles, func(file fileCopy) bool { return file.folder == redisttree.AndroidCodeFolder })
	if options.test && !hasCode {
		return fmt.Errorf("cogship: the tests of %s import no plugin carrying a dex, as host carries the activity that runs them", pattern)
	}
	buildFlags, err = addSoname(buildFlags, library.path)
	if err != nil {
		return err
	}
	work, err := os.MkdirTemp("", "cogship-apk-")
	if err != nil {
		return fmt.Errorf("cogship: %w", err)
	}
	defer os.RemoveAll(work)
	if options.test {
		output = cmp.Or(output, work)
		if appName == "" {
			appName = libraryName + ".test"
			identifier = "com.dvoyni.cog.test." + makeIdentifierWord(libraryName)
		}
	}
	manifest := filepath.Join(work, "AndroidManifest.xml")
	written := makeAndroidManifest(androidManifestOptions{
		identifier:  identifier,
		label:       cmp.Or(packaging.displayName, appName),
		category:    category,
		libraryName: libraryName,
		minLevel:    options.minLevel,
		targetLevel: options.targetLevel,
		orientation: options.orientation,
		version:     packaging.version,
		versionCode: time.Now().Unix() / 60,
		permissions: options.permissions,
		hasCode:     hasCode,
	})
	if err := os.WriteFile(manifest, written, 0o644); err != nil {
		return fmt.Errorf("cogship: %w", err)
	}
	androidResourceFolder := filepath.Join(work, "res")
	if err := writeLauncherIcons(androidResourceFolder, icons); err != nil {
		return fmt.Errorf("cogship: %w", err)
	}
	compiled := filepath.Join(work, "compiled.zip")
	if _, err := runProgram(toolchain.aapt2, nil, "compile", "--dir", androidResourceFolder, "-o", compiled); err != nil {
		return err
	}
	linked := filepath.Join(work, "linked.apk")
	if _, err := runProgram(toolchain.aapt2, nil, "link", "-o", linked, "--manifest", manifest, "-I", toolchain.androidJar, compiled); err != nil {
		return err
	}
	keystore, err := toolchain.prepareDebugKeystore()
	if err != nil {
		return err
	}
	library.source = filepath.Join(work, library.path)
	buildArguments := []string{"build"}
	if options.test {
		buildArguments = []string{"test", "-c"}
	}
	buildArguments = append(append(buildArguments, "-buildmode=c-shared"), buildFlags...)
	if _, err := runProgram("go", environment, append(buildArguments, "-o", library.source, pattern)...); err != nil {
		return err
	}
	unaligned := filepath.Join(work, "unaligned.apk")
	if err := writeAPK(linked, unaligned, append([]fileCopy{library}, treeFiles...)); err != nil {
		return fmt.Errorf("cogship: packing %s: %w", unaligned, err)
	}
	aligned := filepath.Join(work, "aligned.apk")
	if _, err := runProgram(toolchain.zipalign, nil, "-f", "-P", "16", "4", unaligned, aligned); err != nil {
		return err
	}
	if err := os.MkdirAll(output, 0o755); err != nil {
		return fmt.Errorf("cogship: %w", err)
	}
	signed := filepath.Join(output, appName+".apk")
	_, err = runProgram(toolchain.java, nil, "-jar", toolchain.apksigner, "sign",
		"--ks", keystore, "--ks-pass", "pass:android", "--ks-key-alias", "androiddebugkey", "--key-pass", "pass:android",
		"--v4-signing-enabled", "false", "--out", signed, aligned)
	if err != nil || !options.test {
		return err
	}
	return runDeviceTest(toolchain.adb, signed, identifier, options.testArguments)
}

// makeIdentifierWord answers name as a word of an identifier: its ASCII
// letters and digits, after a p where it starts with none of the letters.
func makeIdentifierWord(name string) string {
	word := strings.Map(func(r rune) rune {
		if 'a' <= r && r <= 'z' || 'A' <= r && r <= 'Z' || '0' <= r && r <= '9' {
			return r
		}
		return -1
	}, name)
	if word == "" || word[0] < 'A' {
		word = "p" + word
	}
	return word
}

// planAPKFiles answers the copies that add the files of the trees of
// packages for android on goarch to an APK: the libraries, .so files, of
// lib; its .dex files at the APK's root, redisttree.AndroidCodeFolder, as classes.dex,
// classes2.dex and on, in the order of packages; and every file of res,
// merged, in the APK's assets. It answers an error naming each library or
// dex in a folder under lib, which Android does not load, or a library
// claiming the game's own library's place, and every error planCopies
// answers. Other files of lib, and every file of bin, are left out.
func planAPKFiles(packages []listedPackage, goarch string, library fileCopy) ([]fileCopy, error) {
	copies, err := planCopies(packages, "android", goarch, "")
	if err != nil {
		return nil, err
	}
	var files []fileCopy
	var problems []error
	dexCount := 0
	for _, plannedCopy := range copies {
		isDex := strings.HasSuffix(plannedCopy.path, ".dex")
		switch {
		case plannedCopy.folder == redisttree.AndroidAssetFolder:
			files = append(files, plannedCopy)
		case !strings.HasSuffix(plannedCopy.path, ".so") && !isDex:
		case strings.Contains(plannedCopy.path, "/"):
			problems = append(problems, fmt.Errorf("cogship: %s is in a folder under lib, which Android loads no library or dex from", plannedCopy.source))
		case isDex:
			dexCount++
			plannedCopy.folder = redisttree.AndroidCodeFolder
			plannedCopy.path = "classes.dex"
			if dexCount > 1 {
				plannedCopy.path = fmt.Sprintf("classes%d.dex", dexCount)
			}
			files = append(files, plannedCopy)
		default:
			files = append(files, plannedCopy)
		}
	}
	library.source = "the game's own library"
	problems = append(problems, checkPlaces(append([]fileCopy{library}, files...))...)
	if len(problems) > 0 {
		return nil, errors.Join(problems...)
	}
	return files, nil
}

// addSoname answers buildFlags with -extldflags=-Wl,-soname,soname added to
// the last of their -ldflags, which go build takes, or as -ldflags of its
// own, since Go's linker names no shared library, or an error when those
// -ldflags set -extldflags, which this replaces.
func addSoname(buildFlags []string, soname string) ([]string, error) {
	kept, values := takeFlag(buildFlags, "ldflags")
	linkerFlags := ""
	if len(values) > 0 {
		linkerFlags = values[len(values)-1]
	}
	if strings.Contains(linkerFlags, "-extldflags") {
		return nil, fmt.Errorf("cogship: -ldflags %q sets -extldflags, which an Android build sets to name its library", linkerFlags)
	}
	return append(kept, "-ldflags="+strings.TrimSpace(linkerFlags+" -extldflags=-Wl,-soname,"+soname)), nil
}

// writeAPK writes the APK unaligned, a copy of the APK linked with each of
// files added, stored, under its slash-separated folder, empty for the root,
// and path, as Android maps a library out of an APK only when it is stored,
// and its asset manager reads a stored asset in place.
func writeAPK(linked, unaligned string, files []fileCopy) error {
	reader, err := zip.OpenReader(linked)
	if err != nil {
		return err
	}
	defer reader.Close()
	file, err := os.Create(unaligned)
	if err != nil {
		return err
	}
	defer file.Close()
	writer := zip.NewWriter(file)
	for _, linkedFile := range reader.File {
		if err := writer.Copy(linkedFile); err != nil {
			return err
		}
	}
	for _, treeFile := range files {
		if err := addStoredEntry(writer, path.Join(treeFile.folder, treeFile.path), treeFile.source); err != nil {
			return err
		}
	}
	if err := writer.Close(); err != nil {
		return err
	}
	return file.Close()
}

// addStoredEntry adds source to writer, stored under name: it reads source
// twice, for its checksum and then its bytes, so that no library is held in
// memory, and writes no data descriptor, which CreateHeader would.
func addStoredEntry(writer *zip.Writer, name, source string) error {
	file, err := os.Open(source)
	if err != nil {
		return err
	}
	defer file.Close()
	checksum := crc32.NewIEEE()
	size, err := io.Copy(checksum, file)
	if err != nil {
		return err
	}
	if _, err := file.Seek(0, io.SeekStart); err != nil {
		return err
	}
	entryWriter, err := writer.CreateRaw(&zip.FileHeader{
		Name:               name,
		Method:             zip.Store,
		Modified:           zipEpoch,
		CRC32:              checksum.Sum32(),
		CompressedSize64:   uint64(size),
		UncompressedSize64: uint64(size),
	})
	if err != nil {
		return err
	}
	_, err = io.Copy(entryWriter, file)
	return err
}
