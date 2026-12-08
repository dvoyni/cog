// Package redist holds the native libraries cog's desktop plugins load, one
// package per library, each embedding its files for the system a build is
// for, and Library, which finds a library's file for a plugin to load.
//
// The build tag nolibraries leaves every embedded copy out, for a shipped
// game that carries its libraries beside its executable.
package redist

import (
	"compress/gzip"
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"io"
	"io/fs"
	"os"
	"path/filepath"
	"strings"
)

// Library is a native library, its file for the system a build is for, and
// the copy of its files embedded in the build.
type Library struct {
	// Name names the library without a system's prefix or suffix,
	// "wgpu_native", and with Version and the embedded copy's hash its folder
	// in the user's cache.
	Name string
	// Version is the library's version, "29.0.1.1-cog.3".
	Version string
	// File is the library's file for this system, relative to each folder
	// looked in: "wgpu_native.dll", or "libwgpu_native.dylib".
	File string
	// Embedded holds the library's files, each gzipped under its path and
	// ".gz", File's among them. A build tagged nolibraries, or for a system
	// the library has no copy for, holds none of File's, and nil holds none.
	Embedded fs.FS
}

// ErrNotFound is the error Find answers when no place holds the library and
// the build embeds no copy of it.
type ErrNotFound struct {
	// File is the library's file, Library.File.
	File string
	// Places is every folder looked in, in order.
	Places []string
}

func (e ErrNotFound) Error() string {
	return fmt.Sprintf("redist: %s is in none of the folders looked in (%s), and this build embeds no copy of it",
		e.File, strings.Join(e.Places, ", "))
}

// Find answers the absolute path of l's file, looking in this order:
//
//  1. libraryDir, if not empty;
//  2. beside the executable, symlinks resolved, or in Contents/Frameworks
//     when the executable is in a .app's Contents/MacOS;
//  3. the copy embedded in the build, written to
//     os.UserCacheDir()/cog/<Name>-<Version>-<hash>/ the first time and found
//     there after, by this process and every later one. The hash is the
//     first 12 hex digits of the SHA-256 of the embedded files, so a copy for
//     another architecture, or another build of the same version, never takes
//     the folder of one written before.
//
// When none holds it, it answers ErrNotFound, naming the file and every folder
// looked in; that happens only in a build that embeds no copy, one tagged
// nolibraries. Writing the embedded copy can fail too, with another error.
func (l Library) Find(libraryDir string) (string, error) {
	executable, err := os.Executable()
	if err != nil {
		executable = ""
	}
	return l.find(libraryDir, executable, os.UserCacheDir)
}

// find is Find with the executable's path, "" when it is not known, and the
// function answering the user's cache folder given, so that a test lays out
// each place.
func (l Library) find(libraryDir, executable string, userCacheDir func() (string, error)) (string, error) {
	var places []string
	if libraryDir != "" {
		places = append(places, libraryDir)
	}
	if resolved, err := filepath.EvalSymlinks(executable); err == nil {
		places = append(places, shippedDir(resolved))
	}
	for _, place := range places {
		path, err := filepath.Abs(filepath.Join(place, filepath.FromSlash(l.File)))
		if err != nil {
			continue
		}
		if _, err := os.Stat(path); err == nil {
			return path, nil
		}
	}
	if l.Embedded == nil {
		return "", ErrNotFound{File: l.File, Places: places}
	}
	if _, err := fs.Stat(l.Embedded, l.File+".gz"); err != nil {
		return "", ErrNotFound{File: l.File, Places: places}
	}
	cache, err := userCacheDir()
	if err != nil {
		return "", fmt.Errorf("redist: no folder to write the embedded copy of %s to: %w", l.File, err)
	}
	hash, err := embeddedHash(l.Embedded)
	if err != nil {
		return "", fmt.Errorf("redist: reading the embedded copy of %s: %w", l.File, err)
	}
	return l.writeEmbedded(filepath.Join(cache, "cog", l.Name+"-"+l.Version+"-"+hash))
}

// embeddedHash answers the first 12 hex digits of the SHA-256 of every
// gzipped file of fsys, its path and content, in path order.
func embeddedHash(fsys fs.FS) (string, error) {
	hash := sha256.New()
	err := fs.WalkDir(fsys, ".", func(name string, entry fs.DirEntry, err error) error {
		if err != nil || entry.IsDir() || !strings.HasSuffix(name, ".gz") {
			return err
		}
		file, err := fsys.Open(name)
		if err != nil {
			return err
		}
		defer file.Close()
		fmt.Fprintf(hash, "%s\x00", name)
		_, err = io.Copy(hash, file)
		return err
	})
	if err != nil {
		return "", err
	}
	return hex.EncodeToString(hash.Sum(nil))[:12], nil
}

// shippedDir answers the folder a shipped game carries its libraries in: the
// executable's own, or Contents/Frameworks when it is in a .app's
// Contents/MacOS.
func shippedDir(executable string) string {
	directory := filepath.Dir(executable)
	contents := filepath.Dir(directory)
	if filepath.Base(directory) == "MacOS" && filepath.Base(contents) == "Contents" &&
		filepath.Ext(filepath.Dir(contents)) == ".app" {
		return filepath.Join(contents, "Frameworks")
	}
	return directory
}

// writeEmbedded writes every embedded file of l into folder, unless File is
// already there, and answers File's path there. File is written last, so a
// folder holding it holds all of them. Each file is written beside its place
// and renamed into it, so another process never sees one half written.
func (l Library) writeEmbedded(folder string) (string, error) {
	target := filepath.Join(folder, filepath.FromSlash(l.File))
	if _, err := os.Stat(target); err == nil {
		return target, nil
	}
	gzipped := l.File + ".gz"
	err := fs.WalkDir(l.Embedded, ".", func(name string, entry fs.DirEntry, err error) error {
		if err != nil || entry.IsDir() || name == gzipped || !strings.HasSuffix(name, ".gz") {
			return err
		}
		return writeGunzipped(l.Embedded, name, filepath.Join(folder, filepath.FromSlash(strings.TrimSuffix(name, ".gz"))))
	})
	if err == nil {
		err = writeGunzipped(l.Embedded, gzipped, target)
	}
	if err != nil {
		return "", fmt.Errorf("redist: writing the embedded copy of %s to %s: %w", l.File, folder, err)
	}
	return target, nil
}

// writeGunzipped writes the gzipped file name of fsys, unzipped, to target,
// through a file beside it renamed into place. A target another process wrote
// first is kept.
func writeGunzipped(fsys fs.FS, name, target string) error {
	source, err := fsys.Open(name)
	if err != nil {
		return err
	}
	defer source.Close()
	unzipped, err := gzip.NewReader(source)
	if err != nil {
		return err
	}
	if err := os.MkdirAll(filepath.Dir(target), 0o755); err != nil {
		return err
	}
	temporary, err := os.CreateTemp(filepath.Dir(target), filepath.Base(target)+".*")
	if err != nil {
		return err
	}
	defer os.Remove(temporary.Name())
	_, err = io.Copy(temporary, unzipped)
	if closeErr := temporary.Close(); err == nil {
		err = closeErr
	}
	if err == nil {
		err = os.Chmod(temporary.Name(), 0o755)
	}
	if err != nil {
		return err
	}
	if err := os.Rename(temporary.Name(), target); err != nil {
		if _, statErr := os.Stat(target); statErr == nil {
			return nil
		}
		return err
	}
	return nil
}
