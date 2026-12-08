package android

/*
#cgo LDFLAGS: -landroid

#include "activity_android.h"
*/
import "C"

import (
	"archive/zip"
	"errors"
	"fmt"
	"io/fs"
	"sync"
)

// errNoActivity is why AssetFS and DataPath answer nothing.
var errNoActivity = errors.New("host/android: no activity started the program: NativeActivity loads the game's library, built by cogship, and host's entry point records the activity before main.main runs")

// readAssetFS reads the APK's zip directory once, at the first AssetFS, and
// answers the asset filesystem over it, or why it cannot.
var readAssetFS = sync.OnceValues(func() (fs.FS, error) {
	apk, err := zip.OpenReader(C.GoString(C.hostAndroidAPKPath))
	if err != nil {
		return nil, fmt.Errorf("host/android: reading the APK's zip directory: %w", err)
	}
	defer apk.Close()
	return newAssetFS(apk.File, openAsset), nil
})

// AssetFS answers the APK's assets, every file under its assets/ folder at
// its path there, as an fs.FS that also lists and stats, or an error saying
// why there are none. Names, sizes and listings are read once, from the
// APK's zip directory, at the first call, and a file's bytes through the
// activity's asset manager as the file is read. The FS is safe for
// concurrent use, and each file it opens is for one reader.
func AssetFS() (fs.FS, error) {
	if C.hostAndroidAssetManager == nil || C.hostAndroidAPKPath == nil {
		return nil, errNoActivity
	}
	return readAssetFS()
}

// DataPath answers the absolute path of the app's internal data folder,
// Context.getFilesDir, private to the app and kept across its restarts and
// updates, or an error where no activity started the program.
func DataPath() (string, error) {
	if C.hostAndroidDataPath == nil {
		return "", errNoActivity
	}
	return C.GoString(C.hostAndroidDataPath), nil
}
