package main

import (
	"debug/pe"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strings"
)

// exeOptions is what the flags of a Windows executable alone give.
type exeOptions struct {
	showConsole bool
	// givenFlags names each of these flags given, which another system
	// refuses.
	givenFlags []string
}

// exeIconGroupID is the number of a Windows executable's icon group, which
// Explorer shows as the executable's icon and host loads as its windows'.
const exeIconGroupID = 1

// planExeResources answers the .syso cogship writes into the folder of the
// command at commandPath, one of packages, for a Windows executable for
// goarch, and its path there: it holds the executable's icon, made as
// makeExeIcon makes it from packaging's icons, its images numbered from 1 and
// its group exeIconGroupID, and, with packaging's version, its version
// resource, made as makeVersionInfo makes it. It prints a warning for each
// size of the icon scaled up. An icon or a version that cannot be made, a
// file in the .syso's place, and a .syso of packages holding resources,
// which Go's linker takes from one .syso alone, are each an error naming
// them.
func planExeResources(commandPath string, packages []listedPackage, goarch string, packaging packagingOptions) (path string, object []byte, err error) {
	images, warnings, iconErr := makeExeIcon(packaging.icons)
	var version []byte
	var versionErr error
	if packaging.version != "" {
		version, versionErr = makeVersionInfo(packaging.version)
	}
	problems := []error{iconErr, versionErr}
	for _, listed := range packages {
		if listed.ImportPath == commandPath {
			path = filepath.Join(listed.Dir, "cogship_windows_"+goarch+".syso")
		}
		for _, syso := range listed.SysoFiles {
			if file := filepath.Join(listed.Dir, syso); holdsResources(file) {
				problems = append(problems, fmt.Errorf("cogship: %s holds resources, and Go's linker takes a Windows executable's from one .syso alone, the one cogship writes with its icon and version", file))
			}
		}
	}
	if _, statErr := os.Lstat(path); statErr == nil {
		problems = append(problems, fmt.Errorf("cogship: %s is where cogship writes the executable's resources, and a file is there: one a cogship stopped while it built left is removed by hand", path))
	}
	if err := errors.Join(problems...); err != nil {
		return "", nil, err
	}
	for _, warning := range warnings {
		fmt.Fprintln(os.Stderr, warning)
	}
	resources := []exeResource{{exeResourceTypeIconGroup, exeIconGroupID, encodeIconGroup(images)}}
	for index, image := range images {
		resources = append(resources, exeResource{exeResourceTypeIcon, uint16(index + 1), image.data})
	}
	if version != nil {
		resources = append(resources, exeResource{exeResourceTypeVersion, 1, version})
	}
	object, err = encodeResourceObject(goarch, resources)
	return path, object, err
}

// addGUISubsystem answers buildFlags with -H=windowsgui joined before the
// linker flags of the last -ldflags among them, the one go build takes, so
// that the build makes a Windows executable that opens no console, unless
// those flags give a -H of their own, which the linker takes last.
func addGUISubsystem(buildFlags []string) []string {
	kept, values := takeFlag(buildFlags, "ldflags")
	linkerFlags := []string{"-H=windowsgui"}
	if len(values) > 0 {
		linkerFlags = append(linkerFlags, values[len(values)-1])
	}
	return append(kept, "-ldflags="+strings.Join(linkerFlags, " "))
}

// holdsResources reports whether file is a COFF object holding a resource
// section, .rsrc or one split as .rsrc$01 and .rsrc$02.
func holdsResources(file string) bool {
	object, err := pe.Open(file)
	if err != nil {
		return false
	}
	defer object.Close()
	for _, section := range object.Sections {
		if section.Name == ".rsrc" || strings.HasPrefix(section.Name, ".rsrc$") {
			return true
		}
	}
	return false
}

// buildWithResourceObject runs go with arguments, a build, with object
// written at path for it, when object is not nil, and removed after it,
// whether it built or not.
func buildWithResourceObject(arguments []string, path string, object []byte) (err error) {
	if object != nil {
		if err := os.WriteFile(path, object, 0o644); err != nil {
			return fmt.Errorf("cogship: %w", err)
		}
		defer func() {
			if removeErr := os.Remove(path); removeErr != nil {
				err = errors.Join(err, fmt.Errorf("cogship: %w", removeErr))
			}
		}()
	}
	_, err = runProgram("go", nil, arguments...)
	return err
}
