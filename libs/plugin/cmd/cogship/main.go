// Command cogship builds a game with every plugin's redist tree laid beside
// its executable, where github.com/dvoyni/cog/libs/plugin finds each file in a
// build tagged cogship. A game takes it through go.mod's tool directive:
//
//	go get -tool github.com/dvoyni/cog/libs/plugin/cmd/cogship
//	go tool cogship -o dist ./mygame
//
// Usage:
//
//	cogship -o FOLDER PACKAGE [-- BUILD FLAGS]
//
// It builds PACKAGE, a command, with go build -tags cogship and the build
// flags after --, such as -ldflags=-H=windowsgui, for the GOOS and GOARCH go
// build takes from the environment, into FOLDER. The same flags go to the go
// list that finds what it imports, and a -tags among them is kept beside
// cogship. Every package the command
// imports whose folder holds redist/ contributes its tree: the files of its
// all, <GOOS> and <GOOS>_<GOARCH> folders are copied into FOLDER, keeping
// their paths under their kind folder, those of bin at mode 0755 and every
// other at 0644. Two files for one place, a symbolic link, and two paths
// differing only in case are each an error naming the files, and then nothing
// is built or copied.
package main

import (
	"bytes"
	"errors"
	"flag"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
)

// usage is the line errUsage and -h print.
const usage = "usage: cogship -o FOLDER PACKAGE [-- BUILD FLAGS]"

func main() {
	if err := run(os.Args[1:]); err != nil {
		if errors.Is(err, flag.ErrHelp) {
			return
		}
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}

// run parses cogship's arguments, without the command's name, and ships the
// game they name.
func run(arguments []string) error {
	flags := flag.NewFlagSet("cogship", flag.ContinueOnError)
	flags.Usage = func() {
		fmt.Fprintln(flags.Output(), usage)
		flags.PrintDefaults()
	}
	output := flags.String("o", "", "the folder to build the game into, with every plugin's files beside it")
	if err := flags.Parse(arguments); err != nil {
		return err
	}
	afterFlags := flags.Args()
	if *output == "" || len(afterFlags) == 0 || len(afterFlags) > 1 && afterFlags[1] != "--" {
		return errUsage
	}
	return ship(*output, afterFlags[0], afterFlags[min(len(afterFlags), 2):])
}

// ship builds the command pattern names, with buildFlags and the tag cogship,
// into output, and copies every tree of the packages it imports beside it. It
// checks the trees first, and builds and copies nothing when they fail.
func ship(output, pattern string, buildFlags []string) error {
	printedTarget, err := runGo("env", "GOOS", "GOARCH")
	if err != nil {
		return err
	}
	target := strings.Fields(string(printedTarget))
	if len(target) != 2 {
		return fmt.Errorf("cogship: go env GOOS GOARCH printed %q, not a GOOS and a GOARCH", printedTarget)
	}
	buildFlags = addCogshipTag(buildFlags)
	packages, err := listPackages(pattern, buildFlags)
	if err != nil {
		return err
	}
	executableFolder, err := filepath.Abs(output)
	if err != nil {
		return fmt.Errorf("cogship: %w", err)
	}
	copies, err := planCopies(packages, target[0], target[1], executableFolder)
	if err != nil {
		return err
	}
	if err := os.MkdirAll(executableFolder, 0o755); err != nil {
		return fmt.Errorf("cogship: %w", err)
	}
	buildArguments := append([]string{"build"}, buildFlags...)
	if _, err := runGo(append(buildArguments, "-o", executableFolder+string(filepath.Separator), pattern)...); err != nil {
		return err
	}
	return copyFiles(copies)
}

// addCogshipTag answers buildFlags with every -tags among them joined into
// one, the tag cogship added, so that a game's own tags are kept beside it.
func addCogshipTag(buildFlags []string) []string {
	tags := []string{"cogship"}
	var kept []string
	for index := 0; index < len(buildFlags); index++ {
		name, value, hasValue := strings.Cut(buildFlags[index], "=")
		if name != "-tags" && name != "--tags" {
			kept = append(kept, buildFlags[index])
			continue
		}
		if !hasValue && index+1 < len(buildFlags) {
			index++
			value = buildFlags[index]
		}
		tags = append(tags, strings.FieldsFunc(value, func(r rune) bool { return r == ',' || r == ' ' })...)
	}
	return append(kept, "-tags="+strings.Join(tags, ","))
}

// runGo runs the go command with arguments and answers what it printed, or
// an error holding what it printed as an error.
func runGo(arguments ...string) ([]byte, error) {
	command := exec.Command("go", arguments...)
	var errorOutput bytes.Buffer
	command.Stderr = &errorOutput
	output, err := command.Output()
	if err != nil {
		return nil, fmt.Errorf("cogship: go %s: %w\n%s", strings.Join(arguments, " "), err, bytes.TrimSpace(errorOutput.Bytes()))
	}
	return output, nil
}
