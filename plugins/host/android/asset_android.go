package android

/*
#include <stdlib.h>

#include "activity_android.h"
*/
import "C"

import (
	"errors"
	"io"
	"io/fs"
	"unsafe"
)

// errAssetUnopened is why the asset manager opened no asset the APK's zip
// directory lists.
var errAssetUnopened = errors.New("the asset manager opened no such asset")

// errAssetUnread is why an asset's read failed.
var errAssetUnread = errors.New("the asset manager failed to read the asset")

// asset is a file of the APK's assets opened through the asset manager, for
// one reader.
type asset struct {
	name string
	// pointer is the asset manager's asset, nil once closed.
	pointer *C.AAsset
}

// openAsset opens the asset at name, a path under the APK's assets/ folder,
// through the activity's asset manager.
func openAsset(name string) (io.ReadSeekCloser, error) {
	assetName := C.CString(name)
	defer C.free(unsafe.Pointer(assetName))
	pointer := C.AAssetManager_open(C.hostAndroidAssetManager, assetName, C.AASSET_MODE_RANDOM)
	if pointer == nil {
		return nil, errAssetUnopened
	}
	return &asset{name: name, pointer: pointer}, nil
}

// Read reads up to len(p) bytes, io.EOF at the end.
func (a *asset) Read(p []byte) (int, error) {
	if a.pointer == nil {
		return 0, &fs.PathError{Op: "read", Path: a.name, Err: fs.ErrClosed}
	}
	if len(p) == 0 {
		return 0, nil
	}
	count := C.AAsset_read(a.pointer, unsafe.Pointer(&p[0]), C.size_t(len(p)))
	switch {
	case count < 0:
		return 0, &fs.PathError{Op: "read", Path: a.name, Err: errAssetUnread}
	case count == 0:
		return 0, io.EOF
	}
	return int(count), nil
}

// Seek sets where the next Read reads, as io.Seeker does.
func (a *asset) Seek(offset int64, whence int) (int64, error) {
	if a.pointer == nil {
		return 0, &fs.PathError{Op: "seek", Path: a.name, Err: fs.ErrClosed}
	}
	position := C.AAsset_seek64(a.pointer, C.off64_t(offset), C.int(whence))
	if position < 0 {
		return 0, &fs.PathError{Op: "seek", Path: a.name, Err: fs.ErrInvalid}
	}
	return int64(position), nil
}

// Close closes the asset; every call after it fails.
func (a *asset) Close() error {
	if a.pointer == nil {
		return &fs.PathError{Op: "close", Path: a.name, Err: fs.ErrClosed}
	}
	C.AAsset_close(a.pointer)
	a.pointer = nil
	return nil
}
