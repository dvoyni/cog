package filesystemsandroid

import (
	"io/fs"
	"time"
)

// assetInfo describes an asset or a folder of an AssetFS: read-only, and
// with the zero time, since the APK keeps no modification time.
type assetInfo struct {
	name   string
	size   int64
	folder bool
}

// Name answers the base name.
func (i assetInfo) Name() string { return i.name }

// Size answers the length in bytes, 0 for a folder.
func (i assetInfo) Size() int64 { return i.size }

// Mode answers 0o444 for an asset, and fs.ModeDir with 0o555 for a folder.
func (i assetInfo) Mode() fs.FileMode {
	if i.folder {
		return fs.ModeDir | 0o555
	}
	return 0o444
}

// ModTime answers the zero time.
func (i assetInfo) ModTime() time.Time { return time.Time{} }

// IsDir answers whether it is a folder.
func (i assetInfo) IsDir() bool { return i.folder }

// Sys answers nil.
func (i assetInfo) Sys() any { return nil }
