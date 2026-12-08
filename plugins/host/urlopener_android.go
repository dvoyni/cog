//go:build amd64 || arm64

package host

/*
#include "hostactivity_android.h"
*/
import "C"

import (
	"errors"
	"fmt"
	"unicode/utf16"
	"unsafe"
)

// urlOpener is the plugin's platform.URLSocket on Android: it opens a URL
// through the Java class's openURL, Intent.ACTION_VIEW, on the activity
// alive. It shares nothing with the plugin, so platform may call it from any
// job, and it holds no reference to the plugin.
type urlOpener struct{}

// errNoActivity is why a URL is not opened while no activity is alive, as
// between an activity's end and the next one's start.
var errNoActivity = errors.New("host: no activity is alive to open a URL")

// Open asks Android to open url with the app that takes it, the browser for
// https://, through Intent.ACTION_VIEW on the activity alive, and answers an
// error where no app takes it, Java throws, which logcat tells, or no
// activity is alive, and errors.ErrUnsupported in an APK with no host Java
// class. It may be called from any goroutine, the activity's end waiting for
// the call.
func (urlOpener) Open(url string) error {
	codeUnits := utf16.Encode([]rune(url))
	endingProgram.mutex.Lock()
	defer endingProgram.mutex.Unlock()
	if endingProgram.activity == nil {
		return errNoActivity
	}
	switch C.hostOpenURL(endingProgram.activity, (*C.uint16_t)(unsafe.SliceData(codeUnits)), C.int32_t(len(codeUnits))) {
	case C.hostURLOpened:
		return nil
	case C.hostURLNotTaken:
		return fmt.Errorf("host: no app opens %s", url)
	case C.hostURLUnsupported:
		return errors.ErrUnsupported
	default:
		return fmt.Errorf("host: Android could not open %s, as logcat says", url)
	}
}
