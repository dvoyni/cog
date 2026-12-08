package plugin

import (
	"fmt"
	"io"
	"io/fs"
	"os"
	"path/filepath"
	"slices"
	"strings"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/plugin/internal/redisttree"
)

// sourceResourceFS reads the res files of a plugin's tree in its source
// folder: the res folders of the platform folders the build takes, merged.
type sourceResourceFS struct {
	// name is the plugin's name, for errors.
	name kernel.PluginName
	// folders are the res folders, in the order redisttree.PlatformFolders
	// gives.
	folders []string
}

// makeSourceResourceFS answers the res files of the tree of the plugin named
// name, in redist/ in sourceFolder.
func makeSourceResourceFS(name kernel.PluginName, sourceFolder string) sourceResourceFS {
	return sourceResourceFS{name: name, folders: listSourceKindFolders(sourceFolder, redisttree.KindFolderResource)}
}

// Open opens name as Resource finds it: the file one res folder holds, an
// error naming both when two hold it, or, where none holds it as a file, a
// folder listing what every res folder holding it holds. A name held by none
// is an error of fs.ErrNotExist naming every folder looked in.
func (s sourceResourceFS) Open(name string) (fs.File, error) {
	local, err := filepath.Localize(name)
	if err != nil {
		return nil, &fs.PathError{Op: "open", Path: name, Err: fs.ErrInvalid}
	}
	heldFiles, heldFolders := statInFolders(s.folders, local)
	switch {
	case len(heldFiles) == 1:
		return os.Open(heldFiles[0])
	case len(heldFiles) > 1:
		return nil, &fs.PathError{Op: "open", Path: name, Err: fmt.Errorf("%s's res %q is held twice, as %s", s.name, name, strings.Join(heldFiles, " and "))}
	case len(heldFolders) == 0:
		return nil, &fs.PathError{Op: "open", Path: name, Err: fmt.Errorf("%s's res %q is in none of the folders looked in: %s: %w", s.name, name, strings.Join(s.folders, ", "), fs.ErrNotExist)}
	}
	var entries []fs.DirEntry
	for _, folder := range heldFolders {
		folderEntries, err := os.ReadDir(folder)
		if err != nil {
			return nil, &fs.PathError{Op: "open", Path: name, Err: err}
		}
		entries = append(entries, folderEntries...)
	}
	byName := func(a, b fs.DirEntry) int { return strings.Compare(a.Name(), b.Name()) }
	slices.SortStableFunc(entries, byName)
	entries = slices.CompactFunc(entries, func(a, b fs.DirEntry) bool { return a.Name() == b.Name() })
	first, err := os.Open(heldFolders[0])
	if err != nil {
		return nil, err
	}
	return &mergedFolder{File: first, entries: entries}, nil
}

// mergedFolder is a folder of a sourceResourceFS opened for reading: the
// first res folder holding it, listing what every res folder holding it held
// at the open, sorted by name, a name held by several listed once, as the
// first holds it.
type mergedFolder struct {
	*os.File
	entries []fs.DirEntry
}

// ReadDir answers the next count entries, or every remaining one when count
// is not positive, as fs.ReadDirFile does.
func (m *mergedFolder) ReadDir(count int) ([]fs.DirEntry, error) {
	if count <= 0 {
		entries := m.entries
		m.entries = nil
		return entries, nil
	}
	if len(m.entries) == 0 {
		return nil, io.EOF
	}
	count = min(count, len(m.entries))
	entries := m.entries[:count]
	m.entries = m.entries[count:]
	return entries, nil
}
