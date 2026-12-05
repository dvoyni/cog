//go:build cgo

package filesystemsandroid

/*
#include <android/asset_manager.h>
*/
import "C"

import (
	"errors"
	"io"
	"io/fs"
	"unsafe"
)

// errAssetRead is why a read of an asset failed: AAsset_read answers no
// more.
var errAssetRead = errors.New("filesystemsandroid: reading the asset failed")

// errAssetSeek is why a seek of an asset failed: a whence it does not know,
// or a position before the start.
var errAssetSeek = errors.New("filesystemsandroid: seeking the asset failed")

// nativeAsset is an AAsset open for reading, nil once closed.
type nativeAsset struct {
	handle *C.AAsset
}

// Read reads the next bytes into buffer.
func (a *nativeAsset) Read(buffer []byte) (int, error) {
	if a.handle == nil {
		return 0, fs.ErrClosed
	}
	if len(buffer) == 0 {
		return 0, nil
	}
	count := C.AAsset_read(a.handle, unsafe.Pointer(&buffer[0]), C.size_t(len(buffer)))
	if count < 0 {
		return 0, errAssetRead
	}
	if count == 0 {
		return 0, io.EOF
	}
	return int(count), nil
}

// Seek moves where the next read starts, as io.Seeker does.
func (a *nativeAsset) Seek(offset int64, whence int) (int64, error) {
	if a.handle == nil {
		return 0, fs.ErrClosed
	}
	position := C.AAsset_seek64(a.handle, C.off64_t(offset), C.int(whence))
	if position < 0 {
		return 0, errAssetSeek
	}
	return int64(position), nil
}

// Close closes the asset; every call after it fails.
func (a *nativeAsset) Close() error {
	if a.handle == nil {
		return fs.ErrClosed
	}
	C.AAsset_close(a.handle)
	a.handle = nil
	return nil
}
