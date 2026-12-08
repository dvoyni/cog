//go:build amd64 || arm64

package host

/*
#cgo LDFLAGS: -landroid -llog -ldl

#include <stdint.h>
#include <time.h>

// javaText is a Java string's UTF-16 code units, copied out of Java, its
// chars NULL for empty text.
typedef struct {
	const uint16_t* chars;
	int32_t length;
} javaText;
*/
import "C"

import (
	"os"
	"runtime"
	"time"
	"unicode/utf16"
	"unsafe"

	// The android subpackage's C, which entrypoint_android.c records the
	// activity's state through, is linked only where it is imported.
	_ "github.com/dvoyni/cog/plugins/host/android"
)

// launchTime and launchLocalTime are what localtime_r reads the system's
// zone through at launch, in package storage, as every pointer handed to a
// cgo call is.
var launchTime C.time_t

var launchLocalTime C.struct_tm

// hostStartProgram sets os.Args to the process's first argument followed by
// arguments, TMPDIR to cacheFolder, and time.Local to the system's zone as a
// fixed zone of its offset at launch, then starts the game's
// main.main, at mainPC, on a goroutine locked to its thread, the kernel's
// main thread. entrypoint_android.c calls it at the first
// ANativeActivity_onCreate in the process, as docs/design.md's "Android: the
// entry point and logs" says.
//
//export hostStartProgram
func hostStartProgram(mainPC C.uintptr_t, arguments *C.javaText, argumentCount C.int32_t, cacheFolder C.javaText) {
	launchArguments := make([]string, 1, 1+argumentCount)
	if len(os.Args) > 0 {
		launchArguments[0] = os.Args[0]
	}
	for _, argument := range unsafe.Slice(arguments, argumentCount) {
		launchArguments = append(launchArguments, stringFromJavaText(argument))
	}
	os.Args = launchArguments
	if folder := stringFromJavaText(cacheFolder); folder != "" {
		os.Setenv("TMPDIR", folder)
	}
	C.time(&launchTime)
	C.localtime_r(&launchTime, &launchLocalTime)
	time.Local = time.FixedZone(C.GoString(launchLocalTime.tm_zone), int(launchLocalTime.tm_gmtoff))
	go runProgram(uintptr(mainPC))
}

// runProgram calls the function at pc, the game's main.main, on a goroutine
// locked to its thread, through a func value: one points at a word holding
// the code's address. As it returns, it finishes the activity, whose
// onDestroy ends the process.
func runProgram(pc uintptr) {
	runtime.LockOSThread()
	code := &pc
	program := *(*func())(unsafe.Pointer(&code))
	program()
	endingProgram.finishActivity()
}

// stringFromJavaText answers text's code units as a Go string.
func stringFromJavaText(text C.javaText) string {
	if text.chars == nil {
		return ""
	}
	return string(utf16.Decode(unsafe.Slice((*uint16)(unsafe.Pointer(text.chars)), text.length)))
}
