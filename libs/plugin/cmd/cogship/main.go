// Command cogship builds a game with every plugin's redist tree laid beside
// its executable, where github.com/dvoyni/cog/libs/plugin finds each file in a
// build tagged cogship. A game takes it through go.mod's tool directive:
//
//	go get -tool github.com/dvoyni/cog/libs/plugin/cmd/cogship
//	go tool cogship -o dist ./mygame
//	go tool cogship -o dist -app "My Game" -id com.example.mygame ./mygame
//
// Usage:
//
//	cogship -o FOLDER [-app NAME -id IDENTIFIER] PACKAGE [-- BUILD FLAGS]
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
//
// With -app, for GOOS darwin and GOARCH arm64 alone, Apple silicon being the
// only Mac cog runs on, it builds FOLDER/NAME.app instead: the executable,
// named NAME, in its Contents/MacOS, beside a minimal Contents/Info.plist
// naming it and giving IDENTIFIER as its bundle identifier, and the files of
// each tree's lib in Contents/Frameworks, of res in Contents/Resources and of
// bin in Contents/MacOS. It signs nothing.
//
// -id, which -app requires and which is given only with it, is the game's
// identifier in reverse domain order, com.example.mygame: two or more words
// joined by dots, each an ASCII letter followed by ASCII letters and digits,
// the form macOS, iOS and Android each accept, since each names an app by
// one.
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
const usage = "usage: cogship -o FOLDER [-app NAME -id IDENTIFIER] PACKAGE [-- BUILD FLAGS]"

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
	appName := flags.String("app", "", "the name of a macOS .app to build the game into, in the folder -o names")
	identifier := flags.String("id", "", "the game's identifier in reverse domain order, com.example.mygame, which -app requires")
	if err := flags.Parse(arguments); err != nil {
		return err
	}
	afterFlags := flags.Args()
	if *output == "" || len(afterFlags) == 0 || len(afterFlags) > 1 && afterFlags[1] != "--" {
		return errUsage
	}
	return ship(*output, *appName, *identifier, afterFlags[0], afterFlags[min(len(afterFlags), 2):])
}

// ship builds the command pattern names, with buildFlags and the tag cogship,
// into output, or into the .app named appName and identified by identifier in
// output when appName is not empty, and copies every tree of the packages it
// imports beside it, or in the .app's folders. It checks appName, identifier
// and the trees first, and builds and copies nothing when they fail.
func ship(output, appName, identifier, pattern string, buildFlags []string) error {
	printedTarget, err := runGo("env", "GOOS", "GOARCH")
	if err != nil {
		return err
	}
	target := strings.Fields(string(printedTarget))
	if len(target) != 2 {
		return fmt.Errorf("cogship: go env GOOS GOARCH printed %q, not a GOOS and a GOARCH", printedTarget)
	}
	if strings.ContainsAny(appName, `/\`) || appName == "." || appName == ".." {
		return fmt.Errorf("cogship: -app %q is no file name, which an .app and its executable are named by", appName)
	}
	if appName != "" && (target[0] != "darwin" || target[1] != "arm64") {
		return fmt.Errorf("cogship: -app builds a macOS .app for Apple silicon, darwin/arm64, not %s/%s", target[0], target[1])
	}
	if (appName == "") != (identifier == "") {
		return errors.New("cogship: -app and -id are given together, an .app being known by its identifier")
	}
	if appName != "" && !isIdentifier(identifier) {
		return fmt.Errorf("cogship: -id %q is no identifier: two or more words joined by dots, each an ASCII letter followed by ASCII letters and digits", identifier)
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
	buildOutput := executableFolder + string(filepath.Separator)
	var contentsFolder string
	if appName != "" {
		contentsFolder = filepath.Join(executableFolder, appName+".app", "Contents")
		executableFolder = filepath.Join(contentsFolder, "MacOS")
		buildOutput = filepath.Join(executableFolder, appName)
	}
	copies, err := planCopies(packages, target[0], target[1], executableFolder)
	if err != nil {
		return err
	}
	if err := os.MkdirAll(executableFolder, 0o755); err != nil {
		return fmt.Errorf("cogship: %w", err)
	}
	buildArguments := append([]string{"build"}, buildFlags...)
	if _, err := runGo(append(buildArguments, "-o", buildOutput, pattern)...); err != nil {
		return err
	}
	if appName != "" {
		if err := writeInfoPlist(filepath.Join(contentsFolder, "Info.plist"), appName, identifier); err != nil {
			return fmt.Errorf("cogship: %w", err)
		}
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

// isIdentifier reports whether identifier is two or more words joined by
// dots, each an ASCII letter followed by ASCII letters and digits.
func isIdentifier(identifier string) bool {
	words := strings.Split(identifier, ".")
	if len(words) < 2 {
		return false
	}
	for _, word := range words {
		if word == "" {
			return false
		}
		for index, character := range word {
			letter := 'a' <= character && character <= 'z' || 'A' <= character && character <= 'Z'
			digit := '0' <= character && character <= '9'
			if !letter && (index == 0 || !digit) {
				return false
			}
		}
	}
	return true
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
