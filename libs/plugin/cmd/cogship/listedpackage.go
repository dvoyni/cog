package main

import (
	"bytes"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"path"
	"regexp"
	"strings"
)

// majorVersionPattern matches the last element of a module's major version
// path, v2 and on, which go build skips to name an executable.
var majorVersionPattern = regexp.MustCompile(`^v[2-9][0-9]*$`)

// listedPackage is a package go list names, with the fields cogship reads.
type listedPackage struct {
	ImportPath string
	Dir        string
	Name       string
	DepOnly    bool
	Standard   bool
	SysoFiles  []string
}

// listPackages answers the import path of the command pattern names, or of
// its test binary's main package where test is set, and the command and
// every package it imports outside the standard library, once for each
// folder, as go list -deps, and -test where test is set, lists them with
// buildFlags and environment, or an error when pattern names no one command,
// or no one test binary.
func listPackages(environment []string, pattern string, buildFlags []string, test bool) (string, []listedPackage, error) {
	listArguments := append([]string{"list", "-deps", "-json=ImportPath,Dir,Name,DepOnly,Standard,SysoFiles"}, buildFlags...)
	if test {
		listArguments = append(listArguments, "-test")
	}
	printed, err := runProgram("go", environment, append(listArguments, pattern)...)
	if err != nil {
		return "", nil, err
	}
	var packages []listedPackage
	listedFolders := map[string]bool{}
	var commands []string
	decoder := json.NewDecoder(bytes.NewReader(printed))
	for {
		var listed listedPackage
		if err := decoder.Decode(&listed); errors.Is(err, io.EOF) {
			break
		} else if err != nil {
			return "", nil, fmt.Errorf("cogship: reading what go list printed: %w", err)
		}
		// go list -test names a test binary's main package path.test, and
		// beside it the package and its test packages, which are no
		// command.
		isTestBinary := listed.Name == "main" && strings.HasSuffix(listed.ImportPath, ".test")
		if !listed.DepOnly && (!test || isTestBinary) {
			if listed.Name != "main" {
				return "", nil, fmt.Errorf("cogship: %s names %s, package %s, not a command", pattern, listed.ImportPath, listed.Name)
			}
			commands = append(commands, listed.ImportPath)
		}
		// A package and its variant for a test binary share a folder.
		if !listed.Standard && !listedFolders[listed.Dir] {
			listedFolders[listed.Dir] = true
			packages = append(packages, listed)
		}
	}
	if len(commands) != 1 {
		named := "commands"
		if test {
			named = "packages with tests"
		}
		return "", nil, fmt.Errorf("cogship: %s names %d %s, %s, not one", pattern, len(commands), named, strings.Join(commands, ", "))
	}
	return commands[0], packages, nil
}

// nameExecutable answers the name go build gives the executable of the
// command at importPath, without an extension: its last element, or the one
// before where that is a major version's, v2 and on.
func nameExecutable(importPath string) string {
	name := path.Base(importPath)
	if parent := path.Dir(importPath); majorVersionPattern.MatchString(name) && parent != "." {
		return path.Base(parent)
	}
	return name
}
