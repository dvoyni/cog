package main

import (
	"bytes"
	"debug/pe"
	"encoding/binary"
	"os"
	"path/filepath"
	"runtime"
	"slices"
	"testing"
)

// exeResourceKey names a resource of a Windows executable: its type and its
// number.
type exeResourceKey struct {
	resourceType, id uint16
}

func TestA386WindowsExecutableHoldsCogsIconByDefaultAndNoVersion(t *testing.T) {
	// The test game's build for each system checks windows/amd64's, and the
	// test plugins' trees collide for windows/arm64, which the next test
	// builds without them.
	t.Setenv("GOOS", "windows")
	t.Setenv("GOARCH", "386")
	output := t.TempDir()
	if err := run([]string{"-o", output, "./testdata/game"}); err != nil {
		t.Fatal(err)
	}
	images, _, err := makeExeIcon(nil)
	if err != nil {
		t.Fatal(err)
	}
	checkExeResources(t, filepath.Join(output, "game.exe"), images, nil)
	checkNoResourceObjectLeft(t)
	checkSubsystem(t, filepath.Join(output, "game.exe"), pe.IMAGE_SUBSYSTEM_WINDOWS_GUI)
}

func TestAWindowsExecutableOpensAConsoleWithItsFlag(t *testing.T) {
	t.Setenv("GOOS", "windows")
	t.Setenv("GOARCH", "amd64")
	output := t.TempDir()
	if err := run([]string{"-o", output, "-windows-show-console", "./testdata/game", "--", "-ldflags=-X main.linkedValue=linked"}); err != nil {
		t.Fatal(err)
	}
	checkSubsystem(t, filepath.Join(output, "game.exe"), pe.IMAGE_SUBSYSTEM_WINDOWS_CUI)
}

func TestTheGUISubsystemJoinsTheLinkerFlagsOfTheLastLdflags(t *testing.T) {
	for _, test := range []struct{ given, want []string }{
		{nil, []string{"-ldflags=-H=windowsgui"}},
		{[]string{"-tags=cogship", "-ldflags=-s", "--ldflags", "-X main.value=1"}, []string{"-tags=cogship", "-ldflags=-H=windowsgui -X main.value=1"}},
		{[]string{"-ldflags=-H=windows", "-trimpath"}, []string{"-trimpath", "-ldflags=-H=windowsgui -H=windows"}},
	} {
		if got := addGUISubsystem(test.given); !slices.Equal(got, test.want) {
			t.Errorf("%q answered %q, want %q", test.given, got, test.want)
		}
	}
}

func TestAnArm64WindowsExecutableHoldsItsResources(t *testing.T) {
	t.Setenv("GOOS", "windows")
	t.Setenv("GOARCH", "arm64")
	commandPath, packages, err := listPackages(nil, "./testdata/game", nil, false)
	if err != nil {
		t.Fatal(err)
	}
	path, object, err := planExeResources(commandPath, packages, "arm64", packagingOptions{version: "4.5"})
	if err != nil {
		t.Fatal(err)
	}
	executable := filepath.Join(t.TempDir(), "game.exe")
	if err := buildWithResourceObject([]string{"build", "-o", executable, "./testdata/game"}, path, object); err != nil {
		t.Fatal(err)
	}
	images, _, err := makeExeIcon(nil)
	if err != nil {
		t.Fatal(err)
	}
	version, err := makeVersionInfo("4.5")
	if err != nil {
		t.Fatal(err)
	}
	checkExeResources(t, executable, images, version)
	checkNoResourceObjectLeft(t)
}

