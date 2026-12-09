package main

import (
	"slices"
	"testing"
	"unsafe"

	"golang.org/x/sys/windows"
)

// checkWindowsReadsTheResources checks that Windows loads the icon of the
// executable at path at each of exeIconSizes, and at a size between them,
// and reads its version resource: version as its strings, numbers as its
// fixed versions, and US English in Unicode as its translation.
func checkWindowsReadsTheResources(t *testing.T, executable, version string, numbers [4]uint16) {
	t.Helper()
	module, err := windows.LoadLibraryEx(executable, 0, windows.LOAD_LIBRARY_AS_DATAFILE|windows.LOAD_LIBRARY_AS_IMAGE_RESOURCE)
	if err != nil {
		t.Fatal(err)
	}
	defer windows.FreeLibrary(module)
	user32 := windows.NewLazySystemDLL("user32.dll")
	loadImage := user32.NewProc("LoadImageW")
	destroyIcon := user32.NewProc("DestroyIcon")
	const imageIcon = 1
	// 28 px, a size the icon has no image of, is scaled from another.
	for _, size := range append(slices.Clone(exeIconSizes), 28) {
		icon, _, err := loadImage.Call(uintptr(module), exeIconGroupID, imageIcon, uintptr(size), uintptr(size), 0)
		if icon == 0 {
			t.Errorf("LoadImageW answered no %d px icon: %v", size, err)
			continue
		}
		_, _, _ = destroyIcon.Call(icon)
	}
	size, err := windows.GetFileVersionInfoSize(executable, nil)
	if err != nil {
		t.Fatal(err)
	}
	info := make([]byte, size)
	if err := windows.GetFileVersionInfo(executable, 0, size, unsafe.Pointer(&info[0])); err != nil {
		t.Fatal(err)
	}
	var fixed *windows.VS_FIXEDFILEINFO
	var length uint32
	if err := windows.VerQueryValue(unsafe.Pointer(&info[0]), `\`, unsafe.Pointer(&fixed), &length); err != nil {
		t.Fatal(err)
	}
	mostSignificant := uint32(numbers[0])<<16 | uint32(numbers[1])
	leastSignificant := uint32(numbers[2])<<16 | uint32(numbers[3])
	if fixed.FileVersionMS != mostSignificant || fixed.FileVersionLS != leastSignificant || fixed.ProductVersionMS != mostSignificant || fixed.ProductVersionLS != leastSignificant {
		t.Errorf("the fixed versions are %#x %#x and %#x %#x, want %v for both", fixed.FileVersionMS, fixed.FileVersionLS, fixed.ProductVersionMS, fixed.ProductVersionLS, numbers)
	}
	for _, name := range []string{"FileVersion", "ProductVersion"} {
		var text *uint16
		if err := windows.VerQueryValue(unsafe.Pointer(&info[0]), `\StringFileInfo\`+versionInfoStringTableKey+`\`+name, unsafe.Pointer(&text), &length); err != nil {
			t.Errorf("%s: %v", name, err)
			continue
		}
		if got := windows.UTF16PtrToString(text); got != version {
			t.Errorf("%s is %q, want %q", name, got, version)
		}
	}
	var translation *[2]uint16
	if err := windows.VerQueryValue(unsafe.Pointer(&info[0]), `\VarFileInfo\Translation`, unsafe.Pointer(&translation), &length); err != nil {
		t.Fatal(err)
	}
	if *translation != [2]uint16{usEnglishLanguage, versionInfoCodePage} {
		t.Errorf("the translation is %v, want US English in Unicode", *translation)
	}
}
