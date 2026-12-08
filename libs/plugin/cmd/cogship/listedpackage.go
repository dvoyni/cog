package main

import (
	"bytes"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"strings"
)

// listedPackage is a package go list names, with the fields cogship reads.
type listedPackage struct {
	ImportPath string
	Dir        string
	Name       string
	DepOnly    bool
	Standard   bool
}

// listPackages answers the command pattern names and every package it
// imports outside the standard library, as go list -deps lists them with
// buildFlags, or an error when pattern names no one command.
func listPackages(pattern string, buildFlags []string) ([]listedPackage, error) {
	listArguments := append([]string{"list", "-deps", "-json=ImportPath,Dir,Name,DepOnly,Standard"}, buildFlags...)
	printed, err := runGo(append(listArguments, pattern)...)
	if err != nil {
		return nil, err
	}
	var packages []listedPackage
	var commands []string
	decoder := json.NewDecoder(bytes.NewReader(printed))
	for {
		var listed listedPackage
		if err := decoder.Decode(&listed); errors.Is(err, io.EOF) {
			break
		} else if err != nil {
			return nil, fmt.Errorf("cogship: reading what go list printed: %w", err)
		}
		if !listed.DepOnly {
			if listed.Name != "main" {
				return nil, fmt.Errorf("cogship: %s names %s, package %s, not a command", pattern, listed.ImportPath, listed.Name)
			}
			commands = append(commands, listed.ImportPath)
		}
		if !listed.Standard {
			packages = append(packages, listed)
		}
	}
	if len(commands) != 1 {
		return nil, fmt.Errorf("cogship: %s names %d commands, %s, not one", pattern, len(commands), strings.Join(commands, ", "))
	}
	return packages, nil
}