func TestAWindowsExecutableTakesItsIconAndVersionFromItsFlags(t *testing.T) {
	t.Setenv("GOOS", "windows")
	t.Setenv("GOARCH", "amd64")
	output := t.TempDir()
	icon := writeIcon(t, t.TempDir(), "icon.png", 256, 256)
	if err := run([]string{"-o", output, "-icon", icon, "-version", "1.2.3-beta", "./testdata/game"}); err != nil {
		t.Fatal(err)
	}
	images, _, err := makeExeIcon([]string{icon})
	if err != nil {
		t.Fatal(err)
	}
	version, err := makeVersionInfo("1.2.3-beta")
	if err != nil {
		t.Fatal(err)
	}
	executable := filepath.Join(output, "game.exe")
	checkExeResources(t, executable, images, version)
	checkNoResourceObjectLeft(t)
	checkSubsystem(t, executable, pe.IMAGE_SUBSYSTEM_WINDOWS_GUI)
	if runtime.GOOS == "windows" && runtime.GOARCH == "amd64" {
		checkWindowsReadsTheResources(t, executable, "1.2.3-beta", [4]uint16{1, 2, 3, 0})
	}
}

func TestAnIconGroupNamesEachImageByItsEntryAndNumber(t *testing.T) {
	images := []exeIconImage{
		{entry: [12]byte{16, 16, 0, 0, 1, 0, 32, 0, 3, 0, 0, 0}, data: []byte("one")},
		{entry: [12]byte{0, 0, 0, 0, 1, 0, 32, 0, 4, 0, 0, 0}, data: []byte("four")},
	}
	want := []byte{
		0, 0, 1, 0, 2, 0, // reserved, an icon, two images
		16, 16, 0, 0, 1, 0, 32, 0, 3, 0, 0, 0, 1, 0, // the first's entry and number
		0, 0, 0, 0, 1, 0, 32, 0, 4, 0, 0, 0, 2, 0, // the second's
	}
	if got := encodeIconGroup(images); !bytes.Equal(got, want) {
		t.Errorf("the group is %v, want %v", got, want)
	}
}

func TestTheResourceObjectIsRemovedWhenTheBuildFails(t *testing.T) {
	t.Setenv("GOOS", "windows")
	t.Setenv("GOARCH", "amd64")
	if err := run([]string{"-o", t.TempDir(), "./testdata/game", "--", "-gcflags=all=-no-such-flag"}); err == nil {
		t.Fatal("answered no error, want the build's")
	}
	checkNoResourceObjectLeft(t)
}

func TestAWindowsBuildFailsWithNothingBuiltForAResourceObjectInItsWayOrFlagsOfAnotherSystem(t *testing.T) {
	t.Setenv("GOOS", "windows")
	t.Setenv("GOARCH", "amd64")
	object, err := encodeResourceObject("amd64", []exeResource{{exeResourceTypeVersion, 1, []byte("version")}})
	if err != nil {
		t.Fatal(err)
	}
	for _, name := range []string{"cogship_windows_amd64.syso", "game_windows.syso"} {
		t.Run(name, func(t *testing.T) {
			path := filepath.Join("testdata", "game", name)
			writeFile(t, path, string(object))
			defer os.Remove(path)
			checkRunFailsNaming(t, []string{"./testdata/game"}, name)
		})
	}
	checkRunFailsNaming(t, []string{"-version", "1.70000", "-icon", "missing.png", "./testdata/game"}, "70000", "missing.png")
	checkRunFailsNaming(t, []string{"-name", "Game", "-category", "games", "-icon", "icon.png", "./testdata/game"}, "-category, -name are", "not a folder")
}

// checkExeResources checks that the Windows executable at path holds, in US
// English, the images of an icon, numbered from 1, the icon's group naming
// them, numbered 1, and version, numbered 1, unless it is nil, and no other
// resource.
func checkExeResources(t *testing.T, path string, images []exeIconImage, version []byte) {
	t.Helper()
	resources := readExeResources(t, path)
	group := encodeIconGroup(images)
	for index, image := range images {
		id := uint16(index + 1)
		if got := resources[exeResourceKey{exeResourceTypeIcon, id}]; !bytes.Equal(got, image.data) {
			t.Errorf("the icon's image %d holds %d bytes of other data than the %d wanted", id, len(got), len(image.data))
		}
		delete(resources, exeResourceKey{exeResourceTypeIcon, id})
	}
	if got := resources[exeResourceKey{exeResourceTypeIconGroup, exeIconGroupID}]; !bytes.Equal(got, group) {
		t.Errorf("the icon's group is %x, want %x", got, group)
	}
	delete(resources, exeResourceKey{exeResourceTypeIconGroup, exeIconGroupID})
	if version != nil {
		if got := resources[exeResourceKey{exeResourceTypeVersion, 1}]; !bytes.Equal(got, version) {
			t.Errorf("the version is %x, want %x", got, version)
		}
		delete(resources, exeResourceKey{exeResourceTypeVersion, 1})
	}
	for key := range resources {
		t.Errorf("a resource of type %d numbered %d, which cogship writes none of", key.resourceType, key.id)
	}
}

