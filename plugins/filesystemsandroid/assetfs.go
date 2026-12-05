package filesystemsandroid

import (
	"io"
	"io/fs"
	"path"
	"slices"
	"strings"
)

// AssetFS is a read mount over the APK's assets, the files packed under its
// assets/ folder: an fs.FS that is also an fs.ReadDirFS, fs.StatFS and
// fs.ReadFileFS, and only reads. A game binds it as a
// platform.ReadMountSocket. Its names, sizes and folders are the APK's own,
// read from its zip directory, so the framework's assets, which Android's
// asset manager also opens, are not among them. A file opened from it is
// read through the asset manager and seeks in place, without loading the
// whole asset. It holds nothing to close.
type AssetFS struct {
	library assetLibrary
	// sizes holds each asset's length in bytes, by name.
	sizes map[string]int64
	// folders holds each folder's entries, sorted by name, "." the root.
	folders map[string][]fs.DirEntry
}

// NewAssetFS answers the APK's assets, or why not: ErrNotAndroid off
// Android or without cgo, ErrNoActivity before the first activity is
// created, and an error when the APK cannot be read. Called while an
// activity lives, as in a plugin's Init, it keeps that activity's assets for
// the process, so they stay readable through every activity's destruction
// and recreation after it, and every later call answers the same assets,
// whether an activity lives or not.
func NewAssetFS() (*AssetFS, error) {
	library, sizes, err := openAssetLibrary()
	if err != nil {
		return nil, err
	}
	return newAssetFS(library, sizes), nil
}

// newAssetFS answers the assets sizes names, read through library.
func newAssetFS(library assetLibrary, sizes map[string]int64) *AssetFS {
	folders := map[string][]fs.DirEntry{".": nil}
	for name, size := range sizes {
		child := fs.FileInfoToDirEntry(assetInfo{name: path.Base(name), size: size})
		for folder := path.Dir(name); ; folder = path.Dir(folder) {
			_, known := folders[folder]
			folders[folder] = append(folders[folder], child)
			if known {
				break
			}
			child = fs.FileInfoToDirEntry(assetInfo{name: path.Base(folder), folder: true})
		}
	}
	for _, entries := range folders {
		slices.SortFunc(entries, func(first, second fs.DirEntry) int { return strings.Compare(first.Name(), second.Name()) })
	}
	return &AssetFS{library: library, sizes: sizes, folders: folders}
}

// Open opens name: an asset, read and seeked in place, or a folder, listing
// the files and folders directly in it.
func (a *AssetFS) Open(name string) (fs.File, error) {
	if !fs.ValidPath(name) {
		return nil, &fs.PathError{Op: "open", Path: name, Err: fs.ErrInvalid}
	}
	if size, found := a.sizes[name]; found {
		asset, opened := a.library.open(name)
		if !opened {
			return nil, &fs.PathError{Op: "open", Path: name, Err: fs.ErrNotExist}
		}
		return &assetFile{ReadSeekCloser: asset, info: assetInfo{name: path.Base(name), size: size}}, nil
	}
	entries, found := a.folders[name]
	if !found {
		return nil, &fs.PathError{Op: "open", Path: name, Err: fs.ErrNotExist}
	}
	return &assetFolder{name: name, entries: slices.Clone(entries)}, nil
}

// Stat describes name, an asset or a folder.
func (a *AssetFS) Stat(name string) (fs.FileInfo, error) {
	if !fs.ValidPath(name) {
		return nil, &fs.PathError{Op: "stat", Path: name, Err: fs.ErrInvalid}
	}
	if size, found := a.sizes[name]; found {
		return assetInfo{name: path.Base(name), size: size}, nil
	}
	if _, found := a.folders[name]; !found {
		return nil, &fs.PathError{Op: "stat", Path: name, Err: fs.ErrNotExist}
	}
	return assetInfo{name: path.Base(name), folder: true}, nil
}

// ReadFile answers the bytes of the asset name.
func (a *AssetFS) ReadFile(name string) ([]byte, error) {
	if !fs.ValidPath(name) {
		return nil, &fs.PathError{Op: "read", Path: name, Err: fs.ErrInvalid}
	}
	size, found := a.sizes[name]
	if !found {
		if _, found := a.folders[name]; found {
			return nil, &fs.PathError{Op: "read", Path: name, Err: errIsDirectory}
		}
		return nil, &fs.PathError{Op: "read", Path: name, Err: fs.ErrNotExist}
	}
	asset, opened := a.library.open(name)
	if !opened {
		return nil, &fs.PathError{Op: "read", Path: name, Err: fs.ErrNotExist}
	}
	data := make([]byte, size)
	_, err := io.ReadFull(asset, data)
	_ = asset.Close() // a read-only asset has nothing to flush
	if err != nil {
		return nil, &fs.PathError{Op: "read", Path: name, Err: err}
	}
	return data, nil
}

// ReadDir lists the files and folders directly in the folder name, sorted
// by name.
func (a *AssetFS) ReadDir(name string) ([]fs.DirEntry, error) {
	if !fs.ValidPath(name) {
		return nil, &fs.PathError{Op: "readdir", Path: name, Err: fs.ErrInvalid}
	}
	if _, found := a.sizes[name]; found {
		return nil, &fs.PathError{Op: "readdir", Path: name, Err: errNotDirectory}
	}
	entries, found := a.folders[name]
	if !found {
		return nil, &fs.PathError{Op: "readdir", Path: name, Err: fs.ErrNotExist}
	}
	return slices.Clone(entries), nil
}
