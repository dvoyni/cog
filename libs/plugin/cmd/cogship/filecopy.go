package main

import (
	"errors"
	"fmt"
	"io"
	"io/fs"
	"os"
	"path/filepath"
	"strings"

	"github.com/dvoyni/cog/libs/plugin/internal/redisttree"
)

// fileCopy is a file of a plugin's redist tree and the place cogship copies
// it to, beside the executable or in an APK, or a file cogship makes itself
// and the place it writes it to.
type fileCopy struct {
	source string
	// folder is the folder its kind is laid in, redisttree.ShippedFolder: a
	// folder beside the executable, or the APK's slash-separated folder.
	folder string
	// path is the file's slash-separated path under its kind folder, kept
	// under folder.
	path string
	mode fs.FileMode
	// content is the bytes of a file cogship makes, such as an .app's
	// Info.plist, written in place of source's, which then names the file;
	// empty for a file of a tree.
	content string
}

// destination answers the path the file is copied to.
func (c fileCopy) destination() string {
	return filepath.Join(c.folder, filepath.FromSlash(c.path))
}

// planCopies answers the copies that lay the trees of packages for goos and
// goarch beside an executable in executableFolder, or in an APK, each kind in
// the folder redisttree.ShippedFolder answers for it and left out where it
// answers none, or an error naming every symbolic link, every two files for
// one place and every two places differing only in case.
func planCopies(packages []listedPackage, goos, goarch, executableFolder string) ([]fileCopy, error) {
	var copies []fileCopy
	var problems []error
	addLinkProblem := func(file string) {
		problems = append(problems, fmt.Errorf("cogship: %s is a symbolic link or no plain file, which a Go module cannot carry", file))
	}
	for _, listed := range packages {
		treeFolder := filepath.Join(listed.Dir, redisttree.FolderName)
		platformFolders := redisttree.PlatformFolders(goos, goarch)
		for _, folder := range append([]string{"."}, platformFolders...) {
			if info, err := os.Lstat(filepath.Join(treeFolder, folder)); err == nil && info.Mode()&fs.ModeSymlink != 0 {
				addLinkProblem(filepath.Join(treeFolder, folder))
			}
		}
		for _, platformFolder := range platformFolders {
			for _, kind := range redisttree.KindFolders {
				folder, shipped := redisttree.ShippedFolder(goos, executableFolder, kind)
				if !shipped {
					continue
				}
				kindFolder := filepath.Join(treeFolder, platformFolder, string(kind))
				err := filepath.WalkDir(kindFolder, func(source string, entry fs.DirEntry, err error) error {
					switch {
					case err != nil && source == kindFolder && errors.Is(err, fs.ErrNotExist):
						return nil
					case err != nil:
						return err
					case !entry.IsDir() && !entry.Type().IsRegular():
						addLinkProblem(source)
					case !entry.IsDir():
						mode := fs.FileMode(0o644)
						if kind == redisttree.KindFolderProgram {
							mode = 0o755
						}
						copies = append(copies, fileCopy{
							source: source,
							folder: folder,
							path:   filepath.ToSlash(source[len(kindFolder)+1:]),
							mode:   mode,
						})
					}
					return nil
				})
				if err != nil {
					problems = append(problems, fmt.Errorf("cogship: reading %s's tree: %w", listed.ImportPath, err))
				}
			}
		}
	}
	problems = append(problems, checkPlaces(copies)...)
	if len(problems) > 0 {
		return nil, errors.Join(problems...)
	}
	return copies, nil
}

// copyFiles makes each copy, its folders made as needed, and gives the copy
// its mode.
func copyFiles(copies []fileCopy) error {
	for _, plannedCopy := range copies {
		if err := copyFile(plannedCopy); err != nil {
			return fmt.Errorf("cogship: copying %s to %s: %w", plannedCopy.source, plannedCopy.destination(), err)
		}
	}
	return nil
}

// copyFile makes plannedCopy, its folders made as needed, and gives the copy its mode,
// which a file already there keeps otherwise.
func copyFile(plannedCopy fileCopy) error {
	var source io.Reader = strings.NewReader(plannedCopy.content)
	if plannedCopy.content == "" {
		file, err := os.Open(plannedCopy.source)
		if err != nil {
			return err
		}
		defer file.Close()
		source = file
	}
	if err := os.MkdirAll(filepath.Dir(plannedCopy.destination()), 0o755); err != nil {
		return err
	}
	destination, err := os.OpenFile(plannedCopy.destination(), os.O_CREATE|os.O_TRUNC|os.O_WRONLY, plannedCopy.mode)
	if err != nil {
		return err
	}
	_, err = io.Copy(destination, source)
	if closeErr := destination.Close(); err == nil {
		err = closeErr
	}
	if err != nil {
		return err
	}
	return os.Chmod(plannedCopy.destination(), plannedCopy.mode)
}

// placeClaim is a place beside the executable, a file or a folder, that the
// copy of source needs.
type placeClaim struct {
	place    string
	source   string
	isFolder bool
}

// checkPlaces answers an error for every place two copies need, as two files
// or as a file and a folder, and for every two places differing only in case.
func checkPlaces(copies []fileCopy) []error {
	claims := map[string]placeClaim{}
	var problems []error
	for _, plannedCopy := range copies {
		parts := strings.Split(plannedCopy.path, "/")
		place := plannedCopy.folder
		for index, part := range parts {
			place = filepath.Join(place, part)
			claim := placeClaim{place: place, source: plannedCopy.source, isFolder: index < len(parts)-1}
			key := strings.ToLower(claim.place)
			held, ok := claims[key]
			switch {
			case !ok:
				claims[key] = claim
			case held.place != claim.place:
				problems = append(problems, fmt.Errorf("cogship: the places %s, for %s, and %s, for %s, differ only in case", held.place, held.source, claim.place, claim.source))
			case !held.isFolder && !claim.isFolder:
				problems = append(problems, fmt.Errorf("cogship: %s and %s are two files for one place, %s", held.source, claim.source, claim.place))
			case held.isFolder != claim.isFolder:
				problems = append(problems, fmt.Errorf("cogship: %s is needed as a file and as a folder, by %s and %s", claim.place, held.source, claim.source))
			}
		}
	}
	return problems
}