// readExeResources answers every resource the Windows executable at path
// holds, after checking that each is of US English alone.
func readExeResources(t *testing.T, path string) map[exeResourceKey][]byte {
	t.Helper()
	executable, err := pe.Open(path)
	if err != nil {
		t.Fatal(err)
	}
	defer executable.Close()
	section := executable.Section(".rsrc")
	if section == nil {
		t.Fatalf("%s holds no .rsrc", path)
	}
	data, err := section.Data()
	if err != nil {
		t.Fatal(err)
	}
	// readDirectory answers the numbers and offsets of the entries of the
	// directory at offset.
	readDirectory := func(offset uint32) [][2]uint32 {
		named := binary.LittleEndian.Uint16(data[offset+12:])
		count := binary.LittleEndian.Uint16(data[offset+14:])
		if named != 0 {
			t.Fatalf("a directory names %d entries, want each numbered", named)
		}
		var entries [][2]uint32
		for index := range uint32(count) {
			entry := data[offset+resourceDirectorySize+index*resourceEntrySize:]
			entries = append(entries, [2]uint32{binary.LittleEndian.Uint32(entry), binary.LittleEndian.Uint32(entry[4:])})
		}
		return entries
	}
	resources := map[exeResourceKey][]byte{}
	for _, typeEntry := range readDirectory(0) {
		for _, idEntry := range readDirectory(typeEntry[1] &^ resourceSubdirectoryBit) {
			languages := readDirectory(idEntry[1] &^ resourceSubdirectoryBit)
			if len(languages) != 1 || languages[0][0] != usEnglishLanguage {
				t.Errorf("the resource of type %d numbered %d is in the languages %v, want US English alone", typeEntry[0], idEntry[0], languages)
			}
			dataEntry := data[languages[0][1]:]
			address := binary.LittleEndian.Uint32(dataEntry) - section.VirtualAddress
			size := binary.LittleEndian.Uint32(dataEntry[4:])
			resources[exeResourceKey{uint16(typeEntry[0]), uint16(idEntry[0])}] = data[address : address+size]
		}
	}
	return resources
}

// checkSubsystem checks that the Windows executable at path is of
// subsystem, which says whether Windows opens a console beside it.
func checkSubsystem(t *testing.T, path string, subsystem uint16) {
	t.Helper()
	executable, err := pe.Open(path)
	if err != nil {
		t.Fatal(err)
	}
	defer executable.Close()
	var got uint16
	switch header := executable.OptionalHeader.(type) {
	case *pe.OptionalHeader32:
		got = header.Subsystem
	case *pe.OptionalHeader64:
		got = header.Subsystem
	}
	if got != subsystem {
		t.Errorf("%s is of subsystem %d, want %d", path, got, subsystem)
	}
}

// checkNoResourceObjectLeft checks that the test game's folder holds no
// .syso, cogship having removed the one it wrote.
func checkNoResourceObjectLeft(t *testing.T) {
	t.Helper()
	left, err := filepath.Glob(filepath.Join("testdata", "game", "*.syso"))
	if err != nil {
		t.Fatal(err)
	}
	if len(left) > 0 {
		t.Errorf("the test game's folder holds %s, which cogship wrote and did not remove", left)
	}
	for _, file := range left {
		os.Remove(file)
	}
}
