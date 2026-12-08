package android

import (
	"archive/zip"
	"errors"
	"io"
	"io/fs"
	"path"
	"slices"
	"strings"
)

// assetFolder is the APK's folder cogship lays every plugin's res files in,
// as libs/plugin's redisttree names it.
const assetFolder = "assets"

// errIsDirectory is why a directory's name cannot be read as a file.
var errIsDirectory = errors.New("is a directory")

// assetFS is an fs.FS over an APK's assets, the files under its assets/
// folder at their paths there: names, sizes and listings from the APK's zip
// directory, read once, and a file's bytes from openBytes as it is opened.
// Nothing changes it after it is made, so it is safe for concurrent use.
type assetFS struct {
	files map[string]fs.FileInfo
	// directories holds each directory's entries, sorted by name, the
	// root's, ".", among them.
	directories map[string][]fs.DirEntry
	// openBytes opens the bytes of the file at a path under assets/.
	openBytes func(name string) (io.ReadSeekCloser, error)
}

// newAssetFS answers the assetFS over the entries of an APK's zip directory
// under assets/. An entry whose path under it fs.ValidPath rejects, such as
// a folder's own entry, and a second entry for one path are left out.
func newAssetFS(directory []*zip.File, openBytes func(name string) (io.ReadSeekCloser, error)) *assetFS {
	a := &assetFS{files: map[string]fs.FileInfo{}, directories: map[string][]fs.DirEntry{".": nil}, openBytes: openBytes}
	for _, file := range directory {
		name, found := strings.CutPrefix(file.Name, assetFolder+"/")
		if _, added := a.files[name]; !found || !fs.ValidPath(name) || name == "." || added {
			continue
		}
		info := file.FileInfo()
		a.files[name] = info
		a.addEntry(name, info)
	}
	for _, entries := range a.directories {
		slices.SortFunc(entries, func(first, second fs.DirEntry) int { return strings.Compare(first.Name(), second.Name()) })
	}
	return a
}

// Open opens name, a file whose bytes it reads through openBytes or a
// directory listing its entries.
func (a *assetFS) Open(name string) (fs.File, error) {
	if info, found := a.files[name]; found {
		bytes, err := a.openBytes(name)
		if err != nil {
			return nil, &fs.PathError{Op: "open", Path: name, Err: err}
		}
		return &assetFile{ReadSeekCloser: bytes, info: info}, nil
	}
	if entries, found := a.directories[name]; found {
		return &assetDirectory{name: name, entries: slices.Clone(entries)}, nil
	}
	return nil, makeMissingError("open", name)
}

// Stat describes name from the zip directory, opening nothing.
func (a *assetFS) Stat(name string) (fs.FileInfo, error) {
	if info, found := a.files[name]; found {
		return info, nil
	}
	if _, found := a.directories[name]; found {
		return makeDirectoryInfo(name), nil
	}
	return nil, makeMissingError("stat", name)
}

// ReadDir lists the directory name, sorted by name, from the zip directory.
func (a *assetFS) ReadDir(name string) ([]fs.DirEntry, error) {
	if entries, found := a.directories[name]; found {
		return slices.Clone(entries), nil
	}
	return nil, makeMissingError("readdir", name)
}

// addEntry adds the file name, described by info, to its directory's
// entries, and each directory above it not yet listed to its own parent's.
func (a *assetFS) addEntry(name string, info fs.FileInfo) {
	for {
		parent := path.Dir(name)
		entries, listed := a.directories[parent]
		a.directories[parent] = append(entries, fs.FileInfoToDirEntry(info))
		if listed {
			return
		}
		name = parent
		info = makeDirectoryInfo(parent)
	}
}

// makeDirectoryInfo describes the directory name, which a zip directory
// holds no entry of: read-only, of no size.
func makeDirectoryInfo(name string) fs.FileInfo {
	header := &zip.FileHeader{Name: name + "/"}
	header.SetMode(fs.ModeDir | 0o555)
	return header.FileInfo()
}

// makeMissingError answers the error of operation on name, which the
// assets hold nothing at: fs.ErrInvalid where fs.ValidPath rejects it,
// fs.ErrNotExist otherwise.
func makeMissingError(operation, name string) error {
	if !fs.ValidPath(name) {
		return &fs.PathError{Op: operation, Path: name, Err: fs.ErrInvalid}
	}
	return &fs.PathError{Op: operation, Path: name, Err: fs.ErrNotExist}
}

// assetFile is a file of the assets opened for reading.
type assetFile struct {
	io.ReadSeekCloser
	info fs.FileInfo
}

// Stat describes the file.
func (f *assetFile) Stat() (fs.FileInfo, error) { return f.info, nil }

// assetDirectory is a directory of the assets opened for reading.
type assetDirectory struct {
	name    string
	entries []fs.DirEntry
}

// Stat describes the directory.
func (d *assetDirectory) Stat() (fs.FileInfo, error) { return makeDirectoryInfo(d.name), nil }

// Read fails: a directory has no bytes.
func (d *assetDirectory) Read([]byte) (int, error) {
	return 0, &fs.PathError{Op: "read", Path: d.name, Err: errIsDirectory}
}

// ReadDir answers the next count entries, or every remaining one when count
// is not positive, as fs.ReadDirFile does.
func (d *assetDirectory) ReadDir(count int) ([]fs.DirEntry, error) {
	if count <= 0 {
		entries := d.entries
		d.entries = nil
		return entries, nil
	}
	if len(d.entries) == 0 {
		return nil, io.EOF
	}
	count = min(count, len(d.entries))
	entries := d.entries[:count]
	d.entries = d.entries[count:]
	return entries, nil
}

// Close does nothing.
func (d *assetDirectory) Close() error { return nil }
